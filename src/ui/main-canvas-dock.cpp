#include "main-canvas-dock.hpp"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QDockWidget>
#include <QMainWindow>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QScrollArea>
#include <QLabel>
#include <QPushButton>
#include <QHideEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWindow>

#include <graphics/graphics.h>
#include <plugin-support.h>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <obs-nix-platform.h>
#endif

#include "config/config-manager.hpp"
#include "ui/dock-manager.hpp"
#include "ui/main-transitions.hpp"
#include "ui/vertical-ui-common.hpp"

namespace amadeus {

using ui::tx;

// ---- MainCanvasView ---------------------------------------------------------------------------

MainCanvasView::MainCanvasView(Mode mode, QWidget *parent) : QWidget(parent), mode_(mode)
{
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setMinimumSize(80, 45);
}

MainCanvasView::~MainCanvasView()
{
	destroyDisplay();
	std::lock_guard lock(weakMutex_);
	obs_weak_source_release(weak_);
	weak_ = nullptr;
}

void MainCanvasView::setScene(obs_source_t *scene)
{
	obs_weak_source_t *next = scene ? obs_source_get_weak_source(scene) : nullptr;
	std::lock_guard lock(weakMutex_);
	obs_weak_source_release(weak_);
	weak_ = next;
}

void MainCanvasView::createDisplay()
{
	if (display_ || !isVisible())
		return;
#if !defined(_WIN32) && !defined(__APPLE__)
	if (obs_get_nix_platform() == OBS_NIX_PLATFORM_WAYLAND || obs_get_nix_platform() == OBS_NIX_PLATFORM_INVALID)
		return;
#endif
	QWindow *w = windowHandle();
	if (!w || !w->isExposed())
		return;

	const qreal dpr = devicePixelRatioF();
	gs_init_data info = {};
	info.cx = static_cast<uint32_t>(std::max(1.0, std::ceil(width() * dpr)));
	info.cy = static_cast<uint32_t>(std::max(1.0, std::ceil(height() * dpr)));
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
#if defined(_WIN32)
	info.window.hwnd = reinterpret_cast<void *>(winId());
#elif defined(__APPLE__)
	info.window.view = reinterpret_cast<id>(winId());
#else
	info.window.id = static_cast<uint32_t>(winId());
	info.window.display = obs_get_nix_platform_display();
#endif
	display_ = obs_display_create(&info, 0xFF000000);
	if (!display_) {
		obs_log(LOG_WARNING, "could not create the main canvas view");
		return;
	}
	obs_display_add_draw_callback(display_, &MainCanvasView::drawCallback, this);
}

void MainCanvasView::destroyDisplay()
{
	if (!display_)
		return;
	obs_display_remove_draw_callback(display_, &MainCanvasView::drawCallback, this);
	obs_display_destroy(display_);
	display_ = nullptr;
}

void MainCanvasView::resizeDisplay()
{
	if (!display_)
		return;
	const qreal dpr = devicePixelRatioF();
	obs_display_resize(display_, static_cast<uint32_t>(std::max(1.0, std::ceil(width() * dpr))),
			   static_cast<uint32_t>(std::max(1.0, std::ceil(height() * dpr))));
}

void MainCanvasView::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	createDisplay();
	if (display_)
		obs_display_set_enabled(display_, true);
}

void MainCanvasView::hideEvent(QHideEvent *e)
{
	QWidget::hideEvent(e);
	if (display_)
		obs_display_set_enabled(display_, false); // no GPU work while the dock is hidden
}

void MainCanvasView::paintEvent(QPaintEvent *)
{
	createDisplay();
}

void MainCanvasView::resizeEvent(QResizeEvent *e)
{
	QWidget::resizeEvent(e);
	createDisplay();
	resizeDisplay();
}

void MainCanvasView::drawCallback(void *param, uint32_t cx, uint32_t cy)
{
	static_cast<MainCanvasView *>(param)->draw(cx, cy);
}

// Graphics thread.
void MainCanvasView::draw(uint32_t cx, uint32_t cy)
{
	obs_video_info ovi = {};
	if (!obs_get_video_info(&ovi) || !ovi.base_width || !ovi.base_height || !cx || !cy)
		return;
	const float W = static_cast<float>(ovi.base_width), H = static_cast<float>(ovi.base_height);
	const float scale = std::min(static_cast<float>(cx) / W, static_cast<float>(cy) / H);
	const int vw = static_cast<int>(W * scale), vh = static_cast<int>(H * scale);
	const int vx = (static_cast<int>(cx) - vw) / 2, vy = (static_cast<int>(cy) - vh) / 2;

	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, W, 0.0f, H, -100.0f, 100.0f);
	gs_set_viewport(vx, vy, vw, vh);

	if (mode_ == Mode::Program) {
		obs_render_main_texture();
	} else {
		obs_source_t *src = nullptr;
		{
			std::lock_guard lock(weakMutex_);
			if (weak_)
				src = obs_weak_source_get_source(weak_); // null if the scene is gone
		}
		if (src) {
			obs_source_video_render(src);
			obs_source_release(src);
		}
	}

	gs_projection_pop();
	gs_viewport_pop();
}

// ---- MainCanvasDock ---------------------------------------------------------------------------

MainCanvasDock::MainCanvasDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));

	auto *grid = new QGridLayout(this);
	grid->setContentsMargins(6, 6, 6, 6);
	grid->setHorizontalSpacing(8);

	previewLabel_ = new QLabel(this);
	programLabel_ = new QLabel(this);
	previewLabel_->setStyleSheet(QStringLiteral("background:#1c6b34;color:#fff;padding:2px 6px;font-weight:600;"));
	programLabel_->setStyleSheet(QStringLiteral("background:#8a1c22;color:#fff;padding:2px 6px;font-weight:600;"));
	preview_ = new MainCanvasView(MainCanvasView::Mode::Scene, this);
	program_ = new MainCanvasView(MainCanvasView::Mode::Program, this);

	// center column
	auto *mid = new QWidget(this);
	auto *ml = new QVBoxLayout(mid);
	ml->setContentsMargins(0, 0, 0, 0);
	studio_ = new QCheckBox(tx("Trans.StudioMode"), mid);
	go_ = new QPushButton(tx("Trans.ToProgram"), mid);
	go_->setObjectName(QStringLiteral("primaryButton"));
	type_ = new QComboBox(mid);
	type_->addItem(tx("Trans.Cut"));
	type_->addItem(tx("Trans.Fade"));
	type_->addItem(tx("Trans.FadeBlack"));
	duration_ = new QSpinBox(mid);
	duration_->setRange(0, 10000);
	duration_->setSingleStep(50);
	duration_->setSuffix(QStringLiteral(" ms"));
	replace_ = new QCheckBox(tx("MainCanvas.Replace"), mid);
	replace_->setToolTip(tx("MainCanvas.ReplaceTip"));
	replace_->setChecked(ConfigManager::instance().snapshot().replaceObsPreview);
	ml->addWidget(replace_);
	ml->addWidget(studio_);
	ml->addWidget(go_);
	ml->addWidget(type_);
	ml->addWidget(duration_);
	const char *const keys[3] = {"Trans.QuickCut", "Trans.QuickFade", "Trans.QuickFadeBlack"};
	for (int i = 0; i < 3; ++i) {
		quick_[i] = new QPushButton(tx(keys[i]), mid);
		ml->addWidget(quick_[i]);
		connect(quick_[i], &QPushButton::clicked, this, [this, i] {
			maintrans::quick(i, duration_->value());
			refresh();
		});
	}
	ml->addStretch(1);

	grid->addWidget(previewLabel_, 0, 0);
	grid->addWidget(programLabel_, 0, 2);
	grid->addWidget(preview_, 1, 0);
	// The center column holds ~9 controls: inside a scroll area its height no longer forces the
	// whole dock (and therefore its dock row) to stay tall, so the row can be resized vertically.
	auto *midScroll = new QScrollArea(this);
	midScroll->setWidgetResizable(true);
	midScroll->setFrameShape(QFrame::NoFrame);
	midScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	midScroll->setMinimumSize(110, 40);
	midScroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent;border:none;}"
						"QScrollArea>QWidget>QWidget{background:transparent;}"));
	midScroll->setWidget(mid);
	grid->addWidget(midScroll, 1, 1);
	grid->addWidget(program_, 1, 2);
	grid->setColumnStretch(0, 1);
	grid->setColumnStretch(2, 1);
	grid->setRowStretch(1, 1);

	connect(studio_, &QCheckBox::toggled, this, [this](bool on) {
		if (!updating_) {
			maintrans::setStudio(on);
			refresh();
		}
	});
	auto apply = [this] {
		if (!updating_)
			maintrans::setTypeAndDuration(type_->currentIndex(), duration_->value());
	};
	connect(type_, &QComboBox::currentIndexChanged, this, apply);
	connect(duration_, &QSpinBox::valueChanged, this, apply);
	connect(go_, &QPushButton::clicked, this, [] { maintrans::trigger(); });
	connect(replace_, &QCheckBox::toggled, this, [this](bool on) {
		ConfigManager::instance().update([&](Settings &s) { s.replaceObsPreview = on; });
		if (on) {
			// The dock must sit in the main window to take the preview's place.
			auto *mw = static_cast<QMainWindow *>(obs_frontend_get_main_window());
			if (QDockWidget *d = docks::find("amadeus-main-canvas"); d && mw && d->isFloating()) {
				mw->addDockWidget(Qt::TopDockWidgetArea, d);
				d->setFloating(false);
			}
		}
		applyReplace();
	});

	refresh();
}

void MainCanvasDock::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	applyReplace();
}

void MainCanvasDock::hideEvent(QHideEvent *e)
{
	QWidget::hideEvent(e);
	restoreObsPreview(); // closing the dock always gives OBS its preview back
}

void MainCanvasDock::applyReplace()
{
	auto *mw = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!mw || !mw->centralWidget())
		return;
	if (!(replace_->isChecked() && isVisible())) {
		restoreObsPreview();
		return;
	}
	if (replaced_)
		return;
	prevPreviewEnabled_ = obs_frontend_preview_enabled();
	obs_frontend_set_preview_enabled(false); // stops OBS' preview display (no double rendering)
	mw->centralWidget()->hide();
	replaced_ = true;
	obs_log(LOG_INFO, "main canvas dock: OBS preview replaced (was enabled=%d)", prevPreviewEnabled_);
}

void MainCanvasDock::restoreObsPreview()
{
	if (!replaced_)
		return;
	replaced_ = false;
	auto *mw = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (mw && mw->centralWidget())
		mw->centralWidget()->show();
	obs_frontend_set_preview_enabled(prevPreviewEnabled_);
	obs_log(LOG_INFO, "main canvas dock: OBS preview restored");
}

void MainCanvasDock::updatePreviewSource()
{
	obs_source_t *s = maintrans::studioActive() ? obs_frontend_get_current_preview_scene()
						     : obs_frontend_get_current_scene();
	preview_->setScene(s);
	obs_source_release(s);
}

void MainCanvasDock::refresh()
{
	updating_ = true;
	const bool studio = maintrans::studioActive();
	studio_->setChecked(studio);
	if (!maintrans::quickPending()) {
		type_->setCurrentIndex(maintrans::currentType());
		duration_->setValue(maintrans::currentDuration());
	}
	go_->setEnabled(studio);
	for (auto *b : quick_)
		b->setEnabled(studio && !maintrans::quickPending());
	previewLabel_->setText(tx("MainCanvas.Preview").arg(QString::fromStdString(maintrans::previewSceneName())));
	programLabel_->setText(tx("MainCanvas.Program").arg(QString::fromStdString(maintrans::programSceneName())));
	updatePreviewSource();
	updating_ = false;
}

void MainCanvasDock::onFrontendEvent(enum obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
	case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		refresh();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		preview_->setScene(nullptr); // drop the scene before OBS destroys the collection
		break;
	default:
		break;
	}
}

} // namespace amadeus
