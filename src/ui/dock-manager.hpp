#pragma once

#include <string>
#include <vector>

#include <QString>
#include <QWidget>

class QDockWidget;

namespace amadeus::docks {

// All amadeus docks go through here so that registration, ids and diagnostics are uniform.
//
// Why docks must be registered from obs_module_load():
//   OBS applies the saved layout (QMainWindow::restoreState, user.ini "DockState") exactly once
//   while starting up, right after the modules are loaded and before
//   OBS_FRONTEND_EVENT_FINISHED_LOADING. obs_frontend_add_dock_by_id() creates every dock hidden
//   and floating. A dock registered after that restore never gets its saved visibility/position
//   applied, and the next File -> Exit saves it as hidden: it stays in the Docks menu, unchecked.

// Dock ids: lowercase [a-z0-9-], prefixed "amadeus-", never renamed (they are the persistence key).
bool isValidId(const std::string &id);

// Registers `widget` as a dock (ownership passes to OBS on success). On failure the widget is
// deleted and false is returned. Logs id, objectName and the result.
//
// Puts the dock's toggle action back into the Docks menu if it went missing.
void ensureMenuEntry(const std::string &id);

// wrap=true puts the widget inside a QScrollArea, so the dock's minimum size collapses to a few
// dozen pixels. Without that, a dock whose contents need 400+ px (rows of buttons, previews)
// cannot be placed in a side/bottom area next to the central preview: Qt keeps it where it fits,
// which in practice is floating or in the right area. Browser docks (wrap=false) must keep their
// compact layouts instead.
// After registration the dock gets Movable|Closable|Floatable and every dock area allowed, unless
// the user has "Lock UI" on (then OBS owns the features and we leave them alone).
bool add(const std::string &id, const QString &title, QWidget *widget, bool wrap = true);

QDockWidget *find(const std::string &id);

// First-run defaults, applied once per dock id (remembered in config.json), at
// FINISHED_LOADING. Docks that were seeded before are never touched: OBS owns their state.
struct Seed {
	std::string id;
	bool show = false;
	// Place the dock in a main-window dock area (Qt::DockWidgetArea) instead of leaving it
	// floating. 0 = leave as OBS created it.
	int area = 0;
};
void seedFirstRun(const std::vector<Seed> &seeds);

// One log line per dock: id, objectName, visible, floating, area, toggle-action checked.
void logState(const char *when, const std::vector<std::string> &ids);

} // namespace amadeus::docks
