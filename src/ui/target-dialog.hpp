#pragma once

#include <QDialog>

#include "config/config-types.hpp"

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLineEdit;
class QSpinBox;

namespace amadeus {

// Add / edit a stream target: platform preset, server, key, output mode (copy the main
// output or own encoder), reconnection policy.
class TargetDialog : public QDialog {
	Q_OBJECT

public:
	// `existing` == nullptr creates a new target.
	explicit TargetDialog(QWidget *parent = nullptr, const StreamTarget *existing = nullptr);

	StreamTarget result() const { return result_; }

private slots:
	void onPlatformChanged();
	void onModeChanged();
	void onCanvasChanged();
	void onVideoEncoderChanged();
	void onAccept();

private:
	void fillPresets(const QString &encoderId, const QString &current);

	StreamTarget result_;

	QLineEdit *name_ = nullptr;
	QComboBox *platform_ = nullptr;
	QLineEdit *server_ = nullptr;
	QLineEdit *key_ = nullptr;
	QComboBox *mode_ = nullptr;
	QCheckBox *autoStart_ = nullptr;

	QGroupBox *customGroup_ = nullptr;
	QComboBox *canvas_ = nullptr;
	QSpinBox *width_ = nullptr;
	QSpinBox *height_ = nullptr;
	QComboBox *videoEncoder_ = nullptr;
	QComboBox *preset_ = nullptr;
	QSpinBox *videoBitrate_ = nullptr;
	QSpinBox *keyint_ = nullptr;
	QComboBox *audioEncoder_ = nullptr;
	QSpinBox *audioBitrate_ = nullptr;
	QSpinBox *audioTrack_ = nullptr;

	QCheckBox *autoReconnect_ = nullptr;
	QSpinBox *retryDelay_ = nullptr;
	QSpinBox *maxRetries_ = nullptr;
};

} // namespace amadeus
