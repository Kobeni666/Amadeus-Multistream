#include "target-row.hpp"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSizePolicy>
#include <QStringList>
#include <QToolButton>
#include <QVBoxLayout>

#include <obs-module.h>

#include "ui/platform-icon.hpp"

namespace amadeus {

namespace {

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

const char *ledColor(TargetState s)
{
	switch (s) {
	case TargetState::Live:
		return "#2ecc71";
	case TargetState::Connecting:
		return "#f5a623";
	case TargetState::Reconnecting:
		return "#ff7a3d";
	case TargetState::WaitingMain:
		return "#b08d3a";
	case TargetState::Stopping:
		return "#6f86a8";
	case TargetState::Error:
		return "#e5484d";
	case TargetState::Idle:
	default:
		return "#5b5d66";
	}
}

QString subtitleFor(const StreamTarget &t)
{
	QStringList parts;
	if (t.mode == OutputMode::Custom) {
		parts << T("Row.Mode.Custom");
		parts << (t.canvas == Canvas::Vertical ? T("Row.Canvas.Vertical") : T("Row.Canvas.Horizontal"));
		if (t.width > 0 && t.height > 0)
			parts << QStringLiteral("%1x%2").arg(t.width).arg(t.height);
		parts << QStringLiteral("%1 kbps").arg(t.videoBitrate);
	} else {
		parts << T("Row.Mode.Copy");
	}
	return parts.join(QStringLiteral("  |  "));
}

} // namespace

TargetRow::TargetRow(const StreamTarget &t, QWidget *parent) : QFrame(parent), id_(QString::fromStdString(t.id))
{
	setObjectName(QStringLiteral("targetRow"));
	setAttribute(Qt::WA_StyledBackground, true);

	auto *root = new QHBoxLayout(this);
	root->setContentsMargins(10, 8, 8, 8);
	root->setSpacing(10);

	icon_ = new QLabel(this);
	const qreal dpr = devicePixelRatioF();
	icon_->setPixmap(platformIcon(QString::fromStdString(t.platform), 40, dpr));
	icon_->setFixedSize(40, 40);
	root->addWidget(icon_);

	auto *left = new QVBoxLayout();
	left->setSpacing(2);
	name_ = new QLabel(QString::fromStdString(t.name), this);
	name_->setObjectName(QStringLiteral("rowName"));
	sub_ = new QLabel(subtitleFor(t), this);
	sub_->setObjectName(QStringLiteral("rowSub"));
	for (QLabel *l : {name_, sub_})
		l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	left->addWidget(name_);
	left->addWidget(sub_);
	root->addLayout(left, 1);

	auto *right = new QVBoxLayout();
	right->setSpacing(2);
	auto *statusLine = new QHBoxLayout();
	statusLine->setSpacing(6);
	statusLine->addStretch(1);
	led_ = new QLabel(this);
	led_->setFixedSize(10, 10);
	status_ = new QLabel(this);
	status_->setObjectName(QStringLiteral("rowStatus"));
	statusLine->addWidget(led_);
	statusLine->addWidget(status_);
	stats_ = new QLabel(this);
	stats_->setObjectName(QStringLiteral("rowStats"));
	stats_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	stats_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	right->addLayout(statusLine);
	right->addWidget(stats_);
	root->addLayout(right, 1);

	toggle_ = new QPushButton(T("Row.Start"), this);
	toggle_->setObjectName(QStringLiteral("toggleButton"));
	toggle_->setCheckable(true);
	toggle_->setFixedWidth(76);
	root->addWidget(toggle_);

	menu_ = new QToolButton(this);
	menu_->setObjectName(QStringLiteral("menuButton"));
	menu_->setText(QString(QChar(0x22EE)));
	menu_->setPopupMode(QToolButton::InstantPopup);
	auto *menu = new QMenu(menu_);
	QAction *edit = menu->addAction(T("Row.Menu.Edit"));
	QAction *autoStart = menu->addAction(T("Row.Menu.AutoStart"));
	autoStart->setCheckable(true);
	autoStart->setChecked(t.enabled);
	menu->addSeparator();
	QAction *remove = menu->addAction(T("Row.Menu.Remove"));
	menu_->setMenu(menu);
	root->addWidget(menu_);

	connect(toggle_, &QPushButton::clicked, this, [this](bool checked) { emit toggleRequested(id_, checked); });
	connect(edit, &QAction::triggered, this, [this]() { emit editRequested(id_); });
	connect(remove, &QAction::triggered, this, [this]() { emit removeRequested(id_); });
	connect(autoStart, &QAction::toggled, this, [this](bool on) { emit autoStartChanged(id_, on); });

	setStatus(TargetStatus{});
}

void TargetRow::setStatus(const TargetStatus &s)
{
	led_->setStyleSheet(
		QStringLiteral("background-color: %1; border-radius: 5px;").arg(QString::fromLatin1(ledColor(s.state))));

	QString text;
	switch (s.state) {
	case TargetState::Idle:
		text = T("Status.Idle");
		break;
	case TargetState::WaitingMain:
		text = T("Status.Waiting");
		break;
	case TargetState::Connecting:
		text = T("Status.Connecting");
		break;
	case TargetState::Live:
		text = T("Status.Live");
		break;
	case TargetState::Reconnecting:
		text = s.attempt > 0 ? T("Status.ReconnectingIn").arg(s.attempt).arg(s.retryInSec)
				     : T("Status.Reconnecting");
		break;
	case TargetState::Stopping:
		text = T("Status.Stopping");
		break;
	case TargetState::Error:
		text = T("Status.Error");
		break;
	}
	status_->setText(text);

	if (s.state == TargetState::Live) {
		stats_->setText(T("Row.Stats")
					.arg(QString::number(s.kbps, 'f', 0))
					.arg(QString::number(s.fps, 'f', 1))
					.arg(s.dropped));
		stats_->setToolTip(QString());
	} else {
		const QString msg = QString::fromStdString(s.message);
		stats_->setText(msg);
		stats_->setToolTip(msg);
	}

	const bool running = s.wanted || s.state == TargetState::Connecting || s.state == TargetState::Live ||
			     s.state == TargetState::Reconnecting || s.state == TargetState::WaitingMain ||
			     s.state == TargetState::Stopping;
	toggle_->setChecked(running);
	toggle_->setText(running ? T("Row.Stop") : T("Row.Start"));
	toggle_->setEnabled(s.state != TargetState::Stopping);
}

} // namespace amadeus
