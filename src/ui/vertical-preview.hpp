#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include <QWidget>

#include <obs.h>

#include "vertical/transform-math.hpp"

namespace amadeus {

// Hardware accelerated preview of the vertical canvas: an obs_display (Direct3D 11 /
// OpenGL swap chain) bound to a native child window. The Qt thread does no pixel work;
// the graphics thread renders the vertical view straight into the swap chain.
// Also edits the selected item: move, resize (corners keep aspect, Shift = free),
// Alt+drag on an edge/corner = crop, arrows nudge (Shift = 10 px), Delete removes.
class VerticalPreview : public QWidget {
	Q_OBJECT

public:
	explicit VerticalPreview(QWidget *parent = nullptr);
	~VerticalPreview() override;

	QPaintEngine *paintEngine() const override { return nullptr; }
	QSize sizeHint() const override { return {270, 480}; }

	// False when the platform cannot host an obs_display (Wayland).
	static bool supported();

	// Studio mode: one preview shows the scene being edited, the other the live program.
	// A non-interactive preview ignores mouse/keyboard (program side).
	void setRenderPreviewScene(bool on) { previewScene_.store(on); }
	void setInteractive(bool on) { interactive_ = on; }

public slots:
	void refreshOverlay(); // selection / geometry changed

protected:
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;

private:
	struct Overlay {
		bool valid = false;
		geom::Rect rect;
		bool cropMode = false;
	};

	void createDisplay();
	void destroyDisplay();
	void resizeDisplay();
	bool toCanvas(const QPointF &p, float &cx, float &cy) const;
	float canvasScale() const; // logical px per canvas px
	bool currentGeom(geom::ItemGeom &g) const;
	void updateCursor(float cx, float cy, bool alt);

	static void drawCallback(void *param, uint32_t cx, uint32_t cy);
	void draw(uint32_t cx, uint32_t cy);

	obs_display_t *display_ = nullptr;
	uint64_t listener_ = 0;
	std::atomic<float> dpr_{1.0f};
	std::atomic<bool> previewScene_{false};
	bool interactive_ = true;

	mutable std::mutex overlayMutex_;
	Overlay overlay_;

	// drag state (UI thread)
	bool dragging_ = false;
	bool dragCrop_ = false;
	geom::Handle handle_ = geom::Handle::None;
	geom::ItemGeom startGeom_;
	float startX_ = 0, startY_ = 0;
	std::string dragScene_;
	size_t dragIndex_ = 0;
};

} // namespace amadeus
