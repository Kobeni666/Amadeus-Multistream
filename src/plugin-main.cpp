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

#include <QMainWindow>
#include <QString>
#include <Qt>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <plugin-support.h>
#include <util/bmem.h>

#include "config/config-manager.hpp"
#include "multistream/output-manager.hpp"
#include "ui/multistream-dock.hpp"
#include "ui/chat-dock.hpp"
#include "ui/dock-manager.hpp"
#include "ui/main-canvas-dock.hpp"
#include "ui/main-transitions.hpp"
#include "ui/transitions-dock.hpp"
#include "ui/workspace-bar.hpp"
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

// Dock ids = QDockWidget objectNames = persistence keys. Never rename them.
constexpr const char *kDockId = "amadeus-multistream";
constexpr const char *kCanvasDockId = "amadeus-vertical-canvas";
constexpr const char *kScenesDockId = "amadeus-vertical-scenes";
constexpr const char *kSourcesDockId = "amadeus-vertical-sources";
constexpr const char *kTransitionsDockId = "amadeus-transitions";
constexpr const char *kMainCanvasDockId = "amadeus-main-canvas";
const char *const kChatSlots[4] = {"slot1", "slot2", "slot3", "slot4"};

// Owned by the OBS main window once registered with obs_frontend_add_dock_by_id.
amadeus::MultistreamDock *g_dock = nullptr;
amadeus::TransitionsDock *g_transitions = nullptr;
amadeus::WorkspaceBar *g_workspaces = nullptr;
amadeus::MainCanvasDock *g_mainCanvas = nullptr;
bool g_docksRegistered = false;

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

std::vector<std::string> allDockIds()
{
	std::vector<std::string> ids = {kDockId, kCanvasDockId, kScenesDockId, kSourcesDockId, kTransitionsDockId, kMainCanvasDockId};
	for (const char *slot : kChatSlots)
		ids.push_back(amadeus::ChatDock::dockId(slot));
	return ids;
}

// OBS ships with "Swap preview and program" ON: after every Studio-Mode transition the preview
// becomes the scene that was live, i.e. the scene "changes by itself". OBS reads this flag from
// user.ini once (after the modules loaded) and rewrites it on exit, so the only way to change the
// default is to set it here, once. The user can switch it back on in the transition button's
// context menu ("Swap scenes") and we never touch it again.
void applySwapDefaultOnce()
{
	if (amadeus::ConfigManager::instance().snapshot().swapDefaultApplied)
		return;
	if (config_t *user = obs_frontend_get_user_config()) {
		config_set_bool(user, "BasicWindow", "SwapScenesMode", false);
		obs_log(LOG_INFO, "studio mode: 'swap preview/program' default switched off (one time)");
	}
	amadeus::ConfigManager::instance().update([](amadeus::Settings &s) { s.swapDefaultApplied = true; });
}

// Registers every dock. MUST run from obs_module_load(): OBS restores the saved window layout
// (restoreState) once, right after all modules are loaded and before FINISHED_LOADING. Docks
// that do not exist yet at that point are never restored and are saved as hidden at the next
// File -> Exit (listed in the Docks menu, unchecked). This is the root cause of that bug.
void registerDocks()
{
	if (g_docksRegistered)
		return;
	g_docksRegistered = true;
	namespace docks = amadeus::docks;

	auto *ms = new amadeus::MultistreamDock();
	if (docks::add(kDockId, obs_module_text("Dock.Title"), ms))
		g_dock = ms;

	// Not wrapped in a scroll area: it hosts a native obs_display child window.
	docks::add(kCanvasDockId, obs_module_text("Canvas.Title"), new amadeus::VerticalCanvasDock(), false);
	docks::add(kScenesDockId, obs_module_text("Scenes.Title"), new amadeus::VerticalScenesDock(), false);
	docks::add(kSourcesDockId, obs_module_text("Sources.Title"), new amadeus::VerticalSourcesDock(), false);

	auto *tr = new amadeus::TransitionsDock();
	if (docks::add(kTransitionsDockId, obs_module_text("Trans.Title"), tr))
		g_transitions = tr;

	auto *mc = new amadeus::MainCanvasDock();
	if (docks::add(kMainCanvasDockId, obs_module_text("MainCanvas.Title"), mc, false)) // native displays inside
		g_mainCanvas = mc;

	int n = 1;
	for (const char *slot : kChatSlots) {
		const QString title = QString::fromUtf8(obs_module_text("Chat.Title")) + QStringLiteral(" ") + QString::number(n++);
		docks::add(amadeus::ChatDock::dockId(slot), title, new amadeus::ChatDock(slot), false); // CEF fills the dock
	}

	// Workspace bar: a toolbar owned by the main window (restored by OBS' restoreState by objectName).
	if (auto *mw = static_cast<QMainWindow *>(obs_frontend_get_main_window())) {
		auto *bar = new amadeus::WorkspaceBar(mw);
		mw->addToolBar(Qt::TopToolBarArea, bar);
		g_workspaces = bar;
	}

	docks::logState("after-registration", allDockIds());
}

// Defaults for a brand-new install only (per dock id, once). Never overrides state OBS restored.
void seedDocks()
{
	namespace docks = amadeus::docks;
	docks::seedFirstRun({
		{kDockId, true, Qt::BottomDockWidgetArea},
		{kCanvasDockId, true, Qt::RightDockWidgetArea},
		{kScenesDockId, true, Qt::BottomDockWidgetArea},
		{kSourcesDockId, true, Qt::BottomDockWidgetArea},
		{kTransitionsDockId, false, 0},
		{kMainCanvasDockId, false, Qt::TopDockWidgetArea},
		{amadeus::ChatDock::dockId("slot1"), false, Qt::LeftDockWidgetArea},  // Twitch
		{amadeus::ChatDock::dockId("slot2"), false, Qt::RightDockWidgetArea}, // Kick
		{amadeus::ChatDock::dockId("slot3"), false, 0},                       // YouTube
		{amadeus::ChatDock::dockId("slot4"), false, 0},                       // TikTok
	});
}

void onFrontendEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		syncProfile();
		seedDocks();
		if (g_workspaces)
			g_workspaces->adoptCurrentIfEmpty();
		amadeus::docks::logState("finished-loading", allDockIds());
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
		// Stop secondary outputs and close the CEF browsers while libobs/CEF are alive.
		// Docks are NOT hidden, removed or touched here: OBS saves their state (File -> Exit)
		// right after this event and deletes them itself.
		amadeus::vertical::shutdown();
		amadeus::ChatDock::closeAllBrowsers();
		if (g_workspaces)
			g_workspaces->saveCurrent();
		amadeus::docks::logState("exit", allDockIds());
		g_dock = nullptr;
		g_transitions = nullptr;
		g_workspaces = nullptr;
		g_mainCanvas = nullptr;
		amadeus::ConfigManager::instance().save();
		break;

	default:
		break;
	}

	if (g_transitions)
		g_transitions->onFrontendEvent(event);
	if (g_mainCanvas)
		g_mainCanvas->onFrontendEvent(event);
	if (g_workspaces)
		g_workspaces->onFrontendEvent(event);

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
	amadeus::ConfigManager::instance().activateProfileForObs(currentObsProfile());
	amadeus::OutputManager::instance().init();
	amadeus::vertical::init();
	applySwapDefaultOnce();
	registerDocks(); // here, not at FINISHED_LOADING: see registerDocks()
	obs_frontend_add_event_callback(onFrontendEvent, nullptr);

	obs_log(LOG_INFO, "plugin loaded successfully (version %s, build %s, file %s)", PLUGIN_VERSION, AMADEUS_BUILD_TAG,
		obs_get_module_binary_path(obs_current_module()) ? obs_get_module_binary_path(obs_current_module()) : "?");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onFrontendEvent, nullptr);

	// Docks are owned (and deleted) by the OBS main window: never remove or hide them here.
	g_dock = nullptr;
	g_transitions = nullptr;
	g_workspaces = nullptr;
	g_mainCanvas = nullptr;
	amadeus::vertical::shutdown(); // no-op if EXIT already did it
	amadeus::OutputManager::instance().shutdown();
	amadeus::ConfigManager::instance().save();
	obs_log(LOG_INFO, "plugin unloaded");
}
