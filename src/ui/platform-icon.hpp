#pragma once

#include <QPixmap>
#include <QString>

namespace amadeus {

// Draws a rounded brand-colored badge with the platform glyph (no bundled image assets).
QPixmap platformIcon(const QString &platformId, int size, qreal devicePixelRatio = 1.0);

} // namespace amadeus
