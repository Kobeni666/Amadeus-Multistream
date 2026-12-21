#include "platform-icon.hpp"

#include <map>
#include <string>

#include <QColor>
#include <QPainterPath>
#include <QPixmap>

#include <obs-module.h>
#include <util/bmem.h>
#include <QFont>
#include <QPainter>

#include "multistream/platform-presets.hpp"

namespace amadeus {

namespace {

// Optional real logos: <OBS>/data/obs-plugins/amadeus/icons/<id>.png or <config>/icons/<id>.png
// (supplied by the user; official logos are trademarks and are not bundled with the plugin).
QPixmap loadCustom(const std::string &id, int size, qreal dpr)
{
	QPixmap src;
	for (int pass = 0; pass < 2 && src.isNull(); ++pass) {
		const std::string rel = "icons/" + id + ".png";
		char *path = pass == 0 ? obs_module_config_path(rel.c_str()) : obs_module_file(rel.c_str());
		if (path) {
			src.load(QString::fromUtf8(path));
			bfree(path);
		}
	}
	if (src.isNull())
		return {};
	const QSize px = QSize(size, size) * dpr;
	QPixmap scaled = src.scaled(px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	QPixmap out(px);
	out.setDevicePixelRatio(dpr);
	out.fill(Qt::transparent);
	QPainter p(&out);
	p.setRenderHint(QPainter::Antialiasing);
	QPainterPath clip;
	clip.addRoundedRect(QRectF(0, 0, size, size), size * 0.22, size * 0.22);
	p.setClipPath(clip);
	p.drawPixmap(QRectF(0, 0, size, size), scaled, scaled.rect());
	return out;
}

} // namespace

QPixmap platformIcon(const QString &platformId, int size, qreal dpr)
{
	const PlatformPreset &preset = findPlatformPreset(platformId.toStdString());

	{
		static std::map<std::string, QPixmap> cache; // key: id@size@dpr (UI thread only)
		const std::string key = std::string(preset.id) + "@" + std::to_string(size) + "@" + std::to_string(dpr);
		auto it = cache.find(key);
		if (it == cache.end())
			it = cache.emplace(key, loadCustom(preset.id, size, dpr)).first;
		if (!it->second.isNull())
			return it->second;
	}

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
