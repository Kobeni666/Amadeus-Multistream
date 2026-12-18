#pragma once

// Pure geometry used by the vertical preview and the Transform dialog.
// No libobs / Qt dependency so it can be unit tested on its own.
//
// Conventions (same as OBS scene items with top-left alignment):
//  - (x, y) is the top-left corner of the *visible* (cropped) area, in canvas pixels.
//  - crop values are in source pixels and are removed from the source before scaling.
//  - visible size = (srcW - cropL - cropR) * scaleX  x  (srcH - cropT - cropB) * scaleY.

namespace amadeus::geom {

struct Rect {
	float x = 0, y = 0, w = 0, h = 0;
	bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

struct ItemGeom {
	float x = 0, y = 0;
	float scaleX = 1, scaleY = 1;
	int cropL = 0, cropT = 0, cropR = 0, cropB = 0;
	int srcW = 0, srcH = 0; // uncropped source size
};

enum class Handle { None, Move, TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left };

constexpr float kMinItemPx = 8.0f; // smallest visible size while resizing
constexpr int kMinCroppedSrcPx = 1;

int croppedW(const ItemGeom &g);
int croppedH(const ItemGeom &g);
Rect itemRect(const ItemGeom &g);

// Which handle (8 around the rect, within `tol` canvas px) or the body is under the point.
// Returns None when outside. Handles win over the body.
Handle hitTest(const Rect &r, float px, float py, float tol);

// Drag a handle by (dx, dy) canvas pixels from the geometry at the start of the drag.
// Corners keep the aspect ratio unless `free` is set; the opposite edge/corner stays fixed.
ItemGeom resize(const ItemGeom &start, Handle h, float dx, float dy, bool free);

// Same drag as a crop (Alt+drag): the visible content stays in place, only the edge moves.
ItemGeom crop(const ItemGeom &start, Handle h, float dx, float dy);

ItemGeom move(const ItemGeom &start, float dx, float dy);

// Scale to fit inside / cover the canvas, centered. Crop is kept.
ItemGeom fit(const ItemGeom &g, float canvasW, float canvasH);
ItemGeom fill(const ItemGeom &g, float canvasW, float canvasH);
ItemGeom center(const ItemGeom &g, float canvasW, float canvasH);
ItemGeom stretch(const ItemGeom &g, float canvasW, float canvasH);

} // namespace amadeus::geom
