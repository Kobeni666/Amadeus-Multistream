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
#include <QLabel>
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
	auto makeBtn = [this, strip](const QString &glyph, const QString &tip) {
		auto *b = new QToolButton(this);
		b->setText(glyph);
		b->setToolTip(tip);
		b->setAutoRaise(true);
		b->setFixedSize(22, 22);
		b->setCursor(Qt::PointingHandCursor);
		strip->addWidget(b);
		return b;
	};
	QToolButton *cfgBtn = makeBtn(QStringLiteral("\u2699"), tx("Chat.Configure"));
	QToolButton *left = makeBtn(QStringLiteral("\u25C0"), tx("Chat.DockLeft"));
	QToolButton *right = makeBtn(QStringLiteral("\u25B6"), tx("Chat.DockRight"));
	QToolButton *floating = makeBtn(QStringLiteral("\u29C9"), tx("Chat.Float"));
	QToolButton *reload = makeBtn(QStringLiteral("\u27F3"), tx("Chat.Reload"));
	QToolButton *external = makeBtn(QStringLiteral("\u2197"), tx("Chat.External"));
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
	if (!c.channel.empty() && c.platform != "tiktok")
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
	if (chat::isHttpUrl(text))
		next.url = text;
	else
		next.channel = text;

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
