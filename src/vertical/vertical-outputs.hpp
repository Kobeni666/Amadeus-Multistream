#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>

#include <obs.h>

#include "config/config-types.hpp"

namespace amadeus {

enum class RecState { Idle, Starting, Active, Stopping };

struct VerticalOutputsStatus {
	RecState recording = RecState::Idle;
	RecState replay = RecState::Idle;
	std::string message;           // last error / info (empty when fine)
	std::string lastRecordingPath; // last finished recording
	std::string lastReplayPath;    // last saved replay clip
};

// Recording and Replay Buffer fed by the vertical canvas, independent from the main
// outputs (own encoders, own files). Runs only while the VerticalEngine is running.
//
// Threading: call from the UI thread. libobs signals only flip atomics; finished outputs
// are destroyed in poll() (call it from a UI timer) or by the next start/stop call.
class VerticalOutputs {
public:
	static VerticalOutputs &instance();

	bool startRecording(std::string &error);
	void stopRecording();
	bool startReplay(std::string &error);
	void stopReplay();
	bool saveReplay(std::string &error); // clip of the last `replaySeconds`

	// Anything holding the vertical video pipeline (blocks stopping the canvas).
	bool anyActive() const;

	VerticalOutputsStatus status() const;
	void poll();                                  // reap finished outputs
	void shutdown();                              // force-stop everything (module unload)
	void setChangeCallback(std::function<void()> cb);

	// Hotkeys (frontend hotkeys, bindings persisted in the scene collection).
	void registerHotkeys();
	void unregisterHotkeys();
	void saveHotkeys(obs_data_t *data) const;
	void loadHotkeys(obs_data_t *data);

private:
	VerticalOutputs() = default;
	struct Slot {
		obs_output_t *out = nullptr;
		obs_encoder_t *venc = nullptr;
		obs_encoder_t *aenc = nullptr;
		std::atomic<bool> started{false};
		std::atomic<bool> finished{false};
		std::atomic<bool> saved{false}; // a replay clip was written
		std::atomic<int> code{0};
		bool stopRequested = false;
		std::string path;      // recording file
		std::string lastError; // guarded by mutex_
	};

	bool createPair(const VerticalOutputSettings &s, const char *tag, Slot &slot, std::string &error);
	bool wire(Slot &slot, const char *type, const char *name, obs_data_t *settings, std::string &error);
	void destroy(Slot &slot);
	void reap(Slot &slot, bool isRecording);
	RecState stateOf(const Slot &slot) const;
	void notify();
	void onHotkey(int action);

	static void onStart(void *p, calldata_t *cd);
	static void onStop(void *p, calldata_t *cd);
	static void onSaved(void *p, calldata_t *cd);

	mutable std::mutex mutex_;
	Slot rec_;
	Slot replay_;
	std::string message_;
	std::string lastRecording_;
	std::string lastReplay_;
	std::function<void()> onChanged_;
	std::mutex cbMutex_;

	obs_hotkey_id hotkeys_[3] = {OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID};
	bool hotkeysRegistered_ = false;
};

} // namespace amadeus
