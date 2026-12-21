#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <obs.h>

#include "config/config-types.hpp"
#include "stream-output.hpp"

namespace amadeus {

enum class TargetState {
	Idle,
	WaitingMain,  // "copy main output" target waiting for the main stream
	Connecting,
	Live,
	Reconnecting, // connection lost, retry scheduled or in progress
	Stopping,
	Error,        // gave up (fatal error or retries exhausted)
};

struct TargetStatus {
	std::string id;
	TargetState state = TargetState::Idle;
	bool wanted = false;     // the user (or auto start) wants this target running
	std::string message;     // last error / info
	double kbps = 0.0;       // measured, only while Live
	double fps = 0.0;        // measured, only while Live
	int dropped = 0;         // frames dropped by this output
	int attempt = 0;         // reconnect attempt number (0 = none)
	int retryInSec = 0;      // seconds until the next attempt (Reconnecting)
};

// Owns every secondary RTMP output. Each target has its own state machine and
// reconnection loop: one server failing never touches the others.
//
// Threading: public methods may be called from any thread. A worker thread consumes
// libobs signals, runs retries and samples bitrate/FPS once per second.
class OutputManager {
public:
	static OutputManager &instance();

	void init();     // starts the worker (idempotent)
	void shutdown(); // stops every output, joins the worker (idempotent)

	// Makes the target list match the configuration (add / update / remove).
	void syncTargets(const std::vector<StreamTarget> &targets);

	void start(const std::string &id);
	void stop(const std::string &id);
	void startAll();
	void stopAll();

	bool anyWanted() const;
	// True while a target of `canvas` is connecting / live / reconnecting / stopping.
	bool activeOnCanvas(Canvas canvas) const;
	std::vector<TargetStatus> statuses() const; // same order as the configuration

	// Main stream (frontend) notifications. Call from the UI thread.
	void onMainStreamStarted();
	void onMainStreamStopping();
	void onMainStreamStopped();

	// Video pipeline used by Custom targets of a canvas. Without a provider the
	// horizontal canvas uses obs_get_video() and the vertical one is unavailable.
	void setVideoProvider(Canvas canvas, std::function<video_t *()> provider);

	// Called (from the worker or the caller's thread) when any status changed.
	// Must be cheap and non-blocking, e.g. post to the Qt event loop.
	void setChangeCallback(std::function<void()> cb);

private:
	OutputManager();
	~OutputManager();

	struct Entry;
	using Clock = std::chrono::steady_clock;

	Entry *findLocked(const std::string &id);
	void startLocked(Entry &e);
	void stopLocked(Entry &e);
	void scheduleRetryLocked(Entry &e, const std::string &reason);

	void workerLoop();
	bool handleEvent(const OutputEvent &ev);
	bool runRetries();
	void sampleStats();
	void emptyGraveyard();
	void notify();
	OutputEventSink makeSink();

	mutable std::mutex mutex_; // entries_, main stream state, providers
	std::vector<std::unique_ptr<Entry>> entries_;
	std::vector<std::unique_ptr<StreamOutput>> graveyard_; // destroyed on the worker thread
	obs_output_t *mainOutput_ = nullptr;                    // owned reference
	bool mainActive_ = false;
	std::function<video_t *()> providers_[2];

	std::mutex queueMutex_; // events_, wake_, stopping_
	std::condition_variable cv_;
	std::vector<OutputEvent> events_;
	bool wake_ = false;
	bool stopping_ = false;
	std::thread worker_;
	bool running_ = false;

	std::mutex callbackMutex_;
	std::function<void()> onChanged_;
};

} // namespace amadeus
