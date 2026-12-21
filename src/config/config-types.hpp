#pragma once

#include <string>
#include <vector>

namespace amadeus {

// Bump when the on-disk layout changes in a way older builds cannot read.
inline constexpr int kConfigVersion = 1;

enum class Canvas { Horizontal, Vertical };

// How a target gets its encoded video/audio.
enum class OutputMode {
	CopyMain, // share the encoders of the main stream: no extra GPU/CPU encode
	Custom,   // own encoders (own resolution, bitrate, preset...)
};

// One RTMP/RTMPS output (Twitch, YouTube, Kick, TikTok, custom...).
struct StreamTarget {
	std::string id;
	std::string name;
	std::string platform = "custom"; // twitch | youtube | kick | tiktok | facebook | custom
	std::string server;              // rtmp:// or rtmps:// URL
	std::string key;                 // stream key (stored in plain text, see README)
	Canvas canvas = Canvas::Horizontal;
	bool enabled = true; // started together with the main stream (and stopped with it)
	OutputMode mode = OutputMode::CopyMain;

	// Custom encoder settings (OutputMode::Custom only)
	int width = 0;  // 0 = native size of the canvas
	int height = 0; // 0 = native size of the canvas
	std::string videoEncoder; // encoder id (e.g. obs_x264); empty = obs_x264
	std::string encoderPreset; // encoder specific preset; empty = encoder default
	int videoBitrate = 6000;  // kbps
	int keyintSec = 2;        // keyframe interval in seconds
	std::string audioEncoder = "ffmpeg_aac";
	int audioBitrate = 160; // kbps
	int audioTrack = 1;     // 1-6

	// Reconnection (per target, never affects the other targets)
	bool autoReconnect = true;
	int retryDelaySec = 2; // initial delay, doubled on every attempt up to 30 s
	int maxRetries = 0;    // 0 = keep trying forever
};

// A source placed inside a vertical scene (positions/crops are in vertical canvas pixels).
struct VerticalItem {
	std::string source; // OBS source name (from the main scene collection)
	float x = 0.0f;
	float y = 0.0f;
	float scaleX = 1.0f;
	float scaleY = 1.0f;
	float rotation = 0.0f;
	int cropLeft = 0; // crop is in source pixels
	int cropTop = 0;
	int cropRight = 0;
	int cropBottom = 0;
	bool visible = true;
	bool locked = false;
};

// Lives in the OBS scene collection (not in config.json): sources are referenced by name.
struct VerticalScene {
	std::string id;
	std::string name;
	std::vector<std::string> linkedScenes; // main OBS scenes that switch to this vertical scene
	std::vector<VerticalItem> items;       // bottom to top
};

// Recording / Replay Buffer of the vertical canvas (independent of the main outputs).
struct VerticalOutputSettings {
	std::string directory; // empty = the main OBS recording folder
	std::string format = "mkv";                              // mkv | mp4
	std::string filenameFormat = "%CCYY-%MM-%DD %hh-%mm-%ss vertical";
	std::string videoEncoder = "obs_x264";
	std::string encoderPreset;
	int videoBitrate = 8000; // kbps
	int keyintSec = 2;
	std::string audioEncoder = "ffmpeg_aac";
	int audioBitrate = 160; // kbps
	int audioTrack = 1;     // 1-6
	int replaySeconds = 30; // Replay Buffer length
};

// Scene transition used when a preview scene goes to program.
struct TransitionSettings {
	std::string type = "fade"; // cut | fade | fade_black
	int durationMs = 300;      // ignored by "cut"
};

struct VerticalCanvas {
	bool enabled = false; // canvas (obs_view_t + video pipeline) is running; no GPU use when false
	int width = 1080;
	int height = 1920;
	int fps = 60; // 0 = same as the main canvas; never above the main canvas rate
	bool studioMode = false; // true: edit in Preview, send to Program with a transition
	TransitionSettings transition;
	VerticalOutputSettings output;
};

// One chat dock. Slots are fixed (slot1..slot4) so their dock ids never change and OBS keeps
// their position; the platform / channel assigned to a slot can be swapped freely.
struct ChatSlot {
	std::string id;       // "slot1".."slot4"
	std::string platform; // twitch | kick | youtube | tiktok | custom
	std::string channel;  // twitch/kick: channel name, youtube: video id
	std::string url;      // full URL; wins over `channel` (always used by tiktok / custom)
};

// A named window layout (QMainWindow::saveState, base64). Empty state = "not captured yet".
struct Workspace {
	std::string name;
	std::string state;
};

struct Profile {
	std::string id;
	std::string name;
	std::string obsProfile; // linked OBS profile name (empty = not linked yet)
	VerticalCanvas vertical;
	TransitionSettings mainTransition; // Studio Mode transition of the main canvas
	std::vector<StreamTarget> targets;
};

struct Settings {
	int version = kConfigVersion;
	std::string activeProfileId;
	std::vector<Profile> profiles;
	std::vector<std::string> seededDocks; // dock ids whose first-run default was already applied
	std::vector<ChatSlot> chats;    // global (not per OBS profile)
	std::vector<Workspace> workspaces; // layout presets of the top bar (global)
	std::string activeWorkspace;
	bool swapDefaultApplied = false; // one-time: OBS "swap preview/program" default switched off
	bool replaceObsPreview = false; // Main Canvas dock takes the place of OBS' own preview

	Profile *activeProfile()
	{
		for (auto &p : profiles)
			if (p.id == activeProfileId)
				return &p;
		return nullptr;
	}

	const Profile *activeProfile() const
	{
		for (const auto &p : profiles)
			if (p.id == activeProfileId)
				return &p;
		return nullptr;
	}
};

} // namespace amadeus
