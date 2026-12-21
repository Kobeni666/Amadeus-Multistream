#pragma once

#include <string>
#include <vector>

#include <obs-data.h>

#include "config-types.hpp"

namespace amadeus {

enum class LoadStatus {
	Loaded,   // file read and parsed
	NotFound, // no file (first run)
	Invalid,  // file exists but is not valid JSON
};

// Reads `path` into `out`. Missing fields fall back to the defaults in config-types.hpp.
LoadStatus loadSettings(const std::string &path, Settings &out);

// Writes `settings` atomically (temp file + backup handled by libobs).
bool saveSettings(const std::string &path, const Settings &settings);

// Vertical scenes are stored inside the OBS scene collection (see VerticalEngine), because
// they reference sources by name. The caller owns the returned array (obs_data_array_release).
obs_data_array_t *verticalScenesToArray(const std::vector<VerticalScene> &scenes);
std::vector<VerticalScene> verticalScenesFromArray(obs_data_array_t *array);

} // namespace amadeus
