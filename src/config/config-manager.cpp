#include "config-manager.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
#include <random>
#include <utility>

#include <obs-module.h>
#include <plugin-support.h>
#include <util/bmem.h>
#include <util/platform.h>

#include "config-serialization.hpp"

namespace amadeus {

namespace {

constexpr int kMinCanvasSize = 16;
constexpr int kMaxCanvasSize = 8192;

} // namespace

bool isValidServerUrl(const std::string &url)
{
	for (const char *scheme : {"rtmp://", "rtmps://"}) {
		const std::string prefix = scheme;
		if (url.size() > prefix.size() && url.compare(0, prefix.size(), prefix) == 0)
			return true;
	}
	return false;
}

ConfigManager &ConfigManager::instance()
{
	static ConfigManager inst;
	return inst;
}

std::string ConfigManager::newId()
{
	static thread_local std::mt19937_64 rng{std::random_device{}()};
	char buf[17];
	std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(rng()));
	return buf;
}

std::string ConfigManager::resolvePath()
{
	std::unique_ptr<char, void (*)(void *)> raw(obs_module_config_path("config.json"), bfree);
	if (!raw)
		return {};

	std::string path = raw.get();
	const auto sep = path.find_last_of("/\\");
	if (sep != std::string::npos) {
		const std::string dir = path.substr(0, sep);
		if (os_mkdirs(dir.c_str()) < 0)
			obs_log(LOG_WARNING, "could not create config directory: %s", dir.c_str());
	}
	return path;
}

std::string ConfigManager::path() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return path_;
}

void ConfigManager::normalizeLocked()
{
	if (settings_.profiles.empty()) {
		Profile p;
		p.id = newId();
		p.name = "Default";
		settings_.profiles.push_back(std::move(p));
	}

	// Chat slots: exactly slot1..slot4, in that order (their dock ids must never change).
	{
		static const char *const kDefaultPlatforms[4] = {"twitch", "kick", "youtube", "tiktok"};
		std::vector<ChatSlot> slots(4);
		for (size_t i = 0; i < 4; ++i) {
			slots[i].id = "slot" + std::to_string(i + 1);
			slots[i].platform = kDefaultPlatforms[i];
		}
		for (const auto &c : settings_.chats)
			for (auto &slot : slots)
				if (slot.id == c.id) {
					slot = c;
					break;
				}
		for (auto &slot : slots) {
			const bool known = slot.platform == "twitch" || slot.platform == "kick" ||
					   slot.platform == "youtube" || slot.platform == "tiktok" ||
					   slot.platform == "custom";
			if (!known)
				slot.platform = "custom";
			// Only http(s) pages may be loaded in a chat panel.
			if (!slot.url.empty() && slot.url.rfind("https://", 0) != 0 && slot.url.rfind("http://", 0) != 0)
				slot.url.clear();
		}
		settings_.chats = std::move(slots);
	}

	// Workspaces: unique non-empty names; defaults if none; active must exist.
	{
		std::vector<Workspace> ws;
		for (auto &w : settings_.workspaces) {
			if (w.name.empty() || w.name.size() > 40)
				continue;
			const bool dup = std::any_of(ws.begin(), ws.end(), [&](const Workspace &o) { return o.name == w.name; });
			if (!dup)
				ws.push_back(w);
		}
		if (ws.empty())
			for (const char *n : {"Live", "Build", "User", "Vertical", "Main", "Overlays", "Extensions"})
				ws.push_back({n, {}});
		settings_.workspaces = std::move(ws);
		const auto &list = settings_.workspaces;
		if (std::none_of(list.begin(), list.end(),
				 [&](const Workspace &w) { return w.name == settings_.activeWorkspace; }))
			settings_.activeWorkspace = list.front().name;
	}

	auto normalizeTransition = [](TransitionSettings &t) {
		if (t.type != "cut" && t.type != "fade" && t.type != "fade_black")
			t.type = "fade";
		t.durationMs = std::clamp(t.durationMs, 0, 10000);
	};

	for (auto &p : settings_.profiles) {
		if (p.id.empty())
			p.id = newId();
		if (p.name.empty())
			p.name = "Default";
		normalizeTransition(p.vertical.transition);
		normalizeTransition(p.mainTransition);

		p.vertical.width = std::clamp(p.vertical.width, kMinCanvasSize, kMaxCanvasSize);
		p.vertical.height = std::clamp(p.vertical.height, kMinCanvasSize, kMaxCanvasSize);
		if (p.vertical.fps < 0)
			p.vertical.fps = 0;

		for (auto &t : p.targets) {
			if (t.id.empty())
				t.id = newId();
			t.videoBitrate = std::clamp(t.videoBitrate, 100, 100000);
			t.audioBitrate = std::clamp(t.audioBitrate, 32, 640);
			t.audioTrack = std::clamp(t.audioTrack, 1, 6);
			t.keyintSec = std::clamp(t.keyintSec, 0, 10);
			t.retryDelaySec = std::clamp(t.retryDelaySec, 1, 300);
			t.maxRetries = std::max(t.maxRetries, 0);
			// Encoders need even dimensions; 0 means "native canvas size".
			t.width = t.width <= 0 ? 0 : std::min(t.width, kMaxCanvasSize) & ~1;
			t.height = t.height <= 0 ? 0 : std::min(t.height, kMaxCanvasSize) & ~1;
			if (t.audioEncoder.empty())
				t.audioEncoder = "ffmpeg_aac";
		}
		VerticalOutputSettings &o = p.vertical.output;
		o.videoBitrate = std::clamp(o.videoBitrate, 100, 100000);
		o.audioBitrate = std::clamp(o.audioBitrate, 32, 640);
		o.audioTrack = std::clamp(o.audioTrack, 1, 6);
		o.keyintSec = std::clamp(o.keyintSec, 0, 10);
		o.replaySeconds = std::clamp(o.replaySeconds, 5, 1800);
		if (o.format != "mp4" && o.format != "mkv")
			o.format = "mkv";
		if (o.videoEncoder.empty())
			o.videoEncoder = "obs_x264";
		if (o.audioEncoder.empty())
			o.audioEncoder = "ffmpeg_aac";
		if (o.filenameFormat.empty())
			o.filenameFormat = VerticalOutputSettings{}.filenameFormat;
	}

	if (!settings_.activeProfile())
		settings_.activeProfileId = settings_.profiles.front().id;

	// Keep the version of a newer file intact; we never write it back (readOnly_).
	if (settings_.version < kConfigVersion)
		settings_.version = kConfigVersion;
}

bool ConfigManager::saveLocked()
{
	if (path_.empty())
		return false;
	if (readOnly_) {
		obs_log(LOG_WARNING, "config.json was written by a newer version of amadeus; not overwriting it");
		return false;
	}
	if (!saveSettings(path_, settings_)) {
		obs_log(LOG_ERROR, "failed to write %s", path_.c_str());
		return false;
	}
	return true;
}

bool ConfigManager::load()
{
	std::lock_guard<std::mutex> lock(mutex_);

	path_ = resolvePath();
	readOnly_ = false;
	settings_ = Settings{};

	if (path_.empty()) {
		obs_log(LOG_ERROR, "could not resolve the config path; running with defaults, nothing will be saved");
		normalizeLocked();
		return false;
	}

	Settings loaded;
	switch (loadSettings(path_, loaded)) {
	case LoadStatus::Loaded:
		if (loaded.version > kConfigVersion) {
			obs_log(LOG_WARNING, "config.json version %d is newer than supported (%d); it will be kept read-only",
				loaded.version, kConfigVersion);
			readOnly_ = true;
		}
		settings_ = std::move(loaded);
		normalizeLocked();
		obs_log(LOG_INFO, "loaded %zu profile(s) from %s", settings_.profiles.size(), path_.c_str());
		return true;

	case LoadStatus::NotFound:
		obs_log(LOG_INFO, "no config found, creating defaults at %s", path_.c_str());
		normalizeLocked();
		saveLocked();
		return true;

	case LoadStatus::Invalid: {
		const std::string corrupt = path_ + ".corrupt";
		obs_log(LOG_ERROR, "config.json is not valid JSON; moving it to %s and starting fresh", corrupt.c_str());
		if (os_rename(path_.c_str(), corrupt.c_str()) != 0)
			obs_log(LOG_WARNING, "could not move the corrupt config aside");
		normalizeLocked();
		saveLocked();
		return false;
	}
	}
	return false;
}

bool ConfigManager::save()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return saveLocked();
}

Settings ConfigManager::snapshot() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return settings_;
}

void ConfigManager::update(const std::function<void(Settings &)> &fn)
{
	std::lock_guard<std::mutex> lock(mutex_);
	fn(settings_);
	normalizeLocked();
	saveLocked();
}

std::string ConfigManager::activateProfileForObs(const std::string &obsProfileName)
{
	std::lock_guard<std::mutex> lock(mutex_);

	auto &profiles = settings_.profiles;
	auto it = std::find_if(profiles.begin(), profiles.end(),
			       [&](const Profile &p) { return p.obsProfile == obsProfileName; });

	if (it == profiles.end()) {
		// First run: adopt the untouched default profile instead of leaving it orphaned.
		if (profiles.size() == 1 && profiles.front().obsProfile.empty()) {
			it = profiles.begin();
		} else {
			Profile p;
			p.id = newId();
			profiles.push_back(std::move(p));
			it = std::prev(profiles.end());
		}
		it->obsProfile = obsProfileName;
		if (!obsProfileName.empty())
			it->name = obsProfileName;
		obs_log(LOG_INFO, "linked amadeus profile '%s' to OBS profile '%s'", it->name.c_str(),
			obsProfileName.c_str());
	}

	settings_.activeProfileId = it->id;
	normalizeLocked();
	saveLocked();
	return settings_.activeProfileId;
}

} // namespace amadeus
