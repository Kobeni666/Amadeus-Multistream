#pragma once

#include <functional>
#include <mutex>
#include <string>

#include "config-types.hpp"

namespace amadeus {

// True for rtmp:// and rtmps:// URLs with a non-empty host part.
bool isValidServerUrl(const std::string &url);

// Thread-safe owner of the persistent configuration
// (obs_module_config_path("config.json")).
class ConfigManager {
public:
	static ConfigManager &instance();

	// Reads config.json. Always leaves a usable, normalized configuration behind
	// (defaults on first run or when the file is corrupt). Returns false only if
	// the file was corrupt/unreadable.
	bool load();

	// Writes the current configuration to disk.
	bool save();

	// Copy of the current configuration (safe to use from any thread).
	Settings snapshot() const;

	// Applies `fn` to the configuration under the lock, then normalizes and saves.
	void update(const std::function<void(Settings &)> &fn);

	// Selects (creating if needed) the amadeus profile linked to an OBS profile.
	// Returns the id of the active profile.
	std::string activateProfileForObs(const std::string &obsProfileName);

	std::string path() const;

	static std::string newId();

private:
	ConfigManager() = default;

	static std::string resolvePath();
	void normalizeLocked();
	bool saveLocked();

	mutable std::mutex mutex_;
	Settings settings_;
	std::string path_;
	bool readOnly_ = false; // config written by a newer amadeus: never overwrite it
};

} // namespace amadeus
