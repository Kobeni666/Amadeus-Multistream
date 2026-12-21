#include "output-manager.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

#include <obs-frontend-api.h>
#include <plugin-support.h>

namespace amadeus {

using namespace std::chrono_literals;

namespace {

constexpr int kMaxBackoffSec = 30;
constexpr auto kShutdownGrace = 5s;

bool sameStreamParams(const StreamTarget &a, const StreamTarget &b)
{
	return a.server == b.server && a.key == b.key && a.mode == b.mode && a.canvas == b.canvas &&
	       a.width == b.width && a.height == b.height && a.videoEncoder == b.videoEncoder &&
	       a.encoderPreset == b.encoderPreset && a.videoBitrate == b.videoBitrate &&
	       a.keyintSec == b.keyintSec && a.audioEncoder == b.audioEncoder &&
	       a.audioBitrate == b.audioBitrate && a.audioTrack == b.audioTrack;
}

} // namespace

struct OutputManager::Entry {
	StreamTarget cfg;
	TargetStatus status;
	std::unique_ptr<StreamOutput> out;
	uint64_t generation = 0;

	int attempts = 0;
	bool retryPending = false;
	Clock::time_point retryAt{};
	bool restartRequested = false; // config changed while running: stop, then start again

	uint64_t lastBytes = 0;
	int lastFrames = 0;
	Clock::time_point lastSample{};
	bool haveSample = false;
};

OutputManager &OutputManager::instance()
{
	static OutputManager inst;
	return inst;
}

OutputManager::OutputManager() = default;

OutputManager::~OutputManager()
{
	shutdown();
}

// ---- lifecycle ---------------------------------------------------------------

void OutputManager::init()
{
	std::lock_guard<std::mutex> lock(queueMutex_);
	if (running_)
		return;
	stopping_ = false;
	running_ = true;
	worker_ = std::thread([this]() { workerLoop(); });
}

void OutputManager::shutdown()
{
	{
		std::lock_guard<std::mutex> lock(queueMutex_);
		if (!running_)
			return;
	}

	stopAll();

	// Give the outputs a moment to report "stopped" through the worker.
	const auto deadline = Clock::now() + kShutdownGrace;
	while (Clock::now() < deadline) {
		bool busy = false;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			for (const auto &e : entries_)
				busy = busy || e->out != nullptr;
		}
		if (!busy)
			break;
		std::this_thread::sleep_for(50ms);
	}

	{
		std::lock_guard<std::mutex> lock(queueMutex_);
		stopping_ = true;
		running_ = false;
	}
	cv_.notify_all();
	if (worker_.joinable())
		worker_.join();

	// Anything still alive is torn down forcefully by the destructor.
	std::vector<std::unique_ptr<StreamOutput>> leftovers;
	obs_output_t *main = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		for (auto &e : entries_) {
			if (e->out)
				leftovers.push_back(std::move(e->out));
			e->status.state = TargetState::Idle;
			e->status.wanted = false;
		}
		for (auto &g : graveyard_)
			leftovers.push_back(std::move(g));
		graveyard_.clear();
		main = mainOutput_;
		mainOutput_ = nullptr;
		mainActive_ = false;
	}
	leftovers.clear();
	if (main)
		obs_output_release(main);
}

// ---- configuration -------------------------------------------------------------

void OutputManager::syncTargets(const std::vector<StreamTarget> &targets)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);

		std::vector<std::unique_ptr<Entry>> next;
		next.reserve(targets.size());

		for (const auto &t : targets) {
			auto it = std::find_if(entries_.begin(), entries_.end(),
					       [&](const std::unique_ptr<Entry> &e) { return e && e->cfg.id == t.id; });
			if (it == entries_.end()) {
				auto e = std::make_unique<Entry>();
				e->cfg = t;
				e->status.id = t.id;
				next.push_back(std::move(e));
				continue;
			}

			std::unique_ptr<Entry> e = std::move(*it);
			const bool paramsChanged = !sameStreamParams(e->cfg, t);
			e->cfg = t;
			if (paramsChanged && e->out) {
				e->restartRequested = true;
				e->out->stop();
				e->status.state = TargetState::Stopping;
				e->status.message = "Applying new settings";
			}
			next.push_back(std::move(e));
		}

		// Whatever is left in entries_ was removed from the configuration.
		for (auto &e : entries_) {
			if (e && e->out)
				graveyard_.push_back(std::move(e->out));
		}
		entries_ = std::move(next);
	}
	{
		std::lock_guard<std::mutex> lock(queueMutex_);
		wake_ = true;
	}
	cv_.notify_one();
	notify();
}

void OutputManager::setVideoProvider(Canvas canvas, std::function<video_t *()> provider)
{
	std::lock_guard<std::mutex> lock(mutex_);
	providers_[canvas == Canvas::Vertical ? 1 : 0] = std::move(provider);
}

void OutputManager::setChangeCallback(std::function<void()> cb)
{
	std::lock_guard<std::mutex> lock(callbackMutex_);
	onChanged_ = std::move(cb);
}

void OutputManager::notify()
{
	std::lock_guard<std::mutex> lock(callbackMutex_);
	if (onChanged_)
		onChanged_();
}

// ---- user actions ----------------------------------------------------------------

OutputManager::Entry *OutputManager::findLocked(const std::string &id)
{
	for (auto &e : entries_)
		if (e->cfg.id == id)
			return e.get();
	return nullptr;
}

void OutputManager::startLocked(Entry &e)
{
	if (e.out)
		return;
	e.retryPending = false;
	e.restartRequested = false;

	StartContext ctx;
	if (e.cfg.mode == OutputMode::CopyMain) {
		if (!mainActive_ || !mainOutput_) {
			e.status.state = TargetState::WaitingMain;
			e.status.message = "Waiting for the main stream";
			return;
		}
		ctx.mainOutput = mainOutput_;
	} else {
		const auto &provider = providers_[e.cfg.canvas == Canvas::Vertical ? 1 : 0];
		if (provider)
			ctx.video = provider();
		else if (e.cfg.canvas == Canvas::Horizontal)
			ctx.video = obs_get_video();
	}

	auto out = std::make_unique<StreamOutput>(e.cfg, ++e.generation, makeSink());
	std::string error;
	if (!out->start(ctx, error)) {
		obs_log(LOG_WARNING, "[%s] could not start: %s", e.cfg.name.c_str(), error.c_str());
		e.status.state = TargetState::Error;
		e.status.message = error;
		e.status.wanted = false;
		graveyard_.push_back(std::move(out));
		return;
	}

	e.out = std::move(out);
	e.status.state = e.attempts > 0 ? TargetState::Reconnecting : TargetState::Connecting;
	e.status.message = e.attempts > 0 ? "Reconnecting..." : "Connecting...";
	e.status.attempt = e.attempts;
	e.haveSample = false;
}

void OutputManager::stopLocked(Entry &e)
{
	e.status.wanted = false;
	e.retryPending = false;
	e.restartRequested = false;
	e.attempts = 0;
	e.status.attempt = 0;
	e.status.retryInSec = 0;

	if (e.out) {
		e.out->stop();
		e.status.state = TargetState::Stopping;
		e.status.message.clear();
	} else {
		e.status.state = TargetState::Idle;
		e.status.message.clear();
	}
}

void OutputManager::start(const std::string &id)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		Entry *e = findLocked(id);
		if (!e)
			return;
		e->status.wanted = true;
		e->attempts = 0;
		startLocked(*e);
	}
	{
		std::lock_guard<std::mutex> lock(queueMutex_);
		wake_ = true;
	}
	cv_.notify_one();
	notify();
}

void OutputManager::stop(const std::string &id)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (Entry *e = findLocked(id))
			stopLocked(*e);
	}
	notify();
}

void OutputManager::startAll()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		for (auto &e : entries_) {
			e->status.wanted = true;
			e->attempts = 0;
			startLocked(*e);
		}
	}
	notify();
}

void OutputManager::stopAll()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		for (auto &e : entries_)
			stopLocked(*e);
	}
	notify();
}

bool OutputManager::activeOnCanvas(Canvas canvas) const
{
	std::lock_guard lock(mutex_);
	for (const auto &e : entries_) {
		if (!e || e->cfg.canvas != canvas)
			continue;
		switch (e->status.state) {
		case TargetState::Connecting:
		case TargetState::Live:
		case TargetState::Reconnecting:
		case TargetState::Stopping:
			return true;
		default:
			break;
		}
	}
	return false;
}

bool OutputManager::anyWanted() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return std::any_of(entries_.begin(), entries_.end(), [](const auto &e) {
		return e->status.wanted || e->out != nullptr;
	});
}

std::vector<TargetStatus> OutputManager::statuses() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto now = Clock::now();

	std::vector<TargetStatus> out;
	out.reserve(entries_.size());
	for (const auto &e : entries_) {
		TargetStatus s = e->status;
		s.id = e->cfg.id;
		if (e->retryPending) {
			const auto left = std::chrono::duration_cast<std::chrono::seconds>(e->retryAt - now).count();
			s.retryInSec = left > 0 ? static_cast<int>(left) : 0;
		}
		out.push_back(std::move(s));
	}
	return out;
}

// ---- main stream -----------------------------------------------------------------

void OutputManager::onMainStreamStarted()
{
	// Fetch on the UI thread; the frontend returns a new reference.
	obs_output_t *fresh = obs_frontend_get_streaming_output();
	obs_output_t *old = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		old = mainOutput_;
		mainOutput_ = fresh;
		mainActive_ = fresh != nullptr;

		for (auto &e : entries_) {
			if (e->status.wanted || e->cfg.enabled) {
				e->status.wanted = true;
				e->attempts = 0;
				startLocked(*e);
			}
		}
	}
	if (old)
		obs_output_release(old);
	notify();
}

void OutputManager::onMainStreamStopping()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		mainActive_ = false; // no retry may grab the encoders that are going away
		for (auto &e : entries_) {
			// Copy targets cannot outlive the encoders; the auto-start group follows the main stream.
			if (e->cfg.mode == OutputMode::CopyMain || e->cfg.enabled)
				stopLocked(*e);
		}
	}
	notify();
}

void OutputManager::onMainStreamStopped()
{
	obs_output_t *old = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		mainActive_ = false;
		old = mainOutput_;
		mainOutput_ = nullptr;
	}
	if (old)
		obs_output_release(old);
	notify();
}

// ---- worker --------------------------------------------------------------------------

OutputEventSink OutputManager::makeSink()
{
	return [this](OutputEvent ev) {
		{
			std::lock_guard<std::mutex> lock(queueMutex_);
			events_.push_back(std::move(ev));
		}
		cv_.notify_one();
	};
}

void OutputManager::scheduleRetryLocked(Entry &e, const std::string &reason)
{
	e.attempts++;
	e.status.attempt = e.attempts;

	if (e.cfg.maxRetries > 0 && e.attempts > e.cfg.maxRetries) {
		e.status.state = TargetState::Error;
		e.status.message = "Gave up after " + std::to_string(e.cfg.maxRetries) + " attempts: " + reason;
		e.status.wanted = false;
		e.attempts = 0;
		return;
	}

	const int shift = std::min(e.attempts - 1, 5);
	const int delay = std::min(e.cfg.retryDelaySec << shift, kMaxBackoffSec);
	e.retryAt = Clock::now() + std::chrono::seconds(delay);
	e.retryPending = true;
	e.status.state = TargetState::Reconnecting;
	e.status.message = reason;
	obs_log(LOG_WARNING, "[%s] %s; retry %d in %d s", e.cfg.name.c_str(), reason.c_str(), e.attempts, delay);
}

bool OutputManager::handleEvent(const OutputEvent &ev)
{
	std::lock_guard<std::mutex> lock(mutex_);
	Entry *e = findLocked(ev.targetId);
	if (!e || !e->out || e->out->generation() != ev.generation)
		return false; // stale event from an output that was already replaced

	if (ev.type == OutputEvent::Type::Started) {
		e->status.state = TargetState::Live;
		e->status.message.clear();
		e->status.attempt = 0;
		e->attempts = 0;
		e->haveSample = false;
		obs_log(LOG_INFO, "[%s] live", e->cfg.name.c_str());
		return true;
	}

	// Stopped: always dispose of the output on the worker, never inside the signal callback.
	graveyard_.push_back(std::move(e->out));
	e->status.kbps = 0.0;
	e->status.fps = 0.0;
	e->haveSample = false;

	if (e->restartRequested && e->status.wanted) {
		startLocked(*e);
		return true;
	}
	e->restartRequested = false;

	if (!e->status.wanted || ev.code == OBS_OUTPUT_SUCCESS) {
		e->status.wanted = false;
		e->status.state = TargetState::Idle;
		e->status.message.clear();
		return true;
	}

	if (isFatalStopCode(ev.code) || !e->cfg.autoReconnect) {
		e->status.wanted = false;
		e->status.state = TargetState::Error;
		e->status.message = ev.error;
		return true;
	}

	scheduleRetryLocked(*e, ev.error);
	return true;
}

bool OutputManager::runRetries()
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto now = Clock::now();
	bool changed = false;

	for (auto &e : entries_) {
		if (!e->retryPending || now < e->retryAt)
			continue;
		e->retryPending = false;
		changed = true;

		if (!e->status.wanted) {
			e->status.state = TargetState::Idle;
			continue;
		}
		if (e->cfg.mode == OutputMode::CopyMain && !mainActive_) {
			e->status.wanted = false;
			e->status.state = TargetState::Idle;
			e->status.message.clear();
			continue;
		}
		startLocked(*e);
	}
	return changed;
}

void OutputManager::sampleStats()
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto now = Clock::now();

	for (auto &e : entries_) {
		if (!e->out || e->status.state != TargetState::Live) {
			e->status.kbps = 0.0;
			e->status.fps = 0.0;
			e->haveSample = false;
			continue;
		}

		const OutputStats s = e->out->stats();
		if (e->haveSample) {
			const double dt = std::chrono::duration<double>(now - e->lastSample).count();
			if (dt > 0.2) {
				const uint64_t dBytes = s.bytes >= e->lastBytes ? s.bytes - e->lastBytes : 0;
				const int dFrames = std::max(s.frames - e->lastFrames, 0);
				e->status.kbps = static_cast<double>(dBytes) * 8.0 / dt / 1000.0;
				e->status.fps = static_cast<double>(dFrames) / dt;
			}
		}
		e->status.dropped = s.dropped;
		e->lastBytes = s.bytes;
		e->lastFrames = s.frames;
		e->lastSample = now;
		e->haveSample = true;
	}
}

void OutputManager::emptyGraveyard()
{
	std::vector<std::unique_ptr<StreamOutput>> doomed;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		doomed.swap(graveyard_);
	}
	doomed.clear(); // StreamOutput destructors run here, without holding any lock
}

void OutputManager::workerLoop()
{
	auto lastTick = Clock::now();

	for (;;) {
		std::vector<OutputEvent> events;
		{
			std::unique_lock<std::mutex> lock(queueMutex_);
			cv_.wait_for(lock, 250ms, [&]() { return stopping_ || wake_ || !events_.empty(); });
			if (stopping_)
				break;
			events.swap(events_);
			wake_ = false;
		}

		bool changed = false;
		for (const auto &ev : events)
			changed = handleEvent(ev) || changed;
		changed = runRetries() || changed;

		const auto now = Clock::now();
		if (now - lastTick >= 1s) {
			sampleStats();
			lastTick = now;
			changed = true;
		}

		emptyGraveyard();
		if (changed)
			notify();
	}
	emptyGraveyard();
}

} // namespace amadeus
