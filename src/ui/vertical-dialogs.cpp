#include "vertical-dialogs.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <util/bmem.h>

#include "multistream/encoder-catalog.hpp"
#include "ui/vertical-ui-common.hpp"
#include "vertical/vertical-engine.hpp"

namespace amadeus {

using ui::tx;

namespace {

struct Preset {
	const char *label;
	int w, h;
};
constexpr Preset kPresets[] = {
	{"1080 x 1920 (9:16)", 1080, 1920},
	{"720 x 1280 (9:16)", 720, 1280},
	{"1080 x 1350 (4:5)", 1080, 1350},
	{"1080 x 1080 (1:1)", 1080, 1080},
};

std::vector<std::string> mainSceneNames()
{
	std::vector<std::string> out;
	char **names = obs_frontend_get_scene_names();
	if (!names)
		return out;
	for (char **n = names; *n; ++n)
		out.emplace_back(*n);
	bfree(names);
	return out;
}

} // namespace

// ---- Linked scenes --------------------------------------------------------------------------------

LinkedScenesDialog::LinkedScenesDialog(const QString &verticalSceneName, const std::vector<std::string> &linked,
				       QWidget *parent)
	: QDialog(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));
	setWindowTitle(tx("Linked.Title"));
	setMinimumWidth(340);

	auto *lay = new QVBoxLayout(this);
	auto *info = new QLabel(tx("Linked.Info").arg(verticalSceneName), this);
	info->setWordWrap(true);
	lay->addWidget(info);

	list_ = new QListWidget(this);
	const auto scenes = mainSceneNames();
	auto addEntry = [&](const std::string &name, bool checked, bool missing) {
		auto *item = new QListWidgetItem(QString::fromStdString(name) + (missing ? tx("Linked.Missing") : QString()),
						 list_);
		item->setData(Qt::UserRole, QString::fromStdString(name));
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
	};
	for (const auto &s : scenes)
		addEntry(s, std::find(linked.begin(), linked.end(), s) != linked.end(), false);
	for (const auto &s : linked) // links to scenes that no longer exist stay visible so they can be removed
		if (std::find(scenes.begin(), scenes.end(), s) == scenes.end())
			addEntry(s, true, true);
	lay->addWidget(list_, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	lay->addWidget(buttons);
}

std::vector<std::string> LinkedScenesDialog::selected() const
{
	std::vector<std::string> out;
	for (int i = 0; i < list_->count(); ++i) {
		const QListWidgetItem *it = list_->item(i);
		if (it->checkState() == Qt::Checked)
			out.push_back(it->data(Qt::UserRole).toString().toStdString());
	}
	return out;
}

// ---- Transform ----------------------------------------------------------------------------------------

TransformDialog::TransformDialog(const std::string &sceneId, size_t index, QWidget *parent)
	: QDialog(parent), sceneId_(sceneId), index_(index)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));
	setWindowTitle(tx("Transform.Title"));

	const auto info = VerticalEngine::instance().item(sceneId, index);
	auto *lay = new QVBoxLayout(this);
	if (!info || info->missing || info->srcW <= 0 || info->srcH <= 0) {
		lay->addWidget(new QLabel(tx("Transform.NoSource"), this));
		auto *close = new QDialogButtonBox(QDialogButtonBox::Close, this);
		connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
		lay->addWidget(close);
		return;
	}
	valid_ = true;
	srcW_ = info->srcW;
	srcH_ = info->srcH;

	auto dspin = [this](double min, double max, double v, int dec, const QString &suffix) {
		auto *s = new QDoubleSpinBox(this);
		s->setRange(min, max);
		s->setDecimals(dec);
		s->setValue(v);
		s->setSuffix(suffix);
		return s;
	};
	auto ispin = [this](int v, int max) {
		auto *s = new QSpinBox(this);
		s->setRange(0, max);
		s->setValue(v);
		s->setSuffix(QStringLiteral(" px"));
		return s;
	};

	auto *form = new QFormLayout();
	x_ = dspin(-100000, 100000, info->cfg.x, 1, QStringLiteral(" px"));
	y_ = dspin(-100000, 100000, info->cfg.y, 1, QStringLiteral(" px"));
	scaleX_ = dspin(1, 10000, info->cfg.scaleX * 100.0, 2, QStringLiteral(" %"));
	scaleY_ = dspin(1, 10000, info->cfg.scaleY * 100.0, 2, QStringLiteral(" %"));
	keepRatio_ = new QCheckBox(tx("Transform.KeepRatio"), this);
	keepRatio_->setChecked(true);
	form->addRow(tx("Transform.X"), x_);
	form->addRow(tx("Transform.Y"), y_);
	form->addRow(tx("Transform.ScaleX"), scaleX_);
	form->addRow(tx("Transform.ScaleY"), scaleY_);
	form->addRow(QString(), keepRatio_);
	connect(scaleX_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
		if (keepRatio_->isChecked()) {
			const QSignalBlocker b(scaleY_);
			scaleY_->setValue(v);
		}
	});
	connect(scaleY_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
		if (keepRatio_->isChecked()) {
			const QSignalBlocker b(scaleX_);
			scaleX_->setValue(v);
		}
	});

	cropL_ = ispin(info->cfg.cropLeft, srcW_ - 1);
	cropR_ = ispin(info->cfg.cropRight, srcW_ - 1);
	cropT_ = ispin(info->cfg.cropTop, srcH_ - 1);
	cropB_ = ispin(info->cfg.cropBottom, srcH_ - 1);
	form->addRow(tx("Transform.CropLeft"), cropL_);
	form->addRow(tx("Transform.CropTop"), cropT_);
	form->addRow(tx("Transform.CropRight"), cropR_);
	form->addRow(tx("Transform.CropBottom"), cropB_);
	lay->addLayout(form);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &TransformDialog::apply);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	lay->addWidget(buttons);
}

void TransformDialog::apply()
{
	geom::ItemGeom g;
	g.x = static_cast<float>(x_->value());
	g.y = static_cast<float>(y_->value());
	g.scaleX = static_cast<float>(scaleX_->value() / 100.0);
	g.scaleY = static_cast<float>(scaleY_->value() / 100.0);
	g.srcW = srcW_;
	g.srcH = srcH_;
	g.cropL = cropL_->value();
	g.cropR = cropR_->value();
	g.cropT = cropT_->value();
	g.cropB = cropB_->value();
	// Never crop the source away completely.
	if (g.cropL + g.cropR >= srcW_) {
		g.cropL = 0;
		g.cropR = 0;
	}
	if (g.cropT + g.cropB >= srcH_) {
		g.cropT = 0;
		g.cropB = 0;
	}
	VerticalEngine::instance().setItemGeom(sceneId_, index_, g);
	accept();
}

// ---- Canvas settings --------------------------------------------------------------------------------------

CanvasSettingsDialog::CanvasSettingsDialog(const VerticalCanvas &cfg, QWidget *parent) : QDialog(parent), base_(cfg)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));
	setWindowTitle(tx("Settings.Title"));
	setMinimumWidth(420);

	auto *lay = new QVBoxLayout(this);

	// ---- canvas
	auto *canvasBox = new QGroupBox(tx("Settings.Canvas"), this);
	auto *cf = new QFormLayout(canvasBox);
	preset_ = new QComboBox(canvasBox);
	int presetIndex = static_cast<int>(std::size(kPresets)); // "Custom"
	for (size_t i = 0; i < std::size(kPresets); ++i) {
		preset_->addItem(QString::fromUtf8(kPresets[i].label));
		if (kPresets[i].w == cfg.width && kPresets[i].h == cfg.height)
			presetIndex = static_cast<int>(i);
	}
	preset_->addItem(tx("Settings.Custom"));
	width_ = new QSpinBox(canvasBox);
	width_->setRange(64, 4096);
	width_->setSingleStep(2);
	width_->setValue(cfg.width);
	height_ = new QSpinBox(canvasBox);
	height_->setRange(64, 4096);
	height_->setSingleStep(2);
	height_->setValue(cfg.height);
	fps_ = new QComboBox(canvasBox);
	fps_->addItem(tx("Settings.FpsMain"), 0);
	fps_->addItem(QStringLiteral("30"), 30);
	fps_->addItem(QStringLiteral("60"), 60);
	int fpsIndex = fps_->findData(cfg.fps);
	if (fpsIndex < 0) {
		fps_->addItem(QString::number(cfg.fps), cfg.fps);
		fpsIndex = fps_->count() - 1;
	}
	fps_->setCurrentIndex(fpsIndex);
	cf->addRow(tx("Settings.Preset"), preset_);
	cf->addRow(tx("Settings.Width"), width_);
	cf->addRow(tx("Settings.Height"), height_);
	cf->addRow(tx("Settings.Fps"), fps_);
	preset_->setCurrentIndex(presetIndex);
	connect(preset_, &QComboBox::currentIndexChanged, this, &CanvasSettingsDialog::onPreset);
	lay->addWidget(canvasBox);

	// ---- recording / replay
	const VerticalOutputSettings &o = cfg.output;
	auto *outBox = new QGroupBox(tx("Settings.Output"), this);
	auto *of = new QFormLayout(outBox);

	auto *dirRow = new QWidget(outBox);
	auto *dirLay = new QHBoxLayout(dirRow);
	dirLay->setContentsMargins(0, 0, 0, 0);
	dir_ = new QLineEdit(QString::fromStdString(o.directory), dirRow);
	dir_->setPlaceholderText(tx("Settings.DirDefault"));
	auto *browse = new QPushButton(QStringLiteral("..."), dirRow);
	connect(browse, &QPushButton::clicked, this, &CanvasSettingsDialog::onBrowse);
	dirLay->addWidget(dir_, 1);
	dirLay->addWidget(browse);

	filename_ = new QLineEdit(QString::fromStdString(o.filenameFormat), outBox);
	format_ = new QComboBox(outBox);
	format_->addItem(QStringLiteral("mkv"));
	format_->addItem(QStringLiteral("mp4"));
	format_->setCurrentText(QString::fromStdString(o.format));

	videoEnc_ = new QComboBox(outBox);
	for (const auto &e : availableVideoEncoders())
		videoEnc_->addItem(QString::fromStdString(e.name), QString::fromStdString(e.id));
	int vi = videoEnc_->findData(QString::fromStdString(o.videoEncoder));
	if (vi < 0) {
		videoEnc_->addItem(QString::fromStdString(o.videoEncoder), QString::fromStdString(o.videoEncoder));
		vi = videoEnc_->count() - 1;
	}
	videoEnc_->setCurrentIndex(vi);

	audioEnc_ = new QComboBox(outBox);
	for (const auto &e : availableAudioEncoders())
		audioEnc_->addItem(QString::fromStdString(e.name), QString::fromStdString(e.id));
	int ai = audioEnc_->findData(QString::fromStdString(o.audioEncoder));
	if (ai < 0) {
		audioEnc_->addItem(QString::fromStdString(o.audioEncoder), QString::fromStdString(o.audioEncoder));
		ai = audioEnc_->count() - 1;
	}
	audioEnc_->setCurrentIndex(ai);

	vBitrate_ = new QSpinBox(outBox);
	vBitrate_->setRange(100, 100000);
	vBitrate_->setSuffix(QStringLiteral(" kbps"));
	vBitrate_->setValue(o.videoBitrate);
	aBitrate_ = new QSpinBox(outBox);
	aBitrate_->setRange(32, 640);
	aBitrate_->setSuffix(QStringLiteral(" kbps"));
	aBitrate_->setValue(o.audioBitrate);
	track_ = new QSpinBox(outBox);
	track_->setRange(1, 6);
	track_->setValue(o.audioTrack);
	replaySec_ = new QSpinBox(outBox);
	replaySec_->setRange(5, 1800);
	replaySec_->setSuffix(QStringLiteral(" s"));
	replaySec_->setValue(o.replaySeconds);

	of->addRow(tx("Settings.Dir"), dirRow);
	of->addRow(tx("Settings.Filename"), filename_);
	of->addRow(tx("Settings.Format"), format_);
	of->addRow(tx("Settings.VideoEncoder"), videoEnc_);
	of->addRow(tx("Settings.VideoBitrate"), vBitrate_);
	of->addRow(tx("Settings.AudioEncoder"), audioEnc_);
	of->addRow(tx("Settings.AudioBitrate"), aBitrate_);
	of->addRow(tx("Settings.AudioTrack"), track_);
	of->addRow(tx("Settings.ReplaySeconds"), replaySec_);
	lay->addWidget(outBox);

	auto *hint = new QLabel(tx("Settings.Hint"), this);
	hint->setObjectName(QStringLiteral("hint"));
	hint->setWordWrap(true);
	lay->addWidget(hint);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	lay->addWidget(buttons);
}

void CanvasSettingsDialog::onPreset(int index)
{
	if (index < 0 || index >= static_cast<int>(std::size(kPresets)))
		return; // "Custom": leave the spin boxes alone
	width_->setValue(kPresets[index].w);
	height_->setValue(kPresets[index].h);
}

void CanvasSettingsDialog::onBrowse()
{
	const QString dir = QFileDialog::getExistingDirectory(this, tx("Settings.Dir"), dir_->text());
	if (!dir.isEmpty())
		dir_->setText(dir);
}

VerticalCanvas CanvasSettingsDialog::result() const
{
	VerticalCanvas c = base_;
	c.width = width_->value() & ~1;
	c.height = height_->value() & ~1;
	c.fps = fps_->currentData().toInt();
	VerticalOutputSettings &o = c.output;
	o.directory = dir_->text().trimmed().toStdString();
	o.filenameFormat = filename_->text().trimmed().toStdString();
	o.format = format_->currentText().toStdString();
	o.videoEncoder = videoEnc_->currentData().toString().toStdString();
	if (o.videoEncoder != base_.output.videoEncoder)
		o.encoderPreset.clear(); // presets are encoder specific
	o.audioEncoder = audioEnc_->currentData().toString().toStdString();
	o.videoBitrate = vBitrate_->value();
	o.audioBitrate = aBitrate_->value();
	o.audioTrack = track_->value();
	o.replaySeconds = replaySec_->value();
	return c;
}

} // namespace amadeus
