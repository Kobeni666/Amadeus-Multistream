#include "chat-dock.hpp"

#include <algorithm>
#include <vector>

#include <QComboBox>
#include <QDesktopServices>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QTimer>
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

	const ChatSlot cfg = slotConfig(slotId);

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(6);

	auto *row = new QHBoxLayout();
	platform_ = new QComboBox(this);
	for (const char *p : kPlatforms)
		platform_->addItem(tx(chat::platformTitleKey(p)), QString::fromLatin1(p));
	platform_->setCurrentIndex(std::max(0, platform_->findData(QString::fromStdString(cfg.platform))));
	channel_ = new QLineEdit(this);
	channel_->setPlaceholderText(tx("Chat.ChannelHint"));
	channel_->setText(QString::fromStdString(!cfg.url.empty() ? cfg.url : cfg.channel));
	auto *apply = new QPushButton(tx("Chat.Apply"), this);
	row->addWidget(platform_);
	row->addWidget(channel_, 1);
	row->addWidget(apply);
	root->addLayout(row);

	auto *tools = new QHBoxLayout();
	auto *left = new QPushButton(tx("Chat.DockLeft"), this);
	auto *right = new QPushButton(tx("Chat.DockRight"), this);
	auto *floating = new QPushButton(tx("Chat.Float"), this);
	auto *reload = new QPushButton(tx("Chat.Reload"), this);
	auto *external = new QPushButton(tx("Chat.External"), this);
	for (auto *b : {left, right, floating, reload, external})
		tools->addWidget(b);
	root->addLayout(tools);

	host_ = new QWidget(this);
	body_ = new QVBoxLayout(host_);
	body_->setContentsMargins(0, 0, 0, 0);
	message_ = new QLabel(host_);
	message_->setObjectName(QStringLiteral("offLabel"));
	message_->setAlignment(Qt::AlignCenter);
	message_->setWordWrap(true);
	body_->addWidget(message_);
	root->addWidget(host_, 1);

	retry_ = new QTimer(this);
	retry_->setInterval(500);
	connect(retry_, &QTimer::timeout, this, &ChatDock::tryCreateBrowser);

	connect(apply, &QPushButton::clicked, this, &ChatDock::onApply);
	connect(channel_, &QLineEdit::returnPressed, this, &ChatDock::onApply);
	connect(reload, &QPushButton::clicked, this, &ChatDock::onReload);
	connect(external, &QPushButton::clicked, this, &ChatDock::onExternal);
	connect(left, &QPushButton::clicked, this, [this] { onDock(Qt::LeftDockWidgetArea); });
	connect(right, &QPushButton::clicked, this, [this] { onDock(Qt::RightDockWidgetArea); });
	connect(floating, &QPushButton::clicked, this, [this] { onDock(0); });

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
	if (QDockWidget *d = docks::find(dockId(slot_)))
		d->setWindowTitle(title); // objectName (the persistence key) is untouched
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

void ChatDock::onApply()
{
	const std::string platform = platform_->currentData().toString().toStdString();
	const std::string text = channel_->text().trimmed().toStdString();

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
