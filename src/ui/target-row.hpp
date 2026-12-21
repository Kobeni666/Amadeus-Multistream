#pragma once

#include <QFrame>
#include <QString>

#include "config/config-types.hpp"
#include "multistream/output-manager.hpp"

class QAction;
class QLabel;
class QPushButton;
class QToolButton;

namespace amadeus {

// One line of the multistream dock: platform icon, name, live status (LED, bitrate, FPS),
// individual start/stop toggle and an options menu.
class TargetRow : public QFrame {
	Q_OBJECT

public:
	explicit TargetRow(const StreamTarget &target, QWidget *parent = nullptr);

	QString targetId() const { return id_; }
	void setStatus(const TargetStatus &status);

signals:
	void toggleRequested(const QString &id, bool start);
	void editRequested(const QString &id);
	void removeRequested(const QString &id);
	void autoStartChanged(const QString &id, bool enabled);

private:
	QString id_;
	QLabel *icon_ = nullptr;
	QLabel *name_ = nullptr;
	QLabel *sub_ = nullptr;
	QLabel *led_ = nullptr;
	QLabel *status_ = nullptr;
	QLabel *stats_ = nullptr;
	QPushButton *toggle_ = nullptr;
	QToolButton *menu_ = nullptr;
};

} // namespace amadeus
