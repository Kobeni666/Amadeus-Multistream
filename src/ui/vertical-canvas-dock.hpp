#pragma once

#include <cstdint>

#include <QTimer>
#include <QWidget>

class QLabel;
class QPushButton;
class QStackedWidget;

namespace amadeus {

class VerticalPreview;

// "Vertical Canvas": live GPU preview + canvas on/off + vertical recording / Replay Buffer.
class VerticalCanvasDock : public QWidget {
	Q_OBJECT

public:
	explicit VerticalCanvasDock(QWidget *parent = nullptr);
	~VerticalCanvasDock() override;

public slots:
	void refresh();

private slots:
	void onToggleCanvas();
	void onToggleRecording();
	void onToggleReplay();
	void onSaveReplay();
	void onSettings();

private:
	void warn(const QString &text);

	void layoutPreviews();

	VerticalPreview *preview_ = nullptr;   // edit (studio) or live (normal)
	VerticalPreview *programPreview_ = nullptr; // program, studio mode only
	QWidget *previews_ = nullptr;
	QLabel *editLabel_ = nullptr;
	QLabel *programLabel_ = nullptr;
	QStackedWidget *stack_ = nullptr;
	QLabel *offLabel_ = nullptr;
	QLabel *status_ = nullptr;
	QPushButton *canvasBtn_ = nullptr;
	QPushButton *settingsBtn_ = nullptr;
	QPushButton *recBtn_ = nullptr;
	QPushButton *replayBtn_ = nullptr;
	QPushButton *saveBtn_ = nullptr;
	QTimer timer_;
	uint64_t listener_ = 0;
};

} // namespace amadeus
