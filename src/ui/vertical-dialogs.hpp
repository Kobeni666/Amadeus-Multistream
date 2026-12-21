#pragma once

#include <string>
#include <vector>

#include <QDialog>

#include "config/config-types.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QSpinBox;

namespace amadeus {

// "Linked Scenes": choose the main OBS scenes that activate a vertical scene.
class LinkedScenesDialog : public QDialog {
	Q_OBJECT

public:
	LinkedScenesDialog(const QString &verticalSceneName, const std::vector<std::string> &linked,
			   QWidget *parent = nullptr);
	std::vector<std::string> selected() const;

private:
	QListWidget *list_ = nullptr;
};

// Numeric transform + crop of one item (the preview handles cover the mouse workflow).
class TransformDialog : public QDialog {
	Q_OBJECT

public:
	TransformDialog(const std::string &sceneId, size_t index, QWidget *parent = nullptr);
	bool valid() const { return valid_; }

private slots:
	void apply();

private:
	std::string sceneId_;
	size_t index_;
	bool valid_ = false;
	int srcW_ = 0, srcH_ = 0;
	QDoubleSpinBox *x_ = nullptr, *y_ = nullptr, *scaleX_ = nullptr, *scaleY_ = nullptr;
	QSpinBox *cropL_ = nullptr, *cropT_ = nullptr, *cropR_ = nullptr, *cropB_ = nullptr;
	QCheckBox *keepRatio_ = nullptr;
};

// Canvas size / FPS and vertical recording + Replay Buffer settings.
class CanvasSettingsDialog : public QDialog {
	Q_OBJECT

public:
	explicit CanvasSettingsDialog(const VerticalCanvas &cfg, QWidget *parent = nullptr);
	VerticalCanvas result() const;

private slots:
	void onPreset(int index);
	void onBrowse();

private:
	VerticalCanvas base_;
	QComboBox *preset_ = nullptr;
	QSpinBox *width_ = nullptr, *height_ = nullptr;
	QComboBox *fps_ = nullptr;
	QLineEdit *dir_ = nullptr, *filename_ = nullptr;
	QComboBox *format_ = nullptr, *videoEnc_ = nullptr, *audioEnc_ = nullptr;
	QSpinBox *vBitrate_ = nullptr, *aBitrate_ = nullptr, *track_ = nullptr, *replaySec_ = nullptr;
};

} // namespace amadeus
