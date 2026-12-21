#pragma once

// Vector icons drawn with QPainter. They do not depend on the font (OBS' UI font lacks most
// symbol glyphs) nor on any image resource, and they are crisp at 16/24/32 px.

#include <QAbstractButton>
#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QSize>
#include <QSizePolicy>
#include <QString>

namespace amadeus::ui {

enum class Icon {
	Gear,
	DockLeft,
	DockRight,
	Float,
	Reload,
	External,
	Plus,
	Minus,
	Filter,
	Lock,
	Transform,
	Arrange,
	Up,
	Down,
	Pencil,
	Link
};

inline void paintIcon(QPainter &p, Icon kind, const QColor &fg)
{
	QPen pen(fg, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	switch (kind) {
	case Icon::Gear:
		p.drawEllipse(QPointF(16, 16), 5, 5);
		for (int i = 0; i < 8; ++i) {
			p.save();
			p.translate(16, 16);
			p.rotate(i * 45.0);
			p.drawLine(QPointF(0, -10), QPointF(0, -14));
			p.restore();
		}
		p.drawEllipse(QPointF(16, 16), 9, 9);
		break;
	case Icon::DockLeft:
		p.drawRoundedRect(QRectF(4, 6, 24, 20), 3, 3);
		p.setBrush(fg);
		p.drawRect(QRectF(4, 6, 8, 20));
		break;
	case Icon::DockRight:
		p.drawRoundedRect(QRectF(4, 6, 24, 20), 3, 3);
		p.setBrush(fg);
		p.drawRect(QRectF(20, 6, 8, 20));
		break;
	case Icon::Float:
		p.drawRoundedRect(QRectF(4, 11, 17, 15), 2, 2);
		p.drawRoundedRect(QRectF(11, 5, 17, 15), 2, 2);
		break;
	case Icon::Reload: {
		p.drawArc(QRectF(6, 6, 20, 20), 40 * 16, 280 * 16);
		p.setBrush(fg);
		QPolygonF head;
		head << QPointF(22, 3) << QPointF(27, 11) << QPointF(18, 11);
		p.drawPolygon(head);
		break;
	}
	case Icon::External:
		p.drawLine(QPointF(14, 18), QPointF(26, 6));
		p.drawLine(QPointF(17, 6), QPointF(26, 6));
		p.drawLine(QPointF(26, 6), QPointF(26, 15));
		p.drawPolyline(QPolygonF({QPointF(22, 20), QPointF(22, 26), QPointF(6, 26), QPointF(6, 10), QPointF(12, 10)}));
		break;
	case Icon::Plus:
		p.drawLine(QPointF(16, 6), QPointF(16, 26));
		p.drawLine(QPointF(6, 16), QPointF(26, 16));
		break;
	case Icon::Minus:
		p.drawLine(QPointF(6, 16), QPointF(26, 16));
		break;
	case Icon::Filter: {
		QPolygonF f;
		f << QPointF(5, 7) << QPointF(27, 7) << QPointF(19, 17) << QPointF(19, 26) << QPointF(13, 23) << QPointF(13, 17);
		p.drawPolygon(f);
		break;
	}
	case Icon::Lock:
		p.drawRoundedRect(QRectF(7, 14, 18, 13), 2, 2);
		p.drawArc(QRectF(10, 4, 12, 16), 0, 180 * 16);
		break;
	case Icon::Transform:
		p.drawRect(QRectF(8, 8, 16, 16));
		p.setBrush(fg);
		for (QPointF c : {QPointF(8, 8), QPointF(24, 8), QPointF(8, 24), QPointF(24, 24)})
			p.drawRect(QRectF(c.x() - 3, c.y() - 3, 6, 6));
		break;
	case Icon::Arrange:
		p.drawLine(QPointF(16, 4), QPointF(16, 28));
		p.drawLine(QPointF(4, 16), QPointF(28, 16));
		p.drawPolyline(QPolygonF({QPointF(12, 8), QPointF(16, 4), QPointF(20, 8)}));
		p.drawPolyline(QPolygonF({QPointF(12, 24), QPointF(16, 28), QPointF(20, 24)}));
		p.drawPolyline(QPolygonF({QPointF(8, 12), QPointF(4, 16), QPointF(8, 20)}));
		p.drawPolyline(QPolygonF({QPointF(24, 12), QPointF(28, 16), QPointF(24, 20)}));
		break;
	case Icon::Up:
		p.drawPolyline(QPolygonF({QPointF(7, 20), QPointF(16, 11), QPointF(25, 20)}));
		break;
	case Icon::Down:
		p.drawPolyline(QPolygonF({QPointF(7, 12), QPointF(16, 21), QPointF(25, 12)}));
		break;
	case Icon::Pencil:
		p.drawLine(QPointF(7, 25), QPointF(9, 18));
		p.drawLine(QPointF(9, 18), QPointF(21, 6));
		p.drawLine(QPointF(21, 6), QPointF(26, 11));
		p.drawLine(QPointF(26, 11), QPointF(14, 23));
		p.drawLine(QPointF(14, 23), QPointF(7, 25));
		break;
	case Icon::Link:
		p.drawRoundedRect(QRectF(3, 11, 15, 10), 5, 5);
		p.drawRoundedRect(QRectF(14, 11, 15, 10), 5, 5);
		break;
	}
}

inline QIcon makeIcon(Icon kind, const QColor &fg = QColor(0xe6, 0xe6, 0xea))
{
	QIcon icon;
	for (int sz : {16, 24, 32}) {
		QPixmap pm(sz, sz);
		pm.fill(Qt::transparent);
		QPainter p(&pm);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.scale(sz / 32.0, sz / 32.0);
		paintIcon(p, kind, fg);
		p.end();
		icon.addPixmap(pm, QIcon::Normal);
		QPixmap dis(sz, sz);
		dis.fill(Qt::transparent);
		QPainter d(&dis);
		d.setRenderHint(QPainter::Antialiasing, true);
		d.scale(sz / 32.0, sz / 32.0);
		paintIcon(d, kind, QColor(0x6f, 0x71, 0x7b));
		d.end();
		icon.addPixmap(dis, QIcon::Disabled);
	}
	return icon;
}

// Small flat icon-only button. The shared dock style gives buttons "padding: 4px 10px", which
// leaves no room for the icon in a 24 px button (it shrinks to a dot), so padding is reset here.
inline void styleIconButton(QAbstractButton *b, Icon kind, const QString &tip, int size = 24)
{
	b->setText(QString());
	b->setIcon(makeIcon(kind));
	b->setIconSize(QSize(16, 16));
	b->setToolTip(tip);
	b->setFixedSize(size, size);
	b->setCursor(Qt::PointingHandCursor);
	b->setFocusPolicy(Qt::NoFocus);
	b->setStyleSheet(QStringLiteral("QPushButton, QToolButton { padding: 0px; border: 1px solid transparent;"
					" background: transparent; border-radius: 4px; }"
					"QPushButton:hover, QToolButton:hover { background: #3a3b44; border-color: #4a4b54; }"
					"QPushButton:pressed, QToolButton:pressed { background: #2b2c33; }"
					"QToolButton::menu-indicator { image: none; width: 0px; }"));
	b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

} // namespace amadeus::ui
