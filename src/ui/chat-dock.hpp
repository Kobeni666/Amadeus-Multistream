#pragma once

#include <string>

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class QVBoxLayout;
struct QCef;
class QCefWidget;

namespace amadeus {

// One chat panel (Twitch / Kick / YouTube / TikTok / custom URL) rendered with OBS' own CEF
// browser (obs-browser panel API). Creates the browser lazily, the first time the dock is shown
// (obs-browser loads after this module, and hidden docks cost nothing).
// The dock id is fixed per slot ("amadeus-chat-slot1".."slot4") so OBS persists its position.
class ChatDock : public QWidget {
	Q_OBJECT

public:
	explicit ChatDock(const std::string &slotId, QWidget *parent = nullptr);
	~ChatDock() override;

	static std::string dockId(const std::string &slotId) { return "amadeus-chat-" + slotId; }
	std::string slotId() const { return slot_; }

	// Closes every CEF browser (OBS_FRONTEND_EVENT_EXIT: before CEF shuts down).
	static void closeAllBrowsers();

protected:
	void showEvent(QShowEvent *e) override;

private slots:
	void onConfigure();
	void onReload();
	void onExternal();
	void onDock(int area); // Qt::DockWidgetArea, 0 = floating
	void tryCreateBrowser();

private:
	void applyConfig(const std::string &platform, const std::string &text);
	void updateTitle();
	void showMessage(const QString &text);
	void closeBrowser();

	std::string slot_;
	QLabel *message_ = nullptr;
	QVBoxLayout *body_ = nullptr;
	QWidget *host_ = nullptr;
	QTimer *retry_ = nullptr;
	QCefWidget *browser_ = nullptr;
	int tries_ = 0;
	bool closed_ = false;
};

} // namespace amadeus
