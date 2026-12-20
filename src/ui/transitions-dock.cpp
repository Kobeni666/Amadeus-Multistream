#include "transitions-dock.hpp"

#include <QCheckBox>
#include <QMetaObject>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>
#include <plugin-support.h>

#include "config/config-manager.hpp"
#include "ui/main-transitions.hpp"
#include "ui/vertical-ui-common.hpp"
#include "vertical/vertical-engine.hpp"
#include "vertical/vertical-integration.hpp"

namespace amadeus {

using ui::tx;

namespace {

const char *const kTypes[3] = {"cut", "fade", "fade_black"};

int typeIndex(const std::string &t)
{
	for (int i = 0; i < 3; ++i)
		if (t == kTypes[i])
			return i;
	return 1;
}

void fillTypes(QComboBox *c)
{
	c->addItem(tx("Trans.Cut"), QString::fromLatin1(kTypes[0]));
	c->addItem(tx("Trans.Fade"), QString::fromLatin1(kTypes[1]));
	c->addItem(tx("Trans.FadeBlack"), QString::fromLatin1(kTypes[2]));
}

QSpinBox *makeDuration(QWidget *parent)
{
	auto *s = new QSpinBox(parent);
	s->setRange(0, 10000);
	s->setSingleStep(50);
	s->setSuffix(QStringLiteral(" ms"));
	return s;
}

} // namespace

TransitionsDock::TransitionsDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(8, 8, 8, 8);
	root->setSpacing(10);

	auto *mainBox = new QGroupBox(tx("Trans.MainCanvas"), this);
	buildMain(mainBox);
	auto *vertBox = new QGroupBox(tx("Trans.VerticalCanvas"), this);
	buildVertical(vertBox);
	root->addWidget(mainBox);
	root->addWidget(vertBox);
	root->addStretch(1);

	listener_ = VerticalEngine::instance().addListener([this](EngineEvent ev) {
		if (ev == EngineEvent::Program || ev == EngineEvent::ActiveScene || ev == EngineEvent::Scenes ||
		    ev == EngineEvent::Running)
			QMetaObject::invokeMethod(this, "refresh", Qt::QueuedConnection);
	});
	refresh();
}

TransitionsDock::~TransitionsDock()
{
	VerticalEngine::instance().removeListener(listener_);
}

void TransitionsDock::buildMain(QWidget *page)
{
	auto *l = new QVBoxLayout(page);
	mStudio_ = new QCheckBox(tx("Trans.StudioMode"), page);
	mType_ = new QComboBox(page);
	fillTypes(mType_);
	mDuration_ = makeDuration(page);
	mGo_ = new QPushButton(tx("Trans.ToProgram"), page);
	mGo_->setObjectName(QStringLiteral("primaryButton"));
	mInfo_ = new QLabel(page);
	mInfo_->setObjectName(QStringLiteral("hint"));
	mInfo_->setWordWrap(true);

	auto *row = new QHBoxLayout();
	row->addWidget(mType_, 1);
	row->addWidget(mDuration_);
	auto *quick = new QHBoxLayout();
	const char *const keys[3] = {"Trans.QuickCut", "Trans.QuickFade", "Trans.QuickFadeBlack"};
	for (int i = 0; i < 3; ++i) {
		mQuick_[i] = new QPushButton(tx(keys[i]), page);
		quick->addWidget(mQuick_[i]);
		connect(mQuick_[i], &QPushButton::clicked, this, [this, i] { onMainQuick(i); });
	}
	l->addWidget(mStudio_);
	l->addLayout(row);
	l->addWidget(mGo_);
	l->addLayout(quick);
	l->addWidget(mInfo_);

	connect(mStudio_, &QCheckBox::toggled, this, &TransitionsDock::onMainStudioToggled);
	connect(mType_, &QComboBox::currentIndexChanged, this, [this] { onMainSettingsChanged(); });
	connect(mDuration_, &QSpinBox::valueChanged, this, [this] { onMainSettingsChanged(); });
	connect(mGo_, &QPushButton::clicked, this, &TransitionsDock::onMainTransition);
}

void TransitionsDock::buildVertical(QWidget *page)
{
	auto *l = new QVBoxLayout(page);
	vStudio_ = new QCheckBox(tx("Trans.StudioMode"), page);
	vType_ = new QComboBox(page);
	fillTypes(vType_);
	vDuration_ = makeDuration(page);
	vGo_ = new QPushButton(tx("Trans.ToProgram"), page);
	vGo_->setObjectName(QStringLiteral("primaryButton"));
	vInfo_ = new QLabel(page);
	vInfo_->setObjectName(QStringLiteral("hint"));
	vInfo_->setWordWrap(true);

	auto *row = new QHBoxLayout();
	row->addWidget(vType_, 1);
	row->addWidget(vDuration_);
	auto *quick = new QHBoxLayout();
	const char *const keys[3] = {"Trans.QuickCut", "Trans.QuickFade", "Trans.QuickFadeBlack"};
	for (int i = 0; i < 3; ++i) {
		vQuick_[i] = new QPushButton(tx(keys[i]), page);
		quick->addWidget(vQuick_[i]);
		connect(vQuick_[i], &QPushButton::clicked, this, [this, i] { onVQuick(i); });
	}
	l->addWidget(vStudio_);
	l->addLayout(row);
	l->addWidget(vGo_);
	l->addLayout(quick);
	l->addWidget(vInfo_);

	connect(vStudio_, &QCheckBox::toggled, this, &TransitionsDock::onVStudioToggled);
	connect(vType_, &QComboBox::currentIndexChanged, this, [this] { onVSettingsChanged(); });
	connect(vDuration_, &QSpinBox::valueChanged, this, [this] { onVSettingsChanged(); });
	connect(vGo_, &QPushButton::clicked, this, &TransitionsDock::onVTransition);
}

void TransitionsDock::refresh()
{
	updating_ = true;

	// ---- main canvas (state lives in OBS)
	const bool mStudio = maintrans::studioActive();
	mStudio_->setChecked(mStudio);
	if (!maintrans::quickPending()) {
		mType_->setCurrentIndex(maintrans::currentType());
		mDuration_->setValue(maintrans::currentDuration());
	}
	mGo_->setEnabled(mStudio);
	for (auto *b : mQuick_)
		b->setEnabled(mStudio && !maintrans::quickPending());
	mInfo_->setText(mStudio ? tx("Trans.MainInfoStudio") : tx("Trans.MainInfoLive"));

	// ---- vertical canvas (state lives in the engine)
	VerticalEngine &eng = VerticalEngine::instance();
	const bool vStudio = eng.studioMode();
	const TransitionSettings ts = eng.transitionSettings();
	vStudio_->setChecked(vStudio);
	vType_->setCurrentIndex(typeIndex(ts.type));
	vDuration_->setValue(ts.durationMs);
	vGo_->setEnabled(vStudio && eng.running());
	for (auto *b : vQuick_)
		b->setEnabled(vStudio && eng.running());

	auto nameOf = [&](const std::string &id) {
		for (const auto &s : eng.scenes())
			if (s.id == id)
				return QString::fromStdString(s.name);
		return QStringLiteral("-");
	};
	if (!eng.running())
		vInfo_->setText(tx("Trans.VerticalOff"));
	else if (vStudio)
		vInfo_->setText(tx("Trans.VerticalInfo").arg(nameOf(eng.activeSceneId()), nameOf(eng.programSceneId())));
	else
		vInfo_->setText(tx("Trans.VerticalInfoLive").arg(nameOf(eng.programSceneId())));

	updating_ = false;
}

// ---- main canvas ----------------------------------------------------------------------------

void TransitionsDock::onMainStudioToggled(bool on)
{
	if (updating_)
		return;
	maintrans::setStudio(on);
	refresh();
}

void TransitionsDock::onMainSettingsChanged()
{
	if (updating_)
		return;
	const int idx = mType_->currentIndex();
	maintrans::setTypeAndDuration(idx, mDuration_->value());

	TransitionSettings ts;
	ts.type = kTypes[idx];
	ts.durationMs = mDuration_->value();
	ConfigManager::instance().update([&](Settings &s) {
		if (Profile *p = s.activeProfile())
			p->mainTransition = ts;
	});
}

void TransitionsDock::onMainTransition()
{
	maintrans::trigger();
}

void TransitionsDock::onMainQuick(int kind)
{
	if (maintrans::quick(kind, mDuration_->value()) && kind == maintrans::kCut)
		// A cut may not produce TRANSITION_STOPPED: make sure the user's transition comes back.
		QMetaObject::invokeMethod(this, [this] { maintrans::onFrontendEvent(OBS_FRONTEND_EVENT_TRANSITION_STOPPED); refresh(); }, Qt::QueuedConnection);
}

void TransitionsDock::onFrontendEvent(enum obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
		maintrans::onFrontendEvent(event);
		refresh();
		break;
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		refresh();
		break;
	default:
		break;
	}
}

// ---- vertical canvas ------------------------------------------------------------------------

void TransitionsDock::onVStudioToggled(bool on)
{
	if (updating_)
		return;
	vertical::setStudioMode(on);
	refresh();
}

void TransitionsDock::onVSettingsChanged()
{
	if (updating_)
		return;
	TransitionSettings ts;
	ts.type = kTypes[vType_->currentIndex()];
	ts.durationMs = vDuration_->value();
	vertical::setTransition(ts);
}

void TransitionsDock::onVTransition()
{
	VerticalEngine::instance().transitionToProgram();
}

void TransitionsDock::onVQuick(int kind)
{
	VerticalEngine::instance().transitionToProgram(kTypes[kind]);
}

} // namespace amadeus
