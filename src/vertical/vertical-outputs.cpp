#include "vertical-outputs.hpp"

#include <algorithm>
#include <cstdint>

#include <callback/calldata.h>
#include <callback/proc.h>
#include <callback/signal.h>
#include <obs-hotkey.h>
#include <plugin-support.h>
#include <util/bmem.h>
#include <util/platform.h>

#include "config/config-manager.hpp"
#include "util/obs-raii.hpp"
#include "vertical-engine.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

namespace amadeus {

namespace {

enum HotkeyAction { SaveReplay = 0, ToggleRecording = 1, ToggleReplay = 2 };

const char *const kHotkeyNames[3] = {"amadeus.vertical.save_replay", "amadeus.vertical.toggle_recording",
				     "amadeus.vertical.toggle_replay"};
const char *const kHotkeyTexts[3] = {"Hotkey.SaveReplay", "Hotkey.ToggleRecording", "Hotkey.ToggleReplay"};

VerticalOutputSettings currentSettings()
{
	const Settings s = ConfigManager::instance().snapshot();
	const Profile *p = s.activeProfile();
	return p ? p->vertical.output : VerticalOutputSettings{};
}

std::string defaultDirectory()
{
	// Same folder as the main OBS recordings.
	if (char *p = obs_frontend_get_current_record_output_path()) {
		std::string dir = p;
		bfree(p);
		return dir;
	}
	return {};
}

std::string joinPath(std::string dir, const std::string &file)
{
	if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
		dir += '/';
	return dir + file;
}

} // namespace

VerticalOutputs &VerticalOutputs::instance()
{
	static VerticalOutputs o;
	return o;
}

void VerticalOutputs::setChangeCallback(std::function<void()> cb)
{
	std::lock_guard lock(cbMutex_);
	onChanged_ = std::move(cb);
}

void VerticalOutputs::notify()
{
	std::function<void()> cb;
	{
		std::lock_guard lock(cbMutex_);
		cb = onChanged_;
	}
	if (cb)
		cb();
}

// ---- signals (any thread: only flip flags) ------------------------------------------------

void VerticalOutputs::onStart(void *p, calldata_t *)
{
	auto *slot = static_cast<Slot *>(p);
	slot->started.store(true);
	instance().notify();
}

void VerticalOutputs::onSaved(void *p, calldata_t *)
{
	static_cast<Slot *>(p)->saved.store(true);
	instance().notify();
}

void VerticalOutputs::onStop(void *p, calldata_t *cd)
{
	auto *slot = static_cast<Slot *>(p);
	long long code = 0;
	calldata_get_int(cd, "code", &code);
	slot->code.store(static_cast<int>(code));
	{
		const char *err = nullptr;
		calldata_get_string(cd, "last_error", &err);
		std::lock_guard lock(instance().mutex_);
		slot->lastError = err ? err : "";
	}
	slot->finished.store(true);
	instance().notify();
}

// ---- creation -------------------------------------------------------------------------------

bool VerticalOutputs::createPair(const VerticalOutputSettings &s, const char *tag, Slot &slot, std::string &error)
{
	video_t *video = VerticalEngine::instance().video();
	if (!video) {
		error = "The vertical canvas is not running";
		return false;
	}

	const std::string vid = s.videoEncoder.empty() ? "obs_x264" : s.videoEncoder;
	ObsDataPtr vs(obs_encoder_defaults(vid.c_str()));
	if (!vs) {
		error = "Video encoder '" + vid + "' is not available";
		return false;
	}
	obs_data_set_string(vs.get(), "rate_control", "CBR");
	obs_data_set_int(vs.get(), "bitrate", s.videoBitrate);
	obs_data_set_int(vs.get(), "keyint_sec", s.keyintSec);
	if (!s.encoderPreset.empty())
		obs_data_set_string(vs.get(), "preset", s.encoderPreset.c_str());

	slot.venc = obs_video_encoder_create(vid.c_str(), (std::string("amadeus vertical video ") + tag).c_str(),
					     vs.get(), nullptr);
	if (!slot.venc) {
		error = "Could not create video encoder '" + vid + "'";
		return false;
	}
	obs_encoder_set_video(slot.venc, video);

	const std::string aid = s.audioEncoder.empty() ? "ffmpeg_aac" : s.audioEncoder;
	ObsDataPtr as(obs_encoder_defaults(aid.c_str()));
	if (!as) {
		error = "Audio encoder '" + aid + "' is not available";
		return false;
	}
	obs_data_set_int(as.get(), "bitrate", s.audioBitrate);
	const size_t mixer = static_cast<size_t>(std::max(s.audioTrack, 1) - 1);
	slot.aenc = obs_audio_encoder_create(aid.c_str(), (std::string("amadeus vertical audio ") + tag).c_str(),
					     as.get(), mixer, nullptr);
	if (!slot.aenc) {
		error = "Could not create audio encoder '" + aid + "'";
		return false;
	}
	obs_encoder_set_audio(slot.aenc, obs_get_audio());
	return true;
}

bool VerticalOutputs::wire(Slot &slot, const char *type, const char *name, obs_data_t *settings, std::string &error)
{
	slot.out = obs_output_create(type, name, settings, nullptr);
	if (!slot.out) {
		error = std::string("Could not create the '") + type + "' output";
		return false;
	}
	obs_output_set_video_encoder(slot.out, slot.venc);
	obs_output_set_audio_encoder(slot.out, slot.aenc, 0);

	signal_handler_t *sh = obs_output_get_signal_handler(slot.out);
	signal_handler_connect(sh, "start", &VerticalOutputs::onStart, &slot);
	signal_handler_connect(sh, "stop", &VerticalOutputs::onStop, &slot);
	if (std::string(type) == "replay_buffer")
		signal_handler_connect(sh, "saved", &VerticalOutputs::onSaved, &slot);
	return true;
}

void VerticalOutputs::destroy(Slot &slot)
{
	if (slot.out) {
		signal_handler_t *sh = obs_output_get_signal_handler(slot.out);
		signal_handler_disconnect(sh, "start", &VerticalOutputs::onStart, &slot);
		signal_handler_disconnect(sh, "stop", &VerticalOutputs::onStop, &slot);
		signal_handler_disconnect(sh, "saved", &VerticalOutputs::onSaved, &slot);
		obs_output_release(slot.out); // waits for the output thread; encoders are released after
		slot.out = nullptr;
	}
	if (slot.venc) {
		obs_encoder_release(slot.venc);
		slot.venc = nullptr;
	}
	if (slot.aenc) {
		obs_encoder_release(slot.aenc);
		slot.aenc = nullptr;
	}
	slot.started = false;
	slot.saved = false;
	slot.finished = false;
	slot.code = 0;
	slot.stopRequested = false;
}

RecState VerticalOutputs::stateOf(const Slot &slot) const
{
	if (!slot.out)
		return RecState::Idle;
	if (slot.stopRequested || slot.finished.load())
		return RecState::Stopping;
	return slot.started.load() ? RecState::Active : RecState::Starting;
}

void VerticalOutputs::reap(Slot &slot, bool isRecording)
{
	if (!slot.out || !slot.finished.load())
		return;

	const int code = slot.code.load();
	std::string err;
	{
		std::lock_guard lock(mutex_);
		err = slot.lastError;
	}
	const bool requested = slot.stopRequested;
	const std::string path = slot.path;
	destroy(slot);

	std::lock_guard lock(mutex_);
	if (isRecording && !path.empty() && (code == OBS_OUTPUT_SUCCESS || requested))
		lastRecording_ = path;
	if (code != OBS_OUTPUT_SUCCESS) {
		message_ = (isRecording ? "Vertical recording stopped: " : "Vertical replay buffer stopped: ") +
			   (err.empty() ? "error code " + std::to_string(code) : err);
		obs_log(LOG_WARNING, "%s", message_.c_str());
	} else {
		message_.clear();
	}
}

void VerticalOutputs::poll()
{
	if (replay_.out && replay_.saved.exchange(false)) {
		calldata_t cd;
		calldata_init(&cd);
		if (proc_handler_call(obs_output_get_proc_handler(replay_.out), "get_last_replay", &cd)) {
			const char *path = nullptr;
			calldata_get_string(&cd, "path", &path);
			if (path && *path) {
				std::lock_guard lock(mutex_);
				lastReplay_ = path;
			}
		}
		calldata_free(&cd);
		notify();
	}
	reap(rec_, true);
	reap(replay_, false);
}

// ---- recording ------------------------------------------------------------------------------

bool VerticalOutputs::startRecording(std::string &error)
{
	poll();
	if (rec_.out) {
		error = "Already recording";
		return false;
	}

	const VerticalOutputSettings s = currentSettings();
	std::string dir = s.directory.empty() ? defaultDirectory() : s.directory;
	if (dir.empty()) {
		error = "No recording folder configured";
		return false;
	}
	os_mkdirs(dir.c_str());

	char *name = os_generate_formatted_filename(s.format.c_str(), true, s.filenameFormat.c_str());
	if (!name) {
		error = "Invalid file name format";
		return false;
	}
	rec_.path = joinPath(dir, name);
	bfree(name);

	if (!createPair(s, "recording", rec_, error)) {
		destroy(rec_);
		return false;
	}
	ObsDataPtr settings(obs_data_create());
	obs_data_set_string(settings.get(), "path", rec_.path.c_str());
	if (!wire(rec_, "ffmpeg_muxer", "amadeus vertical recording", settings.get(), error)) {
		destroy(rec_);
		return false;
	}
	if (!obs_output_start(rec_.out)) {
		const char *e = obs_output_get_last_error(rec_.out);
		error = e && *e ? e : "The vertical recording could not start";
		destroy(rec_);
		return false;
	}
	{
		std::lock_guard lock(mutex_);
		message_.clear();
	}
	notify();
	return true;
}

void VerticalOutputs::stopRecording()
{
	poll();
	if (!rec_.out || rec_.stopRequested)
		return;
	rec_.stopRequested = true;
	obs_output_stop(rec_.out);
	notify();
}

// ---- replay buffer ----------------------------------------------------------------------------

bool VerticalOutputs::startReplay(std::string &error)
{
	poll();
	if (replay_.out) {
		error = "The replay buffer is already running";
		return false;
	}

	const VerticalOutputSettings s = currentSettings();
	std::string dir = s.directory.empty() ? defaultDirectory() : s.directory;
	if (dir.empty()) {
		error = "No recording folder configured";
		return false;
	}
	os_mkdirs(dir.c_str());

	if (!createPair(s, "replay", replay_, error)) {
		destroy(replay_);
		return false;
	}
	const int sizeMb = std::max(512, s.videoBitrate * s.replaySeconds / 4000 + 64); // 2x the expected size
	ObsDataPtr settings(obs_data_create());
	obs_data_set_string(settings.get(), "directory", dir.c_str());
	obs_data_set_string(settings.get(), "format", s.filenameFormat.c_str());
	obs_data_set_string(settings.get(), "extension", s.format.c_str());
	obs_data_set_int(settings.get(), "max_time_sec", s.replaySeconds);
	obs_data_set_int(settings.get(), "max_size_mb", sizeMb);
	if (!wire(replay_, "replay_buffer", "amadeus vertical replay buffer", settings.get(), error)) {
		destroy(replay_);
		return false;
	}
	if (!obs_output_start(replay_.out)) {
		const char *e = obs_output_get_last_error(replay_.out);
		error = e && *e ? e : "The vertical replay buffer could not start";
		destroy(replay_);
		return false;
	}
	{
		std::lock_guard lock(mutex_);
		message_.clear();
	}
	notify();
	return true;
}

void VerticalOutputs::stopReplay()
{
	poll();
	if (!replay_.out || replay_.stopRequested)
		return;
	replay_.stopRequested = true;
	obs_output_stop(replay_.out);
	notify();
}

bool VerticalOutputs::saveReplay(std::string &error)
{
	poll();
	if (!replay_.out || !replay_.started.load() || replay_.stopRequested) {
		error = "The vertical replay buffer is not running";
		return false;
	}

	proc_handler_t *ph = obs_output_get_proc_handler(replay_.out);
	calldata_t cd;
	calldata_init(&cd);
	const bool ok = proc_handler_call(ph, "save", &cd);
	calldata_free(&cd);
	if (!ok) {
		error = "Could not save the replay";
		return false;
	}

	notify();
	return true;
}

// ---- state --------------------------------------------------------------------------------------

bool VerticalOutputs::anyActive() const
{
	return rec_.out != nullptr || replay_.out != nullptr;
}

VerticalOutputsStatus VerticalOutputs::status() const
{
	VerticalOutputsStatus st;
	st.recording = stateOf(rec_);
	st.replay = stateOf(replay_);
	std::lock_guard lock(mutex_);
	st.message = message_;
	st.lastRecordingPath = lastRecording_;
	st.lastReplayPath = lastReplay_;
	return st;
}

void VerticalOutputs::shutdown()
{
	unregisterHotkeys();
	for (Slot *slot : {&rec_, &replay_}) {
		if (!slot->out)
			continue;
		obs_output_force_stop(slot->out);
		destroy(*slot);
	}
	std::lock_guard lock(cbMutex_);
	onChanged_ = nullptr;
}

// ---- hotkeys ------------------------------------------------------------------------------------

void VerticalOutputs::onHotkey(int action)
{
	std::string err;
	switch (action) {
	case SaveReplay:
		if (!saveReplay(err))
			obs_log(LOG_INFO, "vertical save replay: %s", err.c_str());
		break;
	case ToggleRecording:
		if (rec_.out)
			stopRecording();
		else if (!startRecording(err))
			obs_log(LOG_WARNING, "vertical recording: %s", err.c_str());
		break;
	case ToggleReplay:
		if (replay_.out)
			stopReplay();
		else if (!startReplay(err))
			obs_log(LOG_WARNING, "vertical replay buffer: %s", err.c_str());
		break;
	default:
		return;
	}
	if (!err.empty()) {
		std::lock_guard lock(mutex_);
		message_ = err;
	}
	notify();
}

void VerticalOutputs::registerHotkeys()
{
	if (hotkeysRegistered_)
		return;
	for (int i = 0; i < 3; ++i) {
		hotkeys_[i] = obs_hotkey_register_frontend(
			kHotkeyNames[i], obs_module_text(kHotkeyTexts[i]),
			[](void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed) {
				if (!pressed)
					return;
				// Hotkey callbacks run on the hotkey thread: hop to the UI thread.
				obs_queue_task(
					OBS_TASK_UI,
					[](void *p) {
						VerticalOutputs::instance().onHotkey(
							static_cast<int>(reinterpret_cast<intptr_t>(p)));
					},
					data, false);
			},
			reinterpret_cast<void *>(static_cast<intptr_t>(i)));
	}
	hotkeysRegistered_ = true;
}

void VerticalOutputs::unregisterHotkeys()
{
	if (!hotkeysRegistered_)
		return;
	for (auto &id : hotkeys_) {
		if (id != OBS_INVALID_HOTKEY_ID)
			obs_hotkey_unregister(id);
		id = OBS_INVALID_HOTKEY_ID;
	}
	hotkeysRegistered_ = false;
}

void VerticalOutputs::saveHotkeys(obs_data_t *data) const
{
	if (!hotkeysRegistered_)
		return;
	ObsDataPtr root(obs_data_create());
	for (int i = 0; i < 3; ++i) {
		obs_data_array_t *arr = obs_hotkey_save(hotkeys_[i]);
		obs_data_set_array(root.get(), kHotkeyNames[i], arr);
		obs_data_array_release(arr);
	}
	obs_data_set_obj(data, "amadeus_vertical_hotkeys", root.get());
}

void VerticalOutputs::loadHotkeys(obs_data_t *data)
{
	if (!hotkeysRegistered_)
		return;
	ObsDataPtr root(obs_data_get_obj(data, "amadeus_vertical_hotkeys"));
	if (!root)
		return;
	for (int i = 0; i < 3; ++i) {
		obs_data_array_t *arr = obs_data_get_array(root.get(), kHotkeyNames[i]);
		if (arr) {
			obs_hotkey_load(hotkeys_[i], arr);
			obs_data_array_release(arr);
		}
	}
}

} // namespace amadeus
