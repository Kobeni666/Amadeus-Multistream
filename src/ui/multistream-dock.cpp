#include "multistream-dock.hpp"

#include <algorithm>
#include <utility>

#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <obs-module.h>

#include "config/config-manager.hpp"
#include "multistream/output-manager.hpp"
#include "ui/target-dialog.hpp"
#include "ui/target-row.hpp"

namespace amadeus {

namespace {

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

// Dark theme in the spirit of OBS (Yami) / Aitum. Scoped by object names so nothing leaks
// into the rest of the OBS interface.
const char *kStyle = R"(
#amadeusDock { background: #1f2024; }
#amadeusDock QScrollArea { background: transparent; border: none; }
#amadeusDock #rowsHost { background: transparent; }
#amadeusDock QLabel { background: transparent; }
#amadeusDock #summary { color: #8d8f99; font-size: 11px; }
#amadeusDock #emptyLabel { color: #6f717b; padding: 24px 12px; }

#amadeusDock QFrame#targetRow {
  background: #2a2b30; border: 1px solid #383940; border-radius: 8px;
}
#amadeusDock QFrame#targetRow:hover { border-color: #4d4e58; }
#amadeusDock QLabel#rowName { color: #f2f2f4; font-weight: 600; font-size: 13px; }
#amadeusDock QLabel#rowSub { color: #8d8f99; font-size: 11px; }
#amadeusDock QLabel#rowStatus { color: #d2d3d9; font-weight: 600; }
#amadeusDock QLabel#rowStats { color: #8d8f99; font-size: 11px; }

#amadeusDock QPushButton#toggleButton, #amadeusDock QPushButton#primaryButton {
  background: #2e7d4f; color: #ffffff; border: 1px solid #3a9962;
  border-radius: 6px; padding: 5px 10px; font-weight: 600;
}
#amadeusDock QPushButton#toggleButton:hover, #amadeusDock QPushButton#primaryButton:hover { background: #37935d; }
#amadeusDock QPushButton#toggleButton:checked, #amadeusDock QPushButton#primaryButton:checked {
  background: #b8343d; border-color: #d04852;
}
#amadeusDock QPushButton#toggleButton:checked:hover, #amadeusDock QPushButton#primaryButton:checked:hover { background: #cc3f49; }
#amadeusDock QPushButton:disabled { background: #3a3b42; color: #7c7e88; border-color: #45464e; }

#amadeusDock QPushButton#addButton {
  background: #34353c; color: #e6e6ea; border: 1px solid #4a4b54; border-radius: 6px; padding: 5px 12px;
}
#amadeusDock QPushButton#addButton:hover { background: #3e3f47; }

#amadeusDock QToolButton#menuButton {
  background: transparent; color: #aeb0b9; border: none; border-radius: 6px;
  padding: 4px 6px; font-size: 16px;
}
#amadeusDock QToolButton#menuButton:hover { background: #3a3b42; color: #ffffff; }
#amadeusDock QToolButton#menuButton::menu-indicator { image: none; }

#amadeusDock QScrollBar:vertical { background: transparent; width: 8px; margin: 0; }
#amadeusDock QScrollBar::handle:vertical { background: #44454d; border-radius: 4px; min-height: 24px; }
#amadeusDock QScrollBar::add-line:vertical, #amadeusDock QScrollBar::sub-line:vertical { height: 0; }
)";

} // namespace

MultistreamDock::MultistreamDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(kStyle));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(8, 8, 8, 8);
	root->setSpacing(8);

	// ---- header: summary + start/stop all + add
	auto *header = new QHBoxLayout();
	header->setSpacing(6);
	summary_ = new QLabel(this);
	summary_->setObjectName(QStringLiteral("summary"));
	toggleAll_ = new QPushButton(T("Dock.StartAll"), this);
	toggleAll_->setObjectName(QStringLiteral("primaryButton"));
	toggleAll_->setCheckable(true);
	add_ = new QPushButton(T("Dock.Add"), this);
	add_->setObjectName(QStringLiteral("addButton"));
	header->addWidget(summary_, 1);
	header->addWidget(add_);
	header->addWidget(toggleAll_);
	root->addLayout(header);

	// ---- rows
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *host = new QWidget(scroll);
	host->setObjectName(QStringLiteral("rowsHost"));
	rowsLayout_ = new QVBoxLayout(host);
	rowsLayout_->setContentsMargins(0, 0, 0, 0);
	rowsLayout_->setSpacing(6);
	empty_ = new QLabel(T("Dock.Empty"), host);
	empty_->setObjectName(QStringLiteral("emptyLabel"));
	empty_->setAlignment(Qt::AlignCenter);
	empty_->setWordWrap(true);
	rowsLayout_->addWidget(empty_);
	rowsLayout_->addStretch(1);
	scroll->setWidget(host);
	root->addWidget(scroll, 1);

	connect(add_, &QPushButton::clicked, this, &MultistreamDock::onAddClicked);
	connect(toggleAll_, &QPushButton::clicked, this, &MultistreamDock::onToggleAll);

	// Status updates come from the OutputManager worker thread: hop to the UI thread.
	OutputManager::instance().setChangeCallback([this]() {
		QMetaObject::invokeMethod(this, &MultistreamDock::refreshStatus, Qt::QueuedConnection);
	});

	reload();
}

MultistreamDock::~MultistreamDock()
{
	// Blocks until a callback that is currently running has finished.
	OutputManager::instance().setChangeCallback({});
}

const StreamTarget *MultistreamDock::findTarget(const QString &id) const
{
	const std::string sid = id.toStdString();
	for (const auto &t : targets_)
		if (t.id == sid)
			return &t;
	return nullptr;
}

void MultistreamDock::reload()
{
	const Settings settings = ConfigManager::instance().snapshot();
	const Profile *profile = settings.activeProfile();
	targets_ = profile ? profile->targets : std::vector<StreamTarget>{};

	OutputManager::instance().syncTargets(targets_);
	rebuildRows();
	refreshStatus();
}

void MultistreamDock::rebuildRows()
{
	for (TargetRow *row : rows_) {
		rowsLayout_->removeWidget(row);
		row->deleteLater();
	}
	rows_.clear();

	// Rows go before the trailing stretch.
	int insertAt = 1; // after the "empty" label
	for (const auto &t : targets_) {
		auto *row = new TargetRow(t, rowsLayout_->parentWidget());
		connect(row, &TargetRow::toggleRequested, this, &MultistreamDock::onRowToggle);
		connect(row, &TargetRow::editRequested, this, &MultistreamDock::onRowEdit);
		connect(row, &TargetRow::removeRequested, this, &MultistreamDock::onRowRemove);
		connect(row, &TargetRow::autoStartChanged, this, &MultistreamDock::onRowAutoStart);
		rowsLayout_->insertWidget(insertAt++, row);
		rows_.push_back(row);
	}
	empty_->setVisible(targets_.empty());
}

void MultistreamDock::refreshStatus()
{
	const std::vector<TargetStatus> statuses = OutputManager::instance().statuses();

	int live = 0;
	int reconnecting = 0;
	for (const auto &s : statuses) {
		if (s.state == TargetState::Live)
			++live;
		else if (s.state == TargetState::Reconnecting)
			++reconnecting;
		for (TargetRow *row : rows_)
			if (row->targetId().toStdString() == s.id)
				row->setStatus(s);
	}

	summary_->setText(T("Dock.Summary").arg(live).arg(reconnecting).arg(static_cast<int>(statuses.size())));

	const bool anyRunning = OutputManager::instance().anyWanted();
	toggleAll_->setChecked(anyRunning);
	toggleAll_->setText(anyRunning ? T("Dock.StopAll") : T("Dock.StartAll"));
	toggleAll_->setEnabled(!targets_.empty());
}

// ---- actions ----------------------------------------------------------------------------

void MultistreamDock::onAddClicked()
{
	TargetDialog dialog(this);
	if (dialog.exec() != QDialog::Accepted)
		return;

	StreamTarget target = dialog.result();
	target.id = ConfigManager::newId();
	ConfigManager::instance().update([&](Settings &s) {
		if (Profile *p = s.activeProfile())
			p->targets.push_back(std::move(target));
	});
	reload();
}

void MultistreamDock::onToggleAll()
{
	// The button already flipped; decide from the real state instead.
	if (OutputManager::instance().anyWanted()) {
		OutputManager::instance().stopAll();
		return;
	}

	for (const auto &t : targets_) {
		if (!isValidServerUrl(t.server)) {
			QMessageBox::warning(this, T("Dock.Title"),
					     T("Dock.Error.Server").arg(QString::fromStdString(t.name)));
			refreshStatus();
			return;
		}
	}
	OutputManager::instance().startAll();
}

void MultistreamDock::onRowToggle(const QString &id, bool start)
{
	if (!start) {
		OutputManager::instance().stop(id.toStdString());
		return;
	}

	const StreamTarget *t = findTarget(id);
	if (t && !isValidServerUrl(t->server)) {
		QMessageBox::warning(this, T("Dock.Title"), T("Dock.Error.Server").arg(QString::fromStdString(t->name)));
		refreshStatus();
		return;
	}
	OutputManager::instance().start(id.toStdString());
}

void MultistreamDock::onRowEdit(const QString &id)
{
	const StreamTarget *current = findTarget(id);
	if (!current)
		return;

	TargetDialog dialog(this, current);
	if (dialog.exec() != QDialog::Accepted)
		return;

	StreamTarget updated = dialog.result();
	updated.id = id.toStdString();
	ConfigManager::instance().update([&](Settings &s) {
		Profile *p = s.activeProfile();
		if (!p)
			return;
		for (auto &t : p->targets)
			if (t.id == updated.id)
				t = updated;
	});
	reload(); // running targets whose parameters changed are restarted by the OutputManager
}

void MultistreamDock::onRowRemove(const QString &id)
{
	const StreamTarget *t = findTarget(id);
	if (!t)
		return;

	const auto answer = QMessageBox::question(this, T("Dock.Title"),
						  T("Dock.Confirm.Remove").arg(QString::fromStdString(t->name)));
	if (answer != QMessageBox::Yes)
		return;

	const std::string sid = id.toStdString();
	ConfigManager::instance().update([&](Settings &s) {
		if (Profile *p = s.activeProfile()) {
			auto &list = p->targets;
			list.erase(std::remove_if(list.begin(), list.end(), [&](const StreamTarget &x) { return x.id == sid; }),
				   list.end());
		}
	});
	reload();
}

void MultistreamDock::onRowAutoStart(const QString &id, bool enabled)
{
	const std::string sid = id.toStdString();
	ConfigManager::instance().update([&](Settings &s) {
		Profile *p = s.activeProfile();
		if (!p)
			return;
		for (auto &t : p->targets)
			if (t.id == sid)
				t.enabled = enabled;
	});

	const Settings settings = ConfigManager::instance().snapshot();
	if (const Profile *p = settings.activeProfile())
		targets_ = p->targets;
	OutputManager::instance().syncTargets(targets_);
}

} // namespace amadeus
