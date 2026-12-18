/*
amadeus - Multistream + Vertical Canvas suite for OBS Studio
Copyright (C) 2026 Amadeus Contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <memory>
#include <string>
#include <vector>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>
#include <util/bmem.h>

#include "config/config-manager.hpp"
#include "multistream/output-manager.hpp"
#include "ui/multistream-dock.hpp"
#include "ui/vertical-canvas-dock.hpp"
#include "ui/vertical-scenes-dock.hpp"
#include "ui/vertical-sources-dock.hpp"
#include "vertical/vertical-integration.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")
OBS_MODULE_AUTHOR("Amadeus Contributors")

MODULE_EXPORT const char *obs_module_name(void)
{
	return "Amadeus StreamSuite";
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("Plugin.Description");
}

namespace {

constexpr const char *kDockId = "amadeus-multistream";
constexpr const char *kCanvasDockId = "amadeus-vertical-canvas";
constexpr const char *kScenesDockId = "amadeus-vertical-scenes";
constexpr const char *kSourcesDockId = "amadeus-vertical-sources";

// Owned by the OBS main window once registered with obs_frontend_add_dock_by_id.
amadeus::MultistreamDock *g_dock = nullptr;
bool g_verticalDocks = false;

std::string currentObsProfile()
{
	std::unique_ptr<char, void (*)(void *)> name(obs_frontend_get_current_profile(), bfree);
	return name ? std::string(name.get()) : std::string();
}

// Pushes the targets of the active profile to the OutputManager (stops removed ones).
void syncOutputs()
{
	const amadeus::Settings settings = amadeus::ConfigManager::instance().snapshot();
	const amadeus::Profile *profile = settings.activeProfile();
	amadeus::OutputManager::instance().syncTargets(profile ? profile->targets
							       : std::vector<amadeus::StreamTarget>{});
}

void syncProfile()
{
	amadeus::ConfigManager::instance().activateProfileForObs(currentObsProfile());
	if (g_dock)
		g_dock->reload(); // also syncs the OutputManager
	else
		syncOutputs();
}

void addDock()
{
	if (g_dock)
		return;

	auto *dock = new amadeus::MultistreamDock();
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("Dock.Title"), dock)) {
		obs_log(LOG_WARNING, "could not register the amadeus dock");
		delete dock;
		return;
	}
	g_dock = dock;
}

void addVerticalDocks()
{
	if (g_verticalDocks)
		return;
	// Same dock ids are reused across reloads; OBS owns (and deletes) the widgets.
	auto *canvas = new amadeus::VerticalCanvasDock();
	if (!obs_frontend_add_dock_by_id(kCanvasDockId, obs_module_text("Canvas.Title"), canvas)) {
		delete canvas;
		return;
	}
	auto *scenes = new amadeus::VerticalScenesDock();
	if (!obs_frontend_add_dock_by_id(kScenesDockId, obs_module_text("Scenes.Title"), scenes))
		delete scenes;
	auto *sources = new amadeus::VerticalSourcesDock();
	if (!obs_frontend_add_dock_by_id(kSourcesDockId, obs_module_text("Sources.Title"), sources))
		delete sources;
	g_verticalDocks = true;
}

void removeVerticalDocks()
{
	if (!g_verticalDocks)
		return;
	obs_frontend_remove_dock(kCanvasDockId);
	obs_frontend_remove_dock(kScenesDockId);
	obs_frontend_remove_dock(kSourcesDockId);
	g_verticalDocks = false;
}

void onFrontendEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		syncProfile();
		addDock();
		addVerticalDocks();
		if (obs_frontend_streaming_active())
			amadeus::OutputManager::instance().onMainStreamStarted();
		break;

	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		syncProfile();
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		// The main encoders are running: targets that copy them can attach now.
		amadeus::OutputManager::instance().onMainStreamStarted();
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		// Copy targets must let go of the shared encoders before the main output releases them.
		amadeus::OutputManager::instance().onMainStreamStopping();
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		amadeus::OutputManager::instance().onMainStreamStopped();
		break;

	case OBS_FRONTEND_EVENT_EXIT:
		// Stop every secondary output while libobs is still fully alive (multistream targets,
		// then vertical recording/replay, then the vertical canvas itself). OBS tears the docks
		// down itself; just forget the pointers and flush the config.
		amadeus::vertical::shutdown();
		g_dock = nullptr;
		g_verticalDocks = false;
		amadeus::ConfigManager::instance().save();
		break;

	default:
		break;
	}

	// After the profile switch above so the vertical canvas reads the right profile.
	amadeus::vertical::onFrontendEvent(event);
}

} // namespace

bool obs_module_load(void)
{
	static_assert(LIBOBS_API_MAJOR_VER >= 30, "amadeus requires the OBS Studio 30+ SDK");

	if ((obs_get_version() >> 24) < 30) {
		obs_log(LOG_ERROR, "OBS Studio 30 or newer is required");
		return false;
	}

	amadeus::ConfigManager::instance().load();
	amadeus::OutputManager::instance().init();
	amadeus::vertical::init();
	obs_frontend_add_event_callback(onFrontendEvent, nullptr);

	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onFrontendEvent, nullptr);

	if (g_dock) {
		obs_frontend_remove_dock(kDockId);
		g_dock = nullptr;
	}

	removeVerticalDocks();
	amadeus::vertical::shutdown(); // no-op if EXIT already did it
	amadeus::OutputManager::instance().shutdown();
	amadeus::ConfigManager::instance().save();
	obs_log(LOG_INFO, "plugin unloaded");
}
