#include "chat-dock.hpp"

#include <algorithm>
#include <vector>

#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDesktopServices>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPolygonF>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <plugin-support.h>

#include "config/config-manager.hpp"
#include "third_party/obs-browser/browser-panel.hpp"
#include "ui/chat-url.hpp"
#include "ui/dock-manager.hpp"
#include "ui/vertical-ui-common.hpp"

namespace amadeus {

using ui::tx;

namespace {

std::vector<ChatDock *> &instances()
{
	static std::vector<ChatDock *> v;
	return v;
}

ChatSlot slotConfig(const std::string &id)
{
	const Settings s = ConfigManager::instance().snapshot();
	for (const auto &c : s.chats)
		if (c.id == id)
			return c;
	ChatSlot c;
	c.id = id;
	c.platform = "custom";
	return c;
}

const char *const kPlatforms[5] = {"twitch", "kick", "youtube", "tiktok", "custom"};

} // namespace


namespace {
// Vector icons drawn with QPainter: no dependency on the font having the glyphs.
QIcon makeIcon(int kind)
{
	const int N = 32;
	QPixmap pm(N, N);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing, true);
	const QColor fg(0xe6, 0xe6, 0xea);
	QPen pen(fg, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	switch (kind) {
	case 0: { // gear
		p.drawEllipse(QPointF(16, 16), 5, 5);
		for (int i = 0; i < 8; ++i) {
			p.save();
			p.translate(16, 16);
			p.rotate(i * 45.0);
			p.drawLine(QPointF(0, -9), QPointF(0, -13));
			p.restore();
		}
		p.drawEllipse(QPointF(16, 16), 9, 9);
		break;
	}
	case 1: { // dock left: panel with filled left strip
		p.drawRoundedRect(QRectF(4, 6, 24, 20), 3, 3);
		p.setBrush(fg);
		p.drawRect(QRectF(4, 6, 8, 20));
		break;
	}
	case 2: { // dock right
		p.drawRoundedRect(QRectF(4, 6, 24, 20), 3, 3);
		p.setBrush(fg);
		p.drawRect(QRectF(20, 6, 8, 20));
		break;
	}
	case 3: { // float: two overlapping windows
		p.drawRoundedRect(QRectF(4, 11, 17, 15), 2, 2);
		p.drawRoundedRect(QRectF(11, 5, 17, 15), 2, 2);
		break;
	}
	case 4: { // reload: circular arrow
		p.drawArc(QRectF(6, 6, 20, 20), 40 * 16, 280 * 16);
		p.setBrush(fg);
		QPolygonF head;
		head << QPointF(22, 3) << QPointF(27, 11) << QPointF(18, 11);
		p.drawPolygon(head);
		break;
	}
	default: { // open externally: arrow out of a box
		p.drawLine(QPointF(14, 18), QPointF(26, 6));
		p.drawLine(QPointF(17, 6), QPointF(26, 6));
		p.drawLine(QPointF(26, 6), QPointF(26, 15));
		p.drawPolyline(QPolygonF({QPointF(22, 20), QPointF(22, 26), QPointF(6, 26), QPointF(6, 10), QPointF(12, 10)}));
		break;
	}
	}
	p.end();
	return QIcon(pm);
}
} // namespace

ChatDock::ChatDock(const std::string &slotId, QWidget *parent) : QWidget(parent), slot_(slotId)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));
	instances().push_back(this);

	// Layout: a slim vertical strip of icon buttons on the left + the chat filling the rest.
	// (No header rows: every pixel goes to the chat, and the dock's minimum width stays tiny.)
	auto *root = new QHBoxLayout(this);
	root->setContentsMargins(2, 2, 2, 2);
	root->setSpacing(2);

	auto *strip = new QVBoxLayout();
	strip->setSpacing(2);
	auto makeBtn = [this, strip](int kind, const QString &tip) {
		auto *b = new QToolButton(this);
		b->setIcon(makeIcon(kind));
		b->setIconSize(QSize(16, 16));
		b->setToolTip(tip);
		b->setAutoRaise(true);
		b->setFixedSize(24, 24);
		b->setCursor(Qt::PointingHandCursor);
		strip->addWidget(b);
		return b;
	};
	QToolButton *cfgBtn = makeBtn(0, tx("Chat.Configure"));
	QToolButton *left = makeBtn(1, tx("Chat.DockLeft"));
	QToolButton *right = makeBtn(2, tx("Chat.DockRight"));
	QToolButton *floating = makeBtn(3, tx("Chat.Float"));
	QToolButton *reload = makeBtn(4, tx("Chat.Reload"));
	QToolButton *external = makeBtn(5, tx("Chat.External"));
	strip->addStretch(1);
	root->addLayout(strip);

	host_ = new QWidget(this);
	body_ = new QVBoxLayout(host_);
	body_->setContentsMargins(0, 0, 0, 0);
	message_ = new QLabel(host_);
	message_->setObjectName(QStringLiteral("offLabel"));
	message_->setAlignment(Qt::AlignCenter);
	message_->setWordWrap(true);
	body_->addWidget(message_);
	root->addWidget(host_, 1);
	host_->setMinimumSize(0, 0);

	retry_ = new QTimer(this);
	retry_->setInterval(500);
	connect(retry_, &QTimer::timeout, this, &ChatDock::tryCreateBrowser);

	connect(cfgBtn, &QToolButton::clicked, this, &ChatDock::onConfigure);
	connect(reload, &QToolButton::clicked, this, &ChatDock::onReload);
	connect(external, &QToolButton::clicked, this, &ChatDock::onExternal);
	connect(left, &QToolButton::clicked, this, [this] { onDock(Qt::LeftDockWidgetArea); });
	connect(right, &QToolButton::clicked, this, [this] { onDock(Qt::RightDockWidgetArea); });
	connect(floating, &QToolButton::clicked, this, [this] { onDock(0); });

	showMessage(tx("Chat.Empty"));
}

ChatDock::~ChatDock()
{
	closeBrowser();
	auto &v = instances();
	v.erase(std::remove(v.begin(), v.end(), this), v.end());
}

void ChatDock::closeAllBrowsers()
{
	for (ChatDock *d : instances())
		d->closeBrowser();
}

void ChatDock::closeBrowser()
{
	closed_ = true;
	if (retry_)
		retry_->stop();
	if (browser_) {
		browser_->closeBrowser();
		browser_ = nullptr; // Qt deletes the widget with its parent
	}
}

void ChatDock::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	updateTitle();
	if (!browser_ && !closed_ && !chat::buildUrl(slotConfig(slot_)).empty() && !retry_->isActive()) {
		tries_ = 0;
		retry_->start();
	}
}

void ChatDock::showMessage(const QString &text)
{
	message_->setText(text);
	message_->setVisible(true);
}

void ChatDock::updateTitle()
{
	const ChatSlot c = slotConfig(slot_);
	QString title = tx(chat::platformTitleKey(c.platform));
	if (chat::safeToken(c.channel) && c.platform != "tiktok")
		title += QStringLiteral(" - ") + QString::fromStdString(c.channel);
	if (QDockWidget *d = docks::find(dockId(slot_))) {
		d->setWindowTitle(title); // objectName (the persistence key) is untouched
		// Qt mirrors the window title into the Docks-menu entry; keep that entry's name stable so
		// the dock never seems to "vanish" from the menu when its title changes.
		d->toggleViewAction()->setText(tx("Chat.Title") + QStringLiteral(" ") + QString::fromStdString(slot_.substr(slot_.size() - 1)));
	}
}

void ChatDock::tryCreateBrowser()
{
	if (closed_ || browser_) {
		retry_->stop();
		return;
	}
	const std::string url = chat::buildUrl(slotConfig(slot_));
	if (url.empty()) {
		retry_->stop();
		showMessage(tx("Chat.Empty"));
		return;
	}

	// One QCef per process (obs_browser_init_panel allocates a new wrapper on every call).
	static QCef *cef = nullptr;
	if (!cef)
		cef = obs_browser_init_panel(); // null: obs-browser missing, or Wayland
	if (!cef) {
		retry_->stop();
		showMessage(tx("Chat.NoBrowser"));
		return;
	}
	if (!cef->initialized()) {
		cef->init_browser(); // starts CEF if no other browser dock did yet (idempotent, non-blocking)
	}
	if (!cef->initialized()) {
		if (++tries_ > 40) { // ~20 s
			retry_->stop();
			showMessage(tx("Chat.NoBrowser"));
		} else {
			showMessage(tx("Chat.Loading"));
		}
		return; // keep polling: the CEF init finishes on its own, we never block on it
	}

	retry_->stop();
	QCefWidget *w = cef->create_widget(host_, url, nullptr);
	if (!w) {
		showMessage(tx("Chat.NoBrowser"));
		return;
	}
	if (obs_browser_qcef_version() >= 1)
		w->allowAllPopups(true); // platform logins open pop-ups
	browser_ = w;
	message_->setVisible(false);
	body_->addWidget(w);
	obs_log(LOG_INFO, "chat dock '%s': browser created (%s)", slot_.c_str(), url.c_str());
}

void ChatDock::onConfigure()
{
	const ChatSlot cfg = slotConfig(slot_);
	QDialog dlg(this);
	dlg.setWindowTitle(tx("Chat.Configure"));
	auto *form = new QFormLayout(&dlg);
	auto *platform = new QComboBox(&dlg);
	for (const char *p : kPlatforms)
		platform->addItem(tx(chat::platformTitleKey(p)), QString::fromLatin1(p));
	platform->setCurrentIndex(std::max(0, platform->findData(QString::fromStdString(cfg.platform))));
	auto *channel = new QLineEdit(&dlg);
	channel->setMinimumWidth(260);
	channel->setPlaceholderText(tx("Chat.ChannelHint"));
	channel->setText(QString::fromStdString(!cfg.url.empty() ? cfg.url : cfg.channel));
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
	form->addRow(tx("Chat.Platform"), platform);
	form->addRow(tx("Chat.Channel"), channel);
	form->addRow(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	if (dlg.exec() == QDialog::Accepted)
		applyConfig(platform->currentData().toString().toStdString(), channel->text().trimmed().toStdString());
}

void ChatDock::applyConfig(const std::string &platform, const std::string &text)
{
	ChatSlot next;
	next.id = slot_;
	next.platform = platform;
	const chat::Input in = chat::normalizeInput(platform, text);
	next.url = in.url;
	next.channel = in.channel;

	ConfigManager::instance().update([&](Settings &s) {
		for (auto &c : s.chats)
			if (c.id == slot_)
				c = next;
	});
	updateTitle();

	const std::string url = chat::buildUrl(next);
	if (url.empty()) {
		showMessage(platform == "tiktok" || platform == "custom" ? tx("Chat.NeedUrl") : tx("Chat.Empty"));
		return;
	}
	if (browser_) {
		browser_->setURL(url);
	} else {
		closed_ = false;
		tries_ = 0;
		retry_->start();
		tryCreateBrowser();
	}
}

void ChatDock::onReload()
{
	if (browser_)
		browser_->reloadPage();
}

void ChatDock::onExternal()
{
	const std::string url = chat::buildUrl(slotConfig(slot_));
	if (!url.empty())
		QDesktopServices::openUrl(QUrl(QString::fromStdString(url)));
}

void ChatDock::onDock(int area)
{
	QDockWidget *d = docks::find(dockId(slot_));
	auto *mw = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!d || !mw)
		return;
	if (area == 0) {
		d->setFloating(true);
	} else {
		mw->addDockWidget(static_cast<Qt::DockWidgetArea>(area), d);
		d->setFloating(false);
		d->show();
	}
	obs_log(LOG_INFO, "chat dock '%s': moved to %s", slot_.c_str(),
		area == Qt::LeftDockWidgetArea ? "left" : area == Qt::RightDockWidgetArea ? "right" : "floating");
}

} // namespace amadeus
