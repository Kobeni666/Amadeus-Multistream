#include "vertical-canvas-dock.hpp"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "config/config-manager.hpp"
#include "ui/vertical-dialogs.hpp"
#include "ui/vertical-preview.hpp"
#include "ui/vertical-ui-common.hpp"
#include "vertical/vertical-engine.hpp"
#include "vertical/vertical-integration.hpp"
#include "vertical/vertical-outputs.hpp"

namespace amadeus {

using ui::tx;

VerticalCanvasDock::VerticalCanvasDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(4);

	// ---- header
	auto *head = new QHBoxLayout();
	canvasBtn_ = new QPushButton(this);
	canvasBtn_->setObjectName(QStringLiteral("primaryButton"));
	canvasBtn_->setCheckable(true);
	settingsBtn_ = new QPushButton(tx("Canvas.Settings"), this);
	head->addWidget(canvasBtn_, 1);
	head->addWidget(settingsBtn_);
	root->addLayout(head);

	// ---- preview (or explanation while it is not available)
	stack_ = new QStackedWidget(this);
	offLabel_ = new QLabel(this);
	offLabel_->setObjectName(QStringLiteral("offLabel"));
	offLabel_->setAlignment(Qt::AlignCenter);
	offLabel_->setWordWrap(true);
	previews_ = new QWidget(this);
	auto *pl = new QGridLayout(previews_);
	pl->setContentsMargins(0, 0, 0, 0);
	pl->setSpacing(6);
	editLabel_ = new QLabel(tx("Studio.Preview"), previews_);
	programLabel_ = new QLabel(tx("Studio.Program"), previews_);
	editLabel_->setObjectName(QStringLiteral("hint"));
	programLabel_->setObjectName(QStringLiteral("hint"));
	preview_ = new VerticalPreview(previews_);
	programPreview_ = new VerticalPreview(previews_);
	programPreview_->setInteractive(false);
	pl->addWidget(editLabel_, 0, 0);
	pl->addWidget(programLabel_, 0, 1);
	pl->addWidget(preview_, 1, 0);
	pl->addWidget(programPreview_, 1, 1);
	stack_->addWidget(offLabel_);
	stack_->addWidget(previews_);
	root->addWidget(stack_, 1);

	// ---- outputs
	auto *row = new QGridLayout(); // 2 columns keep the dock's minimum width small
	recBtn_ = new QPushButton(this);
	recBtn_->setCheckable(true);
	recBtn_->setObjectName(QStringLiteral("primaryButton"));
	replayBtn_ = new QPushButton(this);
	replayBtn_->setCheckable(true);
	replayBtn_->setObjectName(QStringLiteral("primaryButton"));
	saveBtn_ = new QPushButton(tx("Canvas.SaveReplay"), this);
	row->addWidget(recBtn_, 0, 0);
	row->addWidget(replayBtn_, 0, 1);
	row->addWidget(saveBtn_, 1, 0, 1, 2);
	root->addLayout(row);

	status_ = new QLabel(this);
	status_->setObjectName(QStringLiteral("status"));
	status_->setWordWrap(true);
	root->addWidget(status_);

	connect(canvasBtn_, &QPushButton::clicked, this, &VerticalCanvasDock::onToggleCanvas);
	connect(settingsBtn_, &QPushButton::clicked, this, &VerticalCanvasDock::onSettings);
	connect(recBtn_, &QPushButton::clicked, this, &VerticalCanvasDock::onToggleRecording);
	connect(replayBtn_, &QPushButton::clicked, this, &VerticalCanvasDock::onToggleReplay);
	connect(saveBtn_, &QPushButton::clicked, this, &VerticalCanvasDock::onSaveReplay);

	listener_ = VerticalEngine::instance().addListener([this](EngineEvent ev) {
		if (ev == EngineEvent::Running || ev == EngineEvent::Program)
			refresh();
	});

	// Output signals come from libobs threads: hop to the Qt thread.
	VerticalOutputs::instance().setChangeCallback(
		[this] { QMetaObject::invokeMethod(this, "refresh", Qt::QueuedConnection); });

	// Reaps finished outputs and keeps the buttons honest even if a signal was missed.
	timer_.setInterval(500);
	connect(&timer_, &QTimer::timeout, this, &VerticalCanvasDock::refresh);
	timer_.start();

	refresh();
}

VerticalCanvasDock::~VerticalCanvasDock()
{
	timer_.stop();
	VerticalOutputs::instance().setChangeCallback(nullptr);
	VerticalEngine::instance().removeListener(listener_);
}

void VerticalCanvasDock::refresh()
{
	VerticalOutputs &outs = VerticalOutputs::instance();
	outs.poll();
	const VerticalOutputsStatus st = outs.status();
	const bool running = VerticalEngine::instance().running();

	canvasBtn_->setChecked(running);
	canvasBtn_->setText(running ? tx("Canvas.Stop") : tx("Canvas.Start"));

	if (!VerticalPreview::supported())
		offLabel_->setText(tx("Canvas.NoPreview"));
	else
		offLabel_->setText(tx("Canvas.Off"));
	stack_->setCurrentIndex(running && VerticalPreview::supported() ? 1 : 0);
	layoutPreviews();

	const bool recOn = st.recording != RecState::Idle;
	const bool repOn = st.replay != RecState::Idle;
	recBtn_->setChecked(recOn);
	recBtn_->setText(recOn ? tx("Canvas.StopRecording") : tx("Canvas.Record"));
	recBtn_->setEnabled(running || recOn);
	replayBtn_->setChecked(repOn);
	replayBtn_->setText(repOn ? tx("Canvas.StopReplay") : tx("Canvas.Replay"));
	replayBtn_->setEnabled(running || repOn);
	saveBtn_->setEnabled(st.replay == RecState::Active);

	QString text;
	if (!st.message.empty())
		text = QString::fromStdString(st.message);
	else if (!st.lastReplayPath.empty())
		text = tx("Canvas.LastReplay").arg(QString::fromStdString(st.lastReplayPath));
	else if (!st.lastRecordingPath.empty())
		text = tx("Canvas.LastRecording").arg(QString::fromStdString(st.lastRecordingPath));
	else if (running) {
		const VerticalEngine &e = VerticalEngine::instance();
		text = tx("Canvas.Info").arg(e.width()).arg(e.height()).arg(e.fps(), 0, 'f', 0);
	}
	status_->setText(text);
	status_->setVisible(!text.isEmpty()); // an empty label would still reserve height
}

// Studio mode: Edit | Program side by side. Otherwise one interactive preview of what is live.
void VerticalCanvasDock::layoutPreviews()
{
	const bool studio = VerticalEngine::instance().studioMode();
	preview_->setRenderPreviewScene(studio);
	programPreview_->setRenderPreviewScene(false);
	programPreview_->setVisible(studio);
	editLabel_->setVisible(studio);
	programLabel_->setVisible(studio);
}

void VerticalCanvasDock::warn(const QString &text)
{
	QMessageBox::warning(this, tx("Canvas.Title"), text);
}

void VerticalCanvasDock::onToggleCanvas()
{
	std::string err;
	const bool want = !VerticalEngine::instance().running();
	if (!vertical::setEnabled(want, err))
		warn(QString::fromStdString(err));
	refresh();
}

void VerticalCanvasDock::onToggleRecording()
{
	std::string err;
	VerticalOutputs &o = VerticalOutputs::instance();
	if (o.status().recording != RecState::Idle)
		o.stopRecording();
	else if (!o.startRecording(err))
		warn(QString::fromStdString(err));
	refresh();
}

void VerticalCanvasDock::onToggleReplay()
{
	std::string err;
	VerticalOutputs &o = VerticalOutputs::instance();
	if (o.status().replay != RecState::Idle)
		o.stopReplay();
	else if (!o.startReplay(err))
		warn(QString::fromStdString(err));
	refresh();
}

void VerticalCanvasDock::onSaveReplay()
{
	std::string err;
	if (!VerticalOutputs::instance().saveReplay(err))
		warn(QString::fromStdString(err));
	refresh();
}

void VerticalCanvasDock::onSettings()
{
	const Settings s = ConfigManager::instance().snapshot();
	const Profile *p = s.activeProfile();
	if (!p)
		return;
	CanvasSettingsDialog dlg(p->vertical, this);
	if (dlg.exec() != QDialog::Accepted)
		return;

	std::string err;
	const VerticalCanvas next = dlg.result();
	if (!vertical::applySettings(next, err)) {
		warn(QString::fromStdString(err));
		// Outputs/canvas settings that do not need a restart should still be kept.
		VerticalCanvas keep = p->vertical;
		keep.output = next.output;
		std::string ignore;
		vertical::applySettings(keep, ignore);
	}
	refresh();
}

} // namespace amadeus
