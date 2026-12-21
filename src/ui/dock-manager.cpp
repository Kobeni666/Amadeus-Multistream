#include "dock-manager.hpp"

#include <algorithm>

#include <QAction>
#include <QDockWidget>
#include <QFrame>
#include <QMainWindow>
#include <QMenu>
#include <QTimer>
#include <QScrollArea>

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include "config/config-manager.hpp"
#include "ui/vertical-ui-common.hpp"

namespace amadeus::docks {

namespace {

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

const char *areaName(Qt::DockWidgetArea a)
{
	switch (a) {
	case Qt::LeftDockWidgetArea:
		return "left";
	case Qt::RightDockWidgetArea:
		return "right";
	case Qt::TopDockWidgetArea:
		return "top";
	case Qt::BottomDockWidgetArea:
		return "bottom";
	default:
		return "none";
	}
}

} // namespace

bool isValidId(const std::string &id)
{
	if (id.rfind("amadeus-", 0) != 0)
		return false;
	return std::all_of(id.begin(), id.end(), [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
	});
}

QDockWidget *find(const std::string &id)
{
	QMainWindow *mw = mainWindow();
	return mw ? mw->findChild<QDockWidget *>(QString::fromStdString(id)) : nullptr;
}

void ensureMenuEntry(const std::string &id)
{
	QDockWidget *d = find(id);
	QMainWindow *mw = mainWindow();
	if (!d || !mw)
		return;
	QMenu *menu = mw->findChild<QMenu *>(QStringLiteral("menuDocks"));
	if (!menu || menu->actions().contains(d->toggleViewAction()))
		return;
	menu->addAction(d->toggleViewAction());
	obs_log(LOG_WARNING, "dock '%s': menu entry was missing from Docks menu, restored", id.c_str());
}

bool add(const std::string &id, const QString &title, QWidget *widget, bool wrap)
{
	if (!isValidId(id)) {
		obs_log(LOG_ERROR, "dock id '%s' is not valid (lowercase, 'amadeus-' prefix); not registered", id.c_str());
		delete widget;
		return false;
	}
	ui::makeShrinkable(widget); // every Amadeus dock must be resizable in width
	if (wrap) {
		auto *area = new QScrollArea();
		area->setFrameShape(QFrame::NoFrame);
		area->setWidgetResizable(true);
		area->setMinimumSize(140, 90);
		area->setWidget(widget);
		widget = area;
	}
	if (!obs_frontend_add_dock_by_id(id.c_str(), title.toUtf8().constData(), widget)) {
		obs_log(LOG_WARNING, "dock '%s': OBS refused the registration (id already used?)", id.c_str());
		delete widget;
		return false;
	}
	QDockWidget *dock = find(id);
	if (dock) {
		dock->setAllowedAreas(Qt::AllDockWidgetAreas);
		QMainWindow *mw = mainWindow();
		const QAction *lock = mw ? mw->findChild<QAction *>(QStringLiteral("lockDocks")) : nullptr;
		if (!lock || !lock->isChecked())
			dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable |
					  QDockWidget::DockWidgetFloatable);
	}
	if (dock) {
		// Closing a floating dock must never remove it from Docks menu: if its toggle action ever
		// drops out of the menu, put it back (checked after the event loop settles).
		QObject::connect(dock, &QDockWidget::visibilityChanged, dock, [id](bool visible) {
			obs_log(LOG_INFO, "dock '%s': visibility -> %d", id.c_str(), visible);
			QTimer::singleShot(0, [id] { ensureMenuEntry(id); });
		});
	}
	obs_log(LOG_INFO, "dock registered: id='%s' objectName='%s' title='%s' (OBS creates it hidden+floating; "
			  "the saved layout is applied by OBS after all modules loaded)",
		id.c_str(), dock ? dock->objectName().toUtf8().constData() : "<not found>",
		title.toUtf8().constData());
	return true;
}

void seedFirstRun(const std::vector<Seed> &seeds)
{
	QMainWindow *mw = mainWindow();
	if (!mw) {
		obs_log(LOG_WARNING, "dock seeding skipped: no main window");
		return;
	}

	const Settings settings = ConfigManager::instance().snapshot();
	std::vector<std::string> newlySeeded;

	for (const Seed &seed : seeds) {
		QDockWidget *dock = find(seed.id);
		if (!dock) {
			obs_log(LOG_WARNING, "dock '%s': not found while seeding", seed.id.c_str());
			continue;
		}
		const bool seededBefore = std::find(settings.seededDocks.begin(), settings.seededDocks.end(), seed.id) !=
					  settings.seededDocks.end();
		if (seededBefore) {
			obs_log(LOG_INFO, "dock '%s': layout owned by OBS (visible=%d floating=%d); leaving it untouched",
				seed.id.c_str(), dock->isVisible(), dock->isFloating());
			continue;
		}

		if (dock->isVisible()) {
			// OBS already restored a saved layout that contains this dock: that state wins.
			obs_log(LOG_INFO, "dock '%s': already visible (state restored by OBS); not touching it",
				seed.id.c_str());
			newlySeeded.push_back(seed.id);
			continue;
		}

		obs_log(LOG_INFO, "dock '%s': first run, applying defaults (area=%s show=%d)", seed.id.c_str(),
			areaName(static_cast<Qt::DockWidgetArea>(seed.area)), seed.show);
		if (seed.area != 0) {
			mw->addDockWidget(static_cast<Qt::DockWidgetArea>(seed.area), dock);
			dock->setFloating(false);
		}
		if (seed.area == 0 && seed.show)
			dock->resize(380, 520); // floating default; OBS would otherwise open a tiny window
		if (seed.show)
			dock->setVisible(true);
		newlySeeded.push_back(seed.id);
	}

	if (!newlySeeded.empty())
		ConfigManager::instance().update([&](Settings &s) {
			for (const auto &id : newlySeeded)
				if (std::find(s.seededDocks.begin(), s.seededDocks.end(), id) == s.seededDocks.end())
					s.seededDocks.push_back(id);
		});
}

void logState(const char *when, const std::vector<std::string> &ids)
{
	for (const auto &id : ids) {
		QDockWidget *dock = find(id);
		if (!dock) {
			obs_log(LOG_INFO, "dock state (%s): id='%s' NOT FOUND", when, id.c_str());
			continue;
		}
		QMainWindow *mw = mainWindow();
		obs_log(LOG_INFO, "dock state (%s): id='%s' objectName='%s' visible=%d floating=%d area=%s menu-checked=%d "
			"features=0x%x allowedAreas=0x%x minSize=%dx%d",
			when, id.c_str(), dock->objectName().toUtf8().constData(), dock->isVisible(), dock->isFloating(),
			mw ? areaName(mw->dockWidgetArea(dock)) : "?", dock->toggleViewAction()->isChecked(),
			static_cast<unsigned>(dock->features()), static_cast<unsigned>(dock->allowedAreas()),
			dock->minimumSizeHint().width(), dock->minimumSizeHint().height());
	}
}

} // namespace amadeus::docks
