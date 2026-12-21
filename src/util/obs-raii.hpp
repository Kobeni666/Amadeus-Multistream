#pragma once

#include <memory>

#include <obs.h>

namespace amadeus {

struct ObsDataDeleter {
	void operator()(obs_data_t *d) const noexcept { obs_data_release(d); }
};
using ObsDataPtr = std::unique_ptr<obs_data_t, ObsDataDeleter>;

} // namespace amadeus
