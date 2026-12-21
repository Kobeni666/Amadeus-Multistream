#include "workspace-bar.hpp"

#include <algorithm>
#include <vector>

#include <QAction>
#include <QActionGroup>
#include <QByteArray>
#include <QDockWidget>
#include <QLineEdit>
#include <QInputDialog>
#include <QMainWindow>
#include <QMenu>
#include <QToolButton>

#include <obs-frontend-api.h>
#include <plugin-support.h>

#include "config/config-manager.hpp"
#include "ui/dock-manager.hpp"
#include "ui/main-transitions.hpp"
#include "ui/vertical-ui-common.hpp"

namespace amadeus {

using ui::tx;

namespace {

struct Preset {
	const char *name;
	std::vector<const char *> show;
};

// Docks a preset manages (shown if listed, hidden otherwise). OBS dock names are looked up by
// objectName and silently skipped if this OBS version names them differently.
const char *const kManaged[] = {"amadeus-multistream", "amadeus-vertical-canvas", "amadeus-vertical-scenes",
				"amadeus-vertical-sources", "amadeus-transitions", "amadeus-main-canvas",
				"amadeus-chat-slot1", "amadeus-chat-slot2", "amadeus-chat-slot3", "amadeus-chat-slot4",
				"scenesDock", "sourcesDock", "mixerDock", "controlsDock"};

// "Live" and "User" have no preset: they keep whatever layout you have.
const std::vector<Preset> &presets()
{
	static const std::vector<Preset> p = {
		{"Build", {"scenesDock", "sourcesDock", "amadeus-vertical-scenes", "amadeus-vertical-sources",
			   "amadeus-vertical-canvas", "amadeus-main-canvas"}},
		{"Vertical", {"amadeus-vertical-canvas", "amadeus-vertical-scenes", "amadeus-vertical-sources",
			      "amadeus-multistream", "amadeus-transitions"}},
		{"Main", {"amadeus-main-canvas", "amadeus-transitions", "scenesDock", "sourcesDock", "mixerDock",
			  "controlsDock"}},
		{"Overlays", {"sourcesDock", "scenesDock", "amadeus-vertical-sources", "amadeus-main-canvas"}},
		{"Extensions", {"amadeus-multistream", "amadeus-chat-slot1", "amadeus-chat-slot2", "amadeus-chat-slot3",
				"amadeus-chat-slot4", "amadeus-transitions"}},
	};
	return p;
}

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

std::string captureLayout()
{
	QMainWindow *mw = mainWindow();
	return mw ? mw->saveState().toBase64().toStdString() : std::string();
}

} // namespace

WorkspaceBar::WorkspaceBar(QWidget *parent) : QToolBar(parent)
{
	setObjectName(QStringLiteral("amadeus-workspace-bar")); // persistence key of the toolbar itself
	setWindowTitle(tx("Workspace.Title"));
	setMovable(false);
	setFloatable(false);
	setToolButtonStyle(Qt::ToolButtonTextOnly);
	setContextMenuPolicy(Qt::PreventContextMenu); // OBS' toolbar menu is not meant for this bar
	group_ = new QActionGroup(this);
	group_->setExclusive(true);
	rebuild();
}

void WorkspaceBar::rebuild()
{
	clear();
	const Settings s = ConfigManager::instance().snapshot();
	for (const Workspace &w : s.workspaces) {
		QAction *a = addAction(QString::fromStdString(w.name));
		a->setCheckable(true);
		a->setChecked(w.name == s.activeWorkspace);
		const QString tip = tx(("Workspace.Tip." + w.name).c_str());
		a->setToolTip(tip.startsWith(QStringLiteral("Workspace.Tip.")) ? tx("Workspace.Tip.Custom") : tip);
		group_->addAction(a);
		const std::string name = w.name;
		connect(a, &QAction::triggered, this, [this, name] { activate(name); });
		if (QWidget *btn = widgetForAction(a)) {
			btn->setContextMenuPolicy(Qt::CustomContextMenu);
			connect(btn, &QWidget::customContextMenuRequested, this,
				[this, name, btn](const QPoint &p) { showMenu(name, btn->mapToGlobal(p)); });
		}
	}
	QAction *add = addAction(QStringLiteral("+"));
	add->setToolTip(tx("Workspace.Add"));
	connect(add, &QAction::triggered, this, &WorkspaceBar::onAdd);
	addSeparator();
	QAction *canvas = addAction(tx("Workspace.AddCanvas"));
	connect(canvas, &QAction::triggered, this, &WorkspaceBar::onAddCanvas);

	// Studio Mode toggle (OBS' Preview/Program mode of the main canvas).
	studio_ = addAction(tx("Workspace.StudioMode"));
	studio_->setCheckable(true);
	studio_->setChecked(maintrans::studioActive());
	connect(studio_, &QAction::triggered, this, [](bool on) { maintrans::setStudio(on); });

	// Mirror of OBS' "Lock UI" (Panels menu). While it is on OBS strips every dock of its
	// close/float/move features: title bars lose their buttons and nothing can be dragged.
	if (QMainWindow *mw = mainWindow())
		if (QAction *lock = mw->findChild<QAction *>(QStringLiteral("lockDocks"))) {
			QAction *mirror = addAction(tx("Workspace.LockPanels"));
			mirror->setCheckable(true);
			mirror->setChecked(lock->isChecked());
			connect(mirror, &QAction::triggered, this, [lock](bool on) { if (lock->isChecked() != on) lock->trigger(); });
			connect(lock, &QAction::toggled, mirror, &QAction::setChecked);
		}
}

void WorkspaceBar::onFrontendEvent(enum obs_frontend_event event)
{
	if (studio_ && (event == OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED || event == OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED ||
			event == OBS_FRONTEND_EVENT_FINISHED_LOADING))
		studio_->setChecked(maintrans::studioActive());
}

void WorkspaceBar::saveCurrent()
{
	const std::string layout = captureLayout();
	if (layout.empty())
		return;
	ConfigManager::instance().update([&](Settings &s) {
		for (auto &w : s.workspaces)
			if (w.name == s.activeWorkspace)
				w.state = layout;
	});
}

void WorkspaceBar::adoptCurrentIfEmpty()
{
	const Settings s = ConfigManager::instance().snapshot();
	for (const auto &w : s.workspaces)
		if (w.name == s.activeWorkspace && w.state.empty()) {
			saveCurrent();
			obs_log(LOG_INFO, "workspace '%s': adopted the layout restored by OBS", w.name.c_str());
		}
}

void WorkspaceBar::activate(const std::string &name)
{
	QMainWindow *mw = mainWindow();
	if (!mw)
		return;
	const Settings before = ConfigManager::instance().snapshot();
	if (name == before.activeWorkspace)
		return;

	saveCurrent(); // keep what the user arranged in the workspace being left
	std::string target;
	for (const auto &w : ConfigManager::instance().snapshot().workspaces)
		if (w.name == name)
			target = w.state;
	ConfigManager::instance().update([&](Settings &s) { s.activeWorkspace = name; });

	if (target.empty()) {
		// Never visited: apply its preset (if it has one), then remember the result as its layout.
		const bool preset = applyPreset(name);
		obs_log(LOG_INFO, "workspace '%s': no saved layout yet, %s", name.c_str(),
			preset ? "preset applied" : "keeping the current layout");
		saveCurrent();
	} else if (mw->restoreState(QByteArray::fromBase64(QByteArray::fromStdString(target)))) {
		obs_log(LOG_INFO, "workspace '%s': layout restored", name.c_str());
	} else {
		obs_log(LOG_WARNING, "workspace '%s': saved layout could not be restored", name.c_str());
	}
}

bool WorkspaceBar::applyPreset(const std::string &name)
{
	QMainWindow *mw = mainWindow();
	if (!mw)
		return false;
	for (const Preset &p : presets()) {
		if (name != p.name)
			continue;
		for (const char *dockName : kManaged) {
			QDockWidget *d = mw->findChild<QDockWidget *>(QString::fromLatin1(dockName));
			if (!d)
				continue;
			const bool show = std::find_if(p.show.begin(), p.show.end(),
						       [&](const char *n) { return std::string(n) == dockName; }) != p.show.end();
			d->setVisible(show);
		}
		return true;
	}
	return false;
}

void WorkspaceBar::onAdd()
{
	bool ok = false;
	const QString name =
		QInputDialog::getText(mainWindow(), tx("Workspace.Add"), tx("Workspace.Name"), QLineEdit::Normal, {}, &ok)
			.trimmed();
	if (!ok || name.isEmpty() || name.size() > 40)
		return;
	const std::string n = name.toStdString();
	saveCurrent();
	ConfigManager::instance().update([&](Settings &s) {
		const bool dup = std::any_of(s.workspaces.begin(), s.workspaces.end(),
					     [&](const Workspace &w) { return w.name == n; });
		if (!dup) {
			s.workspaces.push_back({n, captureLayout()});
			s.activeWorkspace = n;
		}
	});
	rebuild();
}

void WorkspaceBar::showMenu(const std::string &name, const QPoint &globalPos)
{
	QMenu menu;
	QAction *update = menu.addAction(tx("Workspace.Update"));
	QAction *reset = menu.addAction(tx("Workspace.ResetPreset"));
	QAction *rename = menu.addAction(tx("Workspace.Rename"));
	QAction *remove = menu.addAction(tx("Workspace.Delete"));
	const Settings s = ConfigManager::instance().snapshot();
	remove->setEnabled(s.workspaces.size() > 1);
	QAction *chosen = menu.exec(globalPos);
	if (!chosen)
		return;
	if (chosen == reset) {
		if (name == s.activeWorkspace && applyPreset(name))
			saveCurrent();
	} else if (chosen == update) {
		if (name == s.activeWorkspace)
			saveCurrent();
	} else if (chosen == rename) {
		bool ok = false;
		const QString nn = QInputDialog::getText(mainWindow(), tx("Workspace.Rename"), tx("Workspace.Name"),
							 QLineEdit::Normal, QString::fromStdString(name), &ok)
					   .trimmed();
		if (!ok || nn.isEmpty() || nn.size() > 40)
			return;
		const std::string n2 = nn.toStdString();
		ConfigManager::instance().update([&](Settings &st) {
			const bool dup = std::any_of(st.workspaces.begin(), st.workspaces.end(),
						     [&](const Workspace &w) { return w.name == n2; });
			if (dup)
				return;
			for (auto &w : st.workspaces)
				if (w.name == name)
					w.name = n2;
			if (st.activeWorkspace == name)
				st.activeWorkspace = n2;
		});
	} else if (chosen == remove) {
		ConfigManager::instance().update([&](Settings &st) {
			if (st.workspaces.size() <= 1)
				return;
			st.workspaces.erase(std::remove_if(st.workspaces.begin(), st.workspaces.end(),
							   [&](const Workspace &w) { return w.name == name; }),
					    st.workspaces.end());
			// normalize() picks a valid active workspace on the next load; do it now as well
			if (st.activeWorkspace == name)
				st.activeWorkspace = st.workspaces.front().name;
		});
	}
	rebuild();
}

// Only the vertical canvas exists besides the main one: bring its dock (and the Transitions dock)
// on screen.
void WorkspaceBar::onAddCanvas()
{
	for (const char *id : {"amadeus-vertical-canvas", "amadeus-transitions"})
		if (QDockWidget *d = docks::find(id)) {
			d->show();
			d->raise();
		}
}

} // namespace amadeus
