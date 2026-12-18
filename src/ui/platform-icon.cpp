#include "platform-icon.hpp"

#include <QColor>
#include <QFont>
#include <QPainter>

#include "multistream/platform-presets.hpp"

namespace amadeus {

QPixmap platformIcon(const QString &platformId, int size, qreal dpr)
{
	const PlatformPreset &preset = findPlatformPreset(platformId.toStdString());

	QPixmap pm(QSize(size, size) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);

	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);

	const QColor accent(QString::fromLatin1(preset.accent));
	p.setPen(Qt::NoPen);
	p.setBrush(accent);
	p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.22, size * 0.22);

	const QString glyph = QString::fromLatin1(preset.glyph);
	const qreal scale = glyph.size() <= 1 ? 0.52 : (glyph.size() == 2 ? 0.40 : 0.27);
	QFont font = p.font();
	font.setBold(true);
	font.setPixelSize(qMax(8, static_cast<int>(size * scale)));
	p.setFont(font);
	p.setPen(accent.lightness() > 150 ? QColor(QStringLiteral("#0d0f10")) : QColor(Qt::white));
	p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, glyph);
	return pm;
}

} // namespace amadeus
