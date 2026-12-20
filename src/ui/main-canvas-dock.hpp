#pragma once

#include <atomic>
#include <mutex>

#include <QWidget>

#include <obs.h>
#include <obs-frontend-api.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace amadeus {

// GPU view (obs_display) of the MAIN canvas: either its program output or one scene source
// (the preview / edit scene). Display only: no editing, no CPU pixel work on the Qt thread.
class MainCanvasView : public QWidget {
	Q_OBJECT

public:
	enum class Mode { Program, Scene };
	explicit MainCanvasView(Mode mode, QWidget *parent = nullptr);
	~MainCanvasView() override;

	QPaintEngine *paintEngine() const override { return nullptr; }
	QSize sizeHint() const override { return {320, 180}; }

	// Scene mode: scene to draw (the view keeps only a weak reference). nullptr clears it.
	void setScene(obs_source_t *scene);

protected:
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;

private:
	void createDisplay();
	void destroyDisplay();
	void resizeDisplay();
	static void drawCallback(void *param, uint32_t cx, uint32_t cy);
	void draw(uint32_t cx, uint32_t cy);

	Mode mode_;
	obs_display_t *display_ = nullptr;
	std::mutex weakMutex_;
	obs_weak_source_t *weak_ = nullptr;
};

// "Main Canvas": Preview | transition controls | Program for the OBS main canvas.
// Uses OBS Studio Mode underneath (see main-transitions.hpp), so safe editing before going live
// is OBS' own mechanism.
class MainCanvasDock : public QWidget {
	Q_OBJECT

public:
	explicit MainCanvasDock(QWidget *parent = nullptr);
	void onFrontendEvent(enum obs_frontend_event event);

public slots:
	void refresh();

protected:
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;

private:
	void updatePreviewSource();
	// Hides OBS' own preview (central widget + its GPU display) while this dock is visible and
	// the option is on; restores both when the dock is hidden/closed or the option is turned off.
	void applyReplace();
	void restoreObsPreview();

	MainCanvasView *preview_ = nullptr;
	MainCanvasView *program_ = nullptr;
	QLabel *previewLabel_ = nullptr;
	QLabel *programLabel_ = nullptr;
	QCheckBox *studio_ = nullptr;
	QComboBox *type_ = nullptr;
	QSpinBox *duration_ = nullptr;
	QPushButton *go_ = nullptr;
	QPushButton *quick_[3] = {nullptr, nullptr, nullptr};
	QCheckBox *replace_ = nullptr;
	bool replaced_ = false;
	bool prevPreviewEnabled_ = true;
	bool updating_ = false;
};

} // namespace amadeus
