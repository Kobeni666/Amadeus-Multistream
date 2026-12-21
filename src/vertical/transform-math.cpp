#include "transform-math.hpp"

#include <algorithm>
#include <cmath>

namespace amadeus::geom {

int croppedW(const ItemGeom &g)
{
	return std::max(g.srcW - g.cropL - g.cropR, 0);
}

int croppedH(const ItemGeom &g)
{
	return std::max(g.srcH - g.cropT - g.cropB, 0);
}

Rect itemRect(const ItemGeom &g)
{
	return {g.x, g.y, static_cast<float>(croppedW(g)) * g.scaleX, static_cast<float>(croppedH(g)) * g.scaleY};
}

Handle hitTest(const Rect &r, float px, float py, float tol)
{
	const float l = r.x, t = r.y, rt = r.x + r.w, b = r.y + r.h;
	const float cx = r.x + r.w / 2, cy = r.y + r.h / 2;

	auto close = [&](float ax, float ay) { return std::fabs(px - ax) <= tol && std::fabs(py - ay) <= tol; };

	if (close(l, t))
		return Handle::TopLeft;
	if (close(rt, t))
		return Handle::TopRight;
	if (close(rt, b))
		return Handle::BottomRight;
	if (close(l, b))
		return Handle::BottomLeft;
	if (close(cx, t))
		return Handle::Top;
	if (close(rt, cy))
		return Handle::Right;
	if (close(cx, b))
		return Handle::Bottom;
	if (close(l, cy))
		return Handle::Left;
	return r.contains(px, py) ? Handle::Move : Handle::None;
}

namespace {

bool movesLeft(Handle h)
{
	return h == Handle::Left || h == Handle::TopLeft || h == Handle::BottomLeft;
}
bool movesRight(Handle h)
{
	return h == Handle::Right || h == Handle::TopRight || h == Handle::BottomRight;
}
bool movesTop(Handle h)
{
	return h == Handle::Top || h == Handle::TopLeft || h == Handle::TopRight;
}
bool movesBottom(Handle h)
{
	return h == Handle::Bottom || h == Handle::BottomLeft || h == Handle::BottomRight;
}
bool isCorner(Handle h)
{
	return (movesLeft(h) || movesRight(h)) && (movesTop(h) || movesBottom(h));
}

} // namespace

ItemGeom move(const ItemGeom &start, float dx, float dy)
{
	ItemGeom g = start;
	g.x += dx;
	g.y += dy;
	return g;
}

ItemGeom resize(const ItemGeom &start, Handle h, float dx, float dy, bool free)
{
	const int cw = croppedW(start), ch = croppedH(start);
	if (h == Handle::None || h == Handle::Move)
		return move(start, dx, dy);
	if (cw <= 0 || ch <= 0)
		return start;

	const Rect r = itemRect(start);
	float left = r.x, top = r.y, right = r.x + r.w, bottom = r.y + r.h;

	if (movesLeft(h))
		left += dx;
	if (movesRight(h))
		right += dx;
	if (movesTop(h))
		top += dy;
	if (movesBottom(h))
		bottom += dy;

	float w = std::max(right - left, kMinItemPx);
	float hgt = std::max(bottom - top, kMinItemPx);

	if (isCorner(h) && !free) {
		// Uniform: follow the axis that grew the most, relative to the start size.
		const float sx = w / r.w, sy = hgt / r.h;
		const float s = std::max(sx, sy);
		w = r.w * s;
		hgt = r.h * s;
	}

	// Keep the opposite edge anchored.
	const float nx = movesLeft(h) ? r.x + r.w - w : r.x;
	const float ny = movesTop(h) ? r.y + r.h - hgt : r.y;

	ItemGeom g = start;
	g.x = nx;
	g.y = ny;
	// Edge handles only change their own axis.
	if (movesLeft(h) || movesRight(h) || isCorner(h))
		g.scaleX = w / static_cast<float>(cw);
	if (movesTop(h) || movesBottom(h) || isCorner(h))
		g.scaleY = hgt / static_cast<float>(ch);
	return g;
}

ItemGeom crop(const ItemGeom &start, Handle h, float dx, float dy)
{
	if (h == Handle::None || h == Handle::Move || start.scaleX <= 0 || start.scaleY <= 0)
		return start;

	ItemGeom g = start;
	auto toSrcX = [&](float d) { return static_cast<int>(std::lround(d / start.scaleX)); };
	auto toSrcY = [&](float d) { return static_cast<int>(std::lround(d / start.scaleY)); };

	if (movesLeft(h)) {
		const int maxL = start.srcW - start.cropR - kMinCroppedSrcPx;
		g.cropL = std::clamp(start.cropL + toSrcX(dx), 0, std::max(maxL, 0));
		g.x = start.x + static_cast<float>(g.cropL - start.cropL) * start.scaleX;
	}
	if (movesRight(h)) {
		const int maxR = start.srcW - start.cropL - kMinCroppedSrcPx;
		g.cropR = std::clamp(start.cropR - toSrcX(dx), 0, std::max(maxR, 0));
	}
	if (movesTop(h)) {
		const int maxT = start.srcH - start.cropB - kMinCroppedSrcPx;
		g.cropT = std::clamp(start.cropT + toSrcY(dy), 0, std::max(maxT, 0));
		g.y = start.y + static_cast<float>(g.cropT - start.cropT) * start.scaleY;
	}
	if (movesBottom(h)) {
		const int maxB = start.srcH - start.cropT - kMinCroppedSrcPx;
		g.cropB = std::clamp(start.cropB - toSrcY(dy), 0, std::max(maxB, 0));
	}
	return g;
}

ItemGeom center(const ItemGeom &g, float canvasW, float canvasH)
{
	const Rect r = itemRect(g);
	ItemGeom o = g;
	o.x = (canvasW - r.w) / 2;
	o.y = (canvasH - r.h) / 2;
	return o;
}

ItemGeom stretch(const ItemGeom &g, float canvasW, float canvasH)
{
	const int cw = croppedW(g), ch = croppedH(g);
	if (cw <= 0 || ch <= 0)
		return g;
	ItemGeom o = g;
	o.x = 0;
	o.y = 0;
	o.scaleX = canvasW / static_cast<float>(cw);
	o.scaleY = canvasH / static_cast<float>(ch);
	return o;
}

namespace {
ItemGeom uniformTo(const ItemGeom &g, float canvasW, float canvasH, bool cover)
{
	const int cw = croppedW(g), ch = croppedH(g);
	if (cw <= 0 || ch <= 0)
		return g;
	const float sx = canvasW / static_cast<float>(cw);
	const float sy = canvasH / static_cast<float>(ch);
	const float s = cover ? std::max(sx, sy) : std::min(sx, sy);
	ItemGeom o = g;
	o.scaleX = o.scaleY = s;
	return center(o, canvasW, canvasH);
}
} // namespace

ItemGeom fit(const ItemGeom &g, float canvasW, float canvasH)
{
	return uniformTo(g, canvasW, canvasH, false);
}

ItemGeom fill(const ItemGeom &g, float canvasW, float canvasH)
{
	return uniformTo(g, canvasW, canvasH, true);
}

} // namespace amadeus::geom
