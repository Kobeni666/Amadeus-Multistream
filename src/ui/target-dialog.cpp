#include "target-dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSpinBox>
#include <QVBoxLayout>

#include <obs-module.h>

#include "config/config-manager.hpp"
#include "multistream/encoder-catalog.hpp"
#include "multistream/platform-presets.hpp"
#include "ui/platform-icon.hpp"

namespace amadeus {

namespace {

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QSpinBox *makeSpin(QWidget *parent, int min, int max, int value, const QString &suffix = QString())
{
	auto *s = new QSpinBox(parent);
	s->setRange(min, max);
	s->setValue(value);
	s->setSuffix(suffix);
	return s;
}

// Selects `id` in a combo whose items carry the encoder id as data; adds it if missing.
void selectOrAdd(QComboBox *combo, const QString &id)
{
	int idx = combo->findData(id);
	if (idx < 0) {
		combo->addItem(id, id);
		idx = combo->count() - 1;
	}
	combo->setCurrentIndex(idx);
}

} // namespace

TargetDialog::TargetDialog(QWidget *parent, const StreamTarget *existing) : QDialog(parent)
{
	const bool editing = existing != nullptr;
	StreamTarget t = editing ? *existing : StreamTarget{};
	if (!editing)
		t.platform = kPlatformPresets[0].id; // new targets start on the first preset (Twitch)
	setWindowTitle(editing ? T("Dialog.EditTitle") : T("Dialog.AddTitle"));
	setMinimumWidth(440);

	auto *root = new QVBoxLayout(this);

	// ---- connection
	auto *form = new QFormLayout();
	name_ = new QLineEdit(QString::fromStdString(t.name), this);

	platform_ = new QComboBox(this);
	const qreal dpr = devicePixelRatioF();
	for (const auto &p : kPlatformPresets)
		platform_->addItem(QIcon(platformIcon(QString::fromLatin1(p.id), 20, dpr)), QString::fromLatin1(p.label),
				   QString::fromLatin1(p.id));
	const int platformIdx = platform_->findData(QString::fromStdString(t.platform));
	platform_->setCurrentIndex(platformIdx >= 0 ? platformIdx : platform_->count() - 1);

	server_ = new QLineEdit(QString::fromStdString(t.server), this);
	server_->setPlaceholderText(QStringLiteral("rtmp://..."));
	key_ = new QLineEdit(QString::fromStdString(t.key), this);
	key_->setEchoMode(QLineEdit::Password);
	auto *showKey = new QCheckBox(T("Dialog.ShowKey"), this);
	auto *keyRow = new QWidget(this);
	auto *keyLayout = new QHBoxLayout(keyRow);
	keyLayout->setContentsMargins(0, 0, 0, 0);
	keyLayout->addWidget(key_, 1);
	keyLayout->addWidget(showKey);

	mode_ = new QComboBox(this);
	mode_->addItem(T("Dialog.Mode.Copy"), static_cast<int>(OutputMode::CopyMain));
	mode_->addItem(T("Dialog.Mode.Custom"), static_cast<int>(OutputMode::Custom));
	mode_->setCurrentIndex(t.mode == OutputMode::Custom ? 1 : 0);

	autoStart_ = new QCheckBox(T("Dialog.AutoStart"), this);
	autoStart_->setChecked(t.enabled);

	form->addRow(T("Dialog.Name"), name_);
	form->addRow(T("Dialog.Platform"), platform_);
	form->addRow(T("Dialog.Server"), server_);
	form->addRow(T("Dialog.Key"), keyRow);
	form->addRow(T("Dialog.Mode"), mode_);
	form->addRow(QString(), autoStart_);
	root->addLayout(form);

	// ---- custom encoder
	customGroup_ = new QGroupBox(T("Dialog.Custom"), this);
	auto *cf = new QFormLayout(customGroup_);

	canvas_ = new QComboBox(customGroup_);
	canvas_->addItem(T("Row.Canvas.Horizontal"), static_cast<int>(Canvas::Horizontal));
	canvas_->addItem(T("Row.Canvas.Vertical"), static_cast<int>(Canvas::Vertical));
	canvas_->setCurrentIndex(t.canvas == Canvas::Vertical ? 1 : 0);

	width_ = makeSpin(customGroup_, 0, 8192, t.width);
	height_ = makeSpin(customGroup_, 0, 8192, t.height);
	width_->setSpecialValueText(T("Dialog.Auto"));
	height_->setSpecialValueText(T("Dialog.Auto"));
	auto *sizeRow = new QWidget(customGroup_);
	auto *sizeLayout = new QHBoxLayout(sizeRow);
	sizeLayout->setContentsMargins(0, 0, 0, 0);
	sizeLayout->addWidget(width_);
	sizeLayout->addWidget(new QLabel(QStringLiteral("x"), sizeRow));
	sizeLayout->addWidget(height_);

	videoEncoder_ = new QComboBox(customGroup_);
	for (const auto &e : availableVideoEncoders())
		videoEncoder_->addItem(QString::fromStdString(e.name), QString::fromStdString(e.id));
	if (videoEncoder_->count() == 0)
		videoEncoder_->addItem(QStringLiteral("x264"), QStringLiteral("obs_x264"));
	selectOrAdd(videoEncoder_, QString::fromStdString(t.videoEncoder.empty() ? "obs_x264" : t.videoEncoder));

	preset_ = new QComboBox(customGroup_);
	preset_->setEditable(true);
	fillPresets(videoEncoder_->currentData().toString(), QString::fromStdString(t.encoderPreset));

	videoBitrate_ = makeSpin(customGroup_, 100, 100000, t.videoBitrate, QStringLiteral(" kbps"));
	keyint_ = makeSpin(customGroup_, 0, 10, t.keyintSec, QStringLiteral(" s"));
	keyint_->setSpecialValueText(T("Dialog.Auto"));

	audioEncoder_ = new QComboBox(customGroup_);
	for (const auto &e : availableAudioEncoders())
		audioEncoder_->addItem(QString::fromStdString(e.name), QString::fromStdString(e.id));
	if (audioEncoder_->count() == 0)
		audioEncoder_->addItem(QStringLiteral("AAC"), QStringLiteral("ffmpeg_aac"));
	selectOrAdd(audioEncoder_, QString::fromStdString(t.audioEncoder.empty() ? "ffmpeg_aac" : t.audioEncoder));

	audioBitrate_ = makeSpin(customGroup_, 32, 640, t.audioBitrate, QStringLiteral(" kbps"));
	audioTrack_ = makeSpin(customGroup_, 1, 6, t.audioTrack);

	cf->addRow(T("Dialog.Canvas"), canvas_);
	cf->addRow(T("Dialog.Resolution"), sizeRow);
	cf->addRow(T("Dialog.VideoEncoder"), videoEncoder_);
	cf->addRow(T("Dialog.Preset"), preset_);
	cf->addRow(T("Dialog.VideoBitrate"), videoBitrate_);
	cf->addRow(T("Dialog.Keyint"), keyint_);
	cf->addRow(T("Dialog.AudioEncoder"), audioEncoder_);
	cf->addRow(T("Dialog.AudioBitrate"), audioBitrate_);
	cf->addRow(T("Dialog.AudioTrack"), audioTrack_);
	root->addWidget(customGroup_);

	// ---- reconnection
	auto *reconnect = new QGroupBox(T("Dialog.Reconnect"), this);
	auto *rf = new QFormLayout(reconnect);
	autoReconnect_ = new QCheckBox(T("Dialog.AutoReconnect"), reconnect);
	autoReconnect_->setChecked(t.autoReconnect);
	retryDelay_ = makeSpin(reconnect, 1, 300, t.retryDelaySec, QStringLiteral(" s"));
	maxRetries_ = makeSpin(reconnect, 0, 1000, t.maxRetries);
	maxRetries_->setSpecialValueText(T("Dialog.Unlimited"));
	rf->addRow(autoReconnect_);
	rf->addRow(T("Dialog.RetryDelay"), retryDelay_);
	rf->addRow(T("Dialog.MaxRetries"), maxRetries_);
	root->addWidget(reconnect);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	root->addWidget(buttons);

	result_ = t;

	connect(buttons, &QDialogButtonBox::accepted, this, &TargetDialog::onAccept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(platform_, &QComboBox::currentIndexChanged, this, &TargetDialog::onPlatformChanged);
	connect(mode_, &QComboBox::currentIndexChanged, this, &TargetDialog::onModeChanged);
	connect(canvas_, &QComboBox::currentIndexChanged, this, &TargetDialog::onCanvasChanged);
	connect(videoEncoder_, &QComboBox::currentIndexChanged, this, &TargetDialog::onVideoEncoderChanged);
	connect(showKey, &QCheckBox::toggled, this,
		[this](bool on) { key_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password); });
	connect(autoReconnect_, &QCheckBox::toggled, retryDelay_, &QWidget::setEnabled);
	connect(autoReconnect_, &QCheckBox::toggled, maxRetries_, &QWidget::setEnabled);

	if (!editing)
		onPlatformChanged(); // prefill the server of the default platform
	onModeChanged();
	retryDelay_->setEnabled(t.autoReconnect);
	maxRetries_->setEnabled(t.autoReconnect);
}

void TargetDialog::fillPresets(const QString &encoderId, const QString &current)
{
	preset_->clear();
	preset_->addItem(QString()); // empty = encoder default
	for (const auto &p : knownPresetsFor(encoderId.toStdString()))
		preset_->addItem(QString::fromStdString(p));
	preset_->setCurrentText(current);
}

void TargetDialog::onPlatformChanged()
{
	const QString id = platform_->currentData().toString();
	const PlatformPreset &preset = findPlatformPreset(id.toStdString());
	if (!*preset.server)
		return;

	// Replace the server only when it is empty or still one of the built-in defaults.
	bool replace = server_->text().trimmed().isEmpty();
	for (const auto &p : kPlatformPresets)
		if (*p.server && server_->text().trimmed() == QString::fromLatin1(p.server))
			replace = true;
	if (replace)
		server_->setText(QString::fromLatin1(preset.server));
}

void TargetDialog::onModeChanged()
{
	const bool custom = mode_->currentData().toInt() == static_cast<int>(OutputMode::Custom);
	customGroup_->setEnabled(custom);
}

void TargetDialog::onCanvasChanged()
{
	// Convenience: a vertical canvas almost always means 1080x1920.
	const bool vertical = canvas_->currentData().toInt() == static_cast<int>(Canvas::Vertical);
	if (vertical && width_->value() == 0 && height_->value() == 0) {
		width_->setValue(1080);
		height_->setValue(1920);
	}
}

void TargetDialog::onVideoEncoderChanged()
{
	fillPresets(videoEncoder_->currentData().toString(), QString());
}

void TargetDialog::onAccept()
{
	const QString server = server_->text().trimmed();
	if (!isValidServerUrl(server.toStdString())) {
		QMessageBox::warning(this, windowTitle(), T("Dialog.Error.Server"));
		return;
	}

	StreamTarget t = result_;
	t.platform = platform_->currentData().toString().toStdString();
	t.name = name_->text().trimmed().toStdString();
	if (t.name.empty())
		t.name = platform_->currentText().toStdString();
	t.server = server.toStdString();
	t.key = key_->text().trimmed().toStdString();
	t.mode = static_cast<OutputMode>(mode_->currentData().toInt());
	t.enabled = autoStart_->isChecked();

	t.canvas = static_cast<Canvas>(canvas_->currentData().toInt());
	t.width = width_->value();
	t.height = height_->value();
	t.videoEncoder = videoEncoder_->currentData().toString().toStdString();
	t.encoderPreset = preset_->currentText().trimmed().toStdString();
	t.videoBitrate = videoBitrate_->value();
	t.keyintSec = keyint_->value();
	t.audioEncoder = audioEncoder_->currentData().toString().toStdString();
	t.audioBitrate = audioBitrate_->value();
	t.audioTrack = audioTrack_->value();

	t.autoReconnect = autoReconnect_->isChecked();
	t.retryDelaySec = retryDelay_->value();
	t.maxRetries = maxRetries_->value();

	// A copy target always follows the main (horizontal) canvas.
	if (t.mode == OutputMode::CopyMain)
		t.canvas = Canvas::Horizontal;

	result_ = t;
	accept();
}

} // namespace amadeus
