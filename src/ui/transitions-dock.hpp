#pragma once

#include <cstdint>
#include <string>

#include <QWidget>

#include <obs-frontend-api.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace amadeus {

// Preview -> Program workflow for both canvases.
//   Main canvas: thin wrapper over OBS Studio Mode (same transition machinery as OBS itself).
//   Vertical 9:16: Studio mode of the amadeus engine (edit one scene while another is live).
// Transitions are animated by libobs on the graphics thread; nothing here waits for them.
class TransitionsDock : public QWidget {
	Q_OBJECT

public:
	explicit TransitionsDock(QWidget *parent = nullptr);
	~TransitionsDock() override;

	// Forwarded from the plugin's frontend callback (UI thread).
	void onFrontendEvent(enum obs_frontend_event event);

public slots:
	void refresh();

private slots:
	void onMainStudioToggled(bool on);
	void onMainSettingsChanged();
	void onMainTransition();
	void onMainQuick(int kind);
	void onVStudioToggled(bool on);
	void onVSettingsChanged();
	void onVTransition();
	void onVQuick(int kind);

private:
	void buildMain(QWidget *page);
	void buildVertical(QWidget *page);
	void restoreMainTransition();

	// main canvas
	QCheckBox *mStudio_ = nullptr;
	QComboBox *mType_ = nullptr;
	QSpinBox *mDuration_ = nullptr;
	QPushButton *mGo_ = nullptr;
	QPushButton *mQuick_[3] = {nullptr, nullptr, nullptr};
	QLabel *mInfo_ = nullptr;
	// previous main transition, restored after a quick trigger finished
	bool quickPending_ = false;
	std::string prevTransitionName_;
	int prevDuration_ = 300;

	// vertical canvas
	QCheckBox *vStudio_ = nullptr;
	QComboBox *vType_ = nullptr;
	QSpinBox *vDuration_ = nullptr;
	QPushButton *vGo_ = nullptr;
	QPushButton *vQuick_[3] = {nullptr, nullptr, nullptr};
	QLabel *vInfo_ = nullptr;

	uint64_t listener_ = 0;
	bool updating_ = false;
};

} // namespace amadeus
