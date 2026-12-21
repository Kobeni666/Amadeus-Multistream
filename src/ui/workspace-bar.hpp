#pragma once

#include <string>

#include <QToolBar>

#include <obs-frontend-api.h>

class QActionGroup;
class QToolButton;

namespace amadeus {

// Top bar with named window layouts ("workspaces": Live, Build, User, Vertical, Main, Overlays,
// Extensions, ...). A workspace is the main window's QMainWindow::saveState() (docks, sizes,
// tabs, floating state), stored in config.json. Switching saves the layout you were in and
// restores the target one. Nothing is applied at startup: OBS restores its own saved layout and
// that stays the source of truth until the user clicks another workspace.
class WorkspaceBar : public QToolBar {
	Q_OBJECT

public:
	explicit WorkspaceBar(QWidget *parent = nullptr);

	// Called at FINISHED_LOADING: remember the layout OBS restored if the active workspace has none.
	void adoptCurrentIfEmpty();
	// Called at EXIT (read-only with respect to the UI): store the current layout in the active workspace.
	void saveCurrent();
	// Keeps the "Studio Mode" button in sync with OBS.
	void onFrontendEvent(enum obs_frontend_event event);

private slots:
	void onAdd();
	void onAddCanvas();

private:
	void rebuild();
	void activate(const std::string &name);
	// Visibility preset for a never-visited workspace ("Build", "Vertical", ...). false: no preset.
	bool applyPreset(const std::string &name);
	void showMenu(const std::string &name, const QPoint &globalPos);

	QActionGroup *group_ = nullptr;
	QAction *studio_ = nullptr;
};

} // namespace amadeus
