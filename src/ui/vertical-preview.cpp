#include "vertical-preview.hpp"

#include <algorithm>
#include <cmath>

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QWindow>

#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <plugin-support.h>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <obs-nix-platform.h>
#endif

#include "vertical/vertical-engine.hpp"

namespace amadeus {

namespace {

constexpr float kHandleLogicalPx = 7.0f;
constexpr float kHitLogicalPx = 8.0f;

void fillRect(gs_effect_t *solid, gs_eparam_t *colorParam, float x, float y, float w, float h, float r, float g,
	      float b, float a)
{
	vec4 c;
	vec4_set(&c, r, g, b, a);
	gs_effect_set_vec4(colorParam, &c);
	while (gs_effect_loop(solid, "Solid")) {
		gs_matrix_push();
		gs_matrix_translate3f(x, y, 0.0f);
		gs_matrix_scale3f(w, h, 1.0f);
		gs_draw_sprite(nullptr, 0, 1, 1);
		gs_matrix_pop();
	}
}

Qt::CursorShape cursorFor(geom::Handle h)
{
	using H = geom::Handle;
	switch (h) {
	case H::TopLeft:
	case H::BottomRight:
		return Qt::SizeFDiagCursor;
	case H::TopRight:
	case H::BottomLeft:
		return Qt::SizeBDiagCursor;
	case H::Top:
	case H::Bottom:
		return Qt::SizeVerCursor;
	case H::Left:
	case H::Right:
		return Qt::SizeHorCursor;
	case H::Move:
		return Qt::SizeAllCursor;
	default:
		return Qt::ArrowCursor;
	}
}

geom::ItemGeom toGeom(const ItemInfo &i)
{
	geom::ItemGeom g;
	g.x = i.cfg.x;
	g.y = i.cfg.y;
	g.scaleX = i.cfg.scaleX;
	g.scaleY = i.cfg.scaleY;
	g.cropL = i.cfg.cropLeft;
	g.cropT = i.cfg.cropTop;
	g.cropR = i.cfg.cropRight;
	g.cropB = i.cfg.cropBottom;
	g.srcW = i.srcW;
	g.srcH = i.srcH;
	return g;
}

} // namespace

bool VerticalPreview::supported()
{
#if defined(_WIN32) || defined(__APPLE__)
	return true;
#else
	// X11 (EGL, and GLX on OBS 30) hosts the display in the native window; Wayland needs a
	// subsurface that this widget does not implement.
	return obs_get_nix_platform() != OBS_NIX_PLATFORM_WAYLAND && obs_get_nix_platform() != OBS_NIX_PLATFORM_INVALID;
#endif
}

VerticalPreview::VerticalPreview(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setFocusPolicy(Qt::ClickFocus);
	setMouseTracking(true);
	setMinimumSize(45, 80); // small on purpose: the dock row must stay resizable

	listener_ = VerticalEngine::instance().addListener([this](EngineEvent ev) {
		if (ev == EngineEvent::Items || ev == EngineEvent::Selection || ev == EngineEvent::ActiveScene ||
		    ev == EngineEvent::Running || ev == EngineEvent::Program)
			refreshOverlay();
	});
}

VerticalPreview::~VerticalPreview()
{
	VerticalEngine::instance().removeListener(listener_);
	destroyDisplay();
}

// ---- display ------------------------------------------------------------------------------

void VerticalPreview::createDisplay()
{
	if (display_ || !supported() || !isVisible())
		return;
	QWindow *w = windowHandle();
	if (!w || !w->isExposed())
		return;

	const qreal dpr = devicePixelRatioF();
	dpr_.store(static_cast<float>(dpr));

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

	display_ = obs_display_create(&info, 0xFF14151A);
	if (!display_) {
		obs_log(LOG_WARNING, "could not create the vertical preview display");
		return;
	}
	obs_display_add_draw_callback(display_, &VerticalPreview::drawCallback, this);
	refreshOverlay();
}

void VerticalPreview::destroyDisplay()
{
	if (!display_)
		return;
	obs_display_remove_draw_callback(display_, &VerticalPreview::drawCallback, this);
	obs_display_destroy(display_);
	display_ = nullptr;
}

void VerticalPreview::resizeDisplay()
{
	if (!display_)
		return;
	const qreal dpr = devicePixelRatioF();
	dpr_.store(static_cast<float>(dpr));
	obs_display_resize(display_, static_cast<uint32_t>(std::max(1.0, std::ceil(width() * dpr))),
			   static_cast<uint32_t>(std::max(1.0, std::ceil(height() * dpr))));
}

void VerticalPreview::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	createDisplay();
	if (display_)
		obs_display_set_enabled(display_, true);
}

void VerticalPreview::hideEvent(QHideEvent *e)
{
	QWidget::hideEvent(e);
	if (display_)
		obs_display_set_enabled(display_, false); // no GPU work while the dock is hidden
}

void VerticalPreview::paintEvent(QPaintEvent *)
{
	createDisplay(); // the window may only be exposed now
}

void VerticalPreview::resizeEvent(QResizeEvent *e)
{
	QWidget::resizeEvent(e);
	createDisplay();
	resizeDisplay();
}

// ---- rendering (graphics thread) ---------------------------------------------------------------

void VerticalPreview::drawCallback(void *param, uint32_t cx, uint32_t cy)
{
	static_cast<VerticalPreview *>(param)->draw(cx, cy);
}

void VerticalPreview::draw(uint32_t cx, uint32_t cy)
{
	VerticalEngine &eng = VerticalEngine::instance();
	if (!eng.running())
		return;
	const uint32_t W = eng.width(), H = eng.height();
	if (!W || !H || !cx || !cy)
		return;

	const float scale = std::min(static_cast<float>(cx) / W, static_cast<float>(cy) / H);
	const int vw = static_cast<int>(W * scale), vh = static_cast<int>(H * scale);
	const int vx = (static_cast<int>(cx) - vw) / 2, vy = (static_cast<int>(cy) - vh) / 2;

	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, static_cast<float>(W), 0.0f, static_cast<float>(H), -100.0f, 100.0f);
	gs_set_viewport(vx, vy, vw, vh);

	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *color = solid ? gs_effect_get_param_by_name(solid, "color") : nullptr;
	if (solid && color)
		fillRect(solid, color, 0, 0, static_cast<float>(W), static_cast<float>(H), 0, 0, 0, 1);

	if (previewScene_.load())
		eng.renderPreview();
	else
		eng.render();

	Overlay ov;
	{
		std::lock_guard lock(overlayMutex_);
		ov = overlay_;
	}
	if (ov.valid && solid && color) {
		const float px = 1.0f / scale; // one device pixel in canvas units
		const float t = 2.0f * px;
		const geom::Rect &r = ov.rect;
		const float cr = ov.cropMode ? 0.2f : 1.0f, cg = ov.cropMode ? 0.9f : 0.2f, cb = 0.2f;
		fillRect(solid, color, r.x, r.y, r.w, t, cr, cg, cb, 1);
		fillRect(solid, color, r.x, r.y + r.h - t, r.w, t, cr, cg, cb, 1);
		fillRect(solid, color, r.x, r.y, t, r.h, cr, cg, cb, 1);
		fillRect(solid, color, r.x + r.w - t, r.y, t, r.h, cr, cg, cb, 1);

		const float hs = kHandleLogicalPx * dpr_.load() * px;
		const float xs[3] = {r.x, r.x + r.w / 2, r.x + r.w};
		const float ys[3] = {r.y, r.y + r.h / 2, r.y + r.h};
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				if (i != 1 || j != 1)
					fillRect(solid, color, xs[i] - hs / 2, ys[j] - hs / 2, hs, hs, 1, 1, 1, 1);
	}

	gs_projection_pop();
	gs_viewport_pop();
}

// ---- overlay / geometry helpers (UI thread) ------------------------------------------------------

bool VerticalPreview::currentGeom(geom::ItemGeom &g) const
{
	VerticalEngine &eng = VerticalEngine::instance();
	const int sel = eng.selected();
	if (sel < 0)
		return false;
	const auto info = eng.item(eng.activeSceneId(), static_cast<size_t>(sel));
	if (!info || info->missing || info->srcW <= 0 || info->srcH <= 0)
		return false;
	g = toGeom(*info);
	return true;
}

void VerticalPreview::refreshOverlay()
{
	Overlay ov;
	geom::ItemGeom g;
	if (currentGeom(g)) {
		ov.valid = true;
		ov.rect = geom::itemRect(g);
		ov.cropMode = dragging_ && dragCrop_;
	}
	{
		std::lock_guard lock(overlayMutex_);
		overlay_ = ov;
	}
}

float VerticalPreview::canvasScale() const
{
	VerticalEngine &eng = VerticalEngine::instance();
	const float W = static_cast<float>(eng.width()), H = static_cast<float>(eng.height());
	if (W <= 0 || H <= 0)
		return 1.0f;
	return std::min(width() / W, height() / H);
}

bool VerticalPreview::toCanvas(const QPointF &p, float &cx, float &cy) const
{
	VerticalEngine &eng = VerticalEngine::instance();
	if (!eng.running())
		return false;
	const float s = canvasScale();
	const float offX = (width() - eng.width() * s) / 2, offY = (height() - eng.height() * s) / 2;
	cx = (static_cast<float>(p.x()) - offX) / s;
	cy = (static_cast<float>(p.y()) - offY) / s;
	return true;
}

void VerticalPreview::updateCursor(float cx, float cy, bool alt)
{
	(void)alt;
	geom::ItemGeom g;
	if (currentGeom(g)) {
		const geom::Handle h = geom::hitTest(geom::itemRect(g), cx, cy, kHitLogicalPx / canvasScale());
		if (h != geom::Handle::None) {
			setCursor(cursorFor(h));
			return;
		}
	}
	setCursor(Qt::ArrowCursor);
}

// ---- interaction -----------------------------------------------------------------------------------

void VerticalPreview::mousePressEvent(QMouseEvent *e)
{
	if (!interactive_)
		return;
	setFocus();
	float cx, cy;
	if (e->button() != Qt::LeftButton || !toCanvas(e->position(), cx, cy))
		return;

	VerticalEngine &eng = VerticalEngine::instance();
	const std::string scene = eng.activeSceneId();
	const float tol = kHitLogicalPx / canvasScale();

	// 1) handles / body of the current selection
	geom::ItemGeom g;
	geom::Handle h = geom::Handle::None;
	size_t index = 0;
	if (currentGeom(g)) {
		index = static_cast<size_t>(eng.selected());
		const auto info = eng.item(scene, index);
		if (info && !info->cfg.locked)
			h = geom::hitTest(geom::itemRect(g), cx, cy, tol);
	}

	// 2) otherwise pick the topmost visible, unlocked item under the cursor
	if (h == geom::Handle::None) {
		for (size_t i = eng.itemCount(scene); i-- > 0;) {
			const auto info = eng.item(scene, i);
			if (!info || info->missing || !info->cfg.visible || info->cfg.locked || info->srcW <= 0)
				continue;
			const geom::ItemGeom cand = toGeom(*info);
			if (geom::itemRect(cand).contains(cx, cy)) {
				eng.select(static_cast<int>(i));
				index = i;
				g = cand;
				h = geom::Handle::Move;
				break;
			}
		}
		if (h == geom::Handle::None) {
			eng.select(-1);
			return;
		}
	}

	dragging_ = true;
	dragCrop_ = e->modifiers().testFlag(Qt::AltModifier) && h != geom::Handle::Move;
	handle_ = h;
	startGeom_ = g;
	startX_ = cx;
	startY_ = cy;
	dragScene_ = scene;
	dragIndex_ = index;
	refreshOverlay();
}

void VerticalPreview::mouseMoveEvent(QMouseEvent *e)
{
	if (!interactive_)
		return;
	float cx, cy;
	if (!toCanvas(e->position(), cx, cy))
		return;

	if (!dragging_) {
		updateCursor(cx, cy, e->modifiers().testFlag(Qt::AltModifier));
		return;
	}

	const float dx = cx - startX_, dy = cy - startY_;
	geom::ItemGeom g;
	if (handle_ == geom::Handle::Move)
		g = geom::move(startGeom_, dx, dy);
	else if (dragCrop_)
		g = geom::crop(startGeom_, handle_, dx, dy);
	else
		g = geom::resize(startGeom_, handle_, dx, dy, e->modifiers().testFlag(Qt::ShiftModifier));
	VerticalEngine::instance().setItemGeom(dragScene_, dragIndex_, g); // emits Items -> overlay refresh
}

void VerticalPreview::mouseReleaseEvent(QMouseEvent *e)
{
	if (e->button() != Qt::LeftButton)
		return;
	dragging_ = false;
	dragCrop_ = false;
	handle_ = geom::Handle::None;
	refreshOverlay();
}

void VerticalPreview::keyPressEvent(QKeyEvent *e)
{
	if (!interactive_) {
		QWidget::keyPressEvent(e);
		return;
	}
	VerticalEngine &eng = VerticalEngine::instance();
	const int sel = eng.selected();
	if (sel < 0) {
		QWidget::keyPressEvent(e);
		return;
	}
	const std::string scene = eng.activeSceneId();
	const auto info = eng.item(scene, static_cast<size_t>(sel));
	if (!info || info->cfg.locked) {
		QWidget::keyPressEvent(e);
		return;
	}

	const float step = e->modifiers().testFlag(Qt::ShiftModifier) ? 10.0f : 1.0f;
	float dx = 0, dy = 0;
	switch (e->key()) {
	case Qt::Key_Left:
		dx = -step;
		break;
	case Qt::Key_Right:
		dx = step;
		break;
	case Qt::Key_Up:
		dy = -step;
		break;
	case Qt::Key_Down:
		dy = step;
		break;
	case Qt::Key_Delete:
	case Qt::Key_Backspace:
		eng.removeItem(scene, static_cast<size_t>(sel));
		return;
	default:
		QWidget::keyPressEvent(e);
		return;
	}
	eng.setItemGeom(scene, static_cast<size_t>(sel), geom::move(toGeom(*info), dx, dy));
}

} // namespace amadeus
