#pragma once

#include <vector>

#include <QWidget>

#include "config/config-types.hpp"

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace amadeus {

class TargetRow;

// Dark OBS/Aitum style dock listing every stream target of the active profile.
class MultistreamDock : public QWidget {
	Q_OBJECT

public:
	explicit MultistreamDock(QWidget *parent = nullptr);
	~MultistreamDock() override;

	// Re-reads the active profile, pushes the targets to the OutputManager and rebuilds the rows.
	void reload();

public slots:
	// Cheap: updates LEDs, bitrate/FPS and the summary from OutputManager.
	void refreshStatus();

private slots:
	void onAddClicked();
	void onToggleAll();
	void onRowToggle(const QString &id, bool start);
	void onRowEdit(const QString &id);
	void onRowRemove(const QString &id);
	void onRowAutoStart(const QString &id, bool enabled);

private:
	void rebuildRows();
	const StreamTarget *findTarget(const QString &id) const;

	std::vector<StreamTarget> targets_;
	std::vector<TargetRow *> rows_;

	QLabel *summary_ = nullptr;
	QLabel *empty_ = nullptr;
	QPushButton *toggleAll_ = nullptr;
	QPushButton *add_ = nullptr;
	QVBoxLayout *rowsLayout_ = nullptr;
};

} // namespace amadeus
