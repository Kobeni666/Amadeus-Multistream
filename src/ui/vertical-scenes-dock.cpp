#include "vertical-scenes-dock.hpp"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QLineEdit>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include "ui/vertical-dialogs.hpp"
#include "ui/icons.hpp"
#include "ui/vertical-ui-common.hpp"
#include "vertical/vertical-engine.hpp"

namespace amadeus {

using ui::tx;

VerticalScenesDock::VerticalScenesDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	list_ = new QListWidget(this);
	list_->setMinimumHeight(24);
	root->addWidget(list_, 1);

	links_ = new QLabel(this);
	links_->setObjectName(QStringLiteral("hint"));
	links_->setWordWrap(true);
	links_->setContentsMargins(6, 2, 6, 2);
	root->addWidget(links_);

	// Toolbar anchored to the bottom of the dock (like OBS' own Scenes/Sources docks).
	auto *bar = new QWidget(this);
	bar->setFixedHeight(30);
	auto *row = new QHBoxLayout(bar);
	row->setContentsMargins(4, 2, 4, 2);
	row->setSpacing(2);
	add_ = new QPushButton(this);
	remove_ = new QPushButton(this);
	rename_ = new QPushButton(this);
	link_ = new QPushButton(this);
	ui::styleIconButton(add_, ui::Icon::Plus, tx("Scenes.Add"));
	ui::styleIconButton(remove_, ui::Icon::Minus, tx("Scenes.Remove"));
	ui::styleIconButton(rename_, ui::Icon::Pencil, tx("Scenes.Rename"));
	ui::styleIconButton(link_, ui::Icon::Link, tx("Scenes.Link"));
	row->addWidget(add_);
	row->addWidget(remove_);
	row->addWidget(rename_);
	row->addWidget(link_);
	row->addStretch(1);
	root->addWidget(bar);

	connect(add_, &QPushButton::clicked, this, &VerticalScenesDock::onAdd);
	connect(remove_, &QPushButton::clicked, this, &VerticalScenesDock::onRemove);
	connect(rename_, &QPushButton::clicked, this, &VerticalScenesDock::onRename);
	connect(link_, &QPushButton::clicked, this, &VerticalScenesDock::onLink);
	connect(list_, &QListWidget::currentRowChanged, this, &VerticalScenesDock::onCurrentRowChanged);
	connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { onRename(); });

	listener_ = VerticalEngine::instance().addListener([this](EngineEvent ev) {
		if (ev == EngineEvent::Scenes || ev == EngineEvent::ActiveScene)
			rebuild();
	});
	rebuild();
}

VerticalScenesDock::~VerticalScenesDock()
{
	VerticalEngine::instance().removeListener(listener_);
}

std::string VerticalScenesDock::currentId() const
{
	const QListWidgetItem *it = list_->currentItem();
	return it ? it->data(Qt::UserRole).toString().toStdString() : std::string();
}

void VerticalScenesDock::rebuild()
{
	updating_ = true;
	list_->clear();
	const VerticalEngine &eng = VerticalEngine::instance();
	const std::string active = eng.activeSceneId();
	int activeRow = -1;
	for (const auto &s : eng.scenes()) {
		QString label = QString::fromStdString(s.name);
		if (!s.linkedScenes.empty())
			label += QStringLiteral("   \u2192 ") + QString::number(s.linkedScenes.size());
		auto *item = new QListWidgetItem(label, list_);
		item->setData(Qt::UserRole, QString::fromStdString(s.id));
		if (s.id == active)
			activeRow = list_->count() - 1;
	}
	if (activeRow >= 0)
		list_->setCurrentRow(activeRow);
	updating_ = false;
	updateButtons();
}

void VerticalScenesDock::updateButtons()
{
	const std::string id = currentId();
	const bool has = !id.empty();
	remove_->setEnabled(has);
	rename_->setEnabled(has);
	link_->setEnabled(has);

	QString text = tx("Scenes.NoLinks");
	for (const auto &s : VerticalEngine::instance().scenes()) {
		if (s.id != id || s.linkedScenes.empty())
			continue;
		QStringList names;
		for (const auto &n : s.linkedScenes)
			names << QString::fromStdString(n);
		text = tx("Scenes.LinkedTo").arg(names.join(QStringLiteral(", ")));
	}
	links_->setText(has ? text : QString());
}

void VerticalScenesDock::onCurrentRowChanged(int)
{
	if (updating_)
		return;
	const std::string id = currentId();
	if (!id.empty())
		VerticalEngine::instance().setActiveScene(id);
	updateButtons();
}

void VerticalScenesDock::onAdd()
{
	bool ok = false;
	const QString def = tx("Scenes.DefaultName").arg(VerticalEngine::instance().sceneCount() + 1);
	const QString name = QInputDialog::getText(this, tx("Scenes.Add"), tx("Scenes.NamePrompt"), QLineEdit::Normal, def, &ok)
				     .trimmed();
	if (!ok || name.isEmpty())
		return;
	const std::string id = VerticalEngine::instance().addScene(name.toStdString());
	if (!id.empty())
		VerticalEngine::instance().setActiveScene(id);
}

void VerticalScenesDock::onRemove()
{
	const std::string id = currentId();
	if (id.empty())
		return;
	const QString name = list_->currentItem()->text();
	if (QMessageBox::question(this, tx("Scenes.Remove"), tx("Scenes.ConfirmRemove").arg(name)) != QMessageBox::Yes)
		return;
	VerticalEngine::instance().removeScene(id);
}

void VerticalScenesDock::onRename()
{
	const std::string id = currentId();
	if (id.empty())
		return;
	std::string current;
	for (const auto &s : VerticalEngine::instance().scenes())
		if (s.id == id)
			current = s.name;
	bool ok = false;
	const QString name = QInputDialog::getText(this, tx("Scenes.Rename"), tx("Scenes.NamePrompt"), QLineEdit::Normal,
						   QString::fromStdString(current), &ok)
				     .trimmed();
	if (ok && !name.isEmpty())
		VerticalEngine::instance().renameScene(id, name.toStdString());
}

void VerticalScenesDock::onLink()
{
	const std::string id = currentId();
	if (id.empty())
		return;
	VerticalScene scene;
	for (const auto &s : VerticalEngine::instance().scenes())
		if (s.id == id)
			scene = s;

	LinkedScenesDialog dlg(QString::fromStdString(scene.name), scene.linkedScenes, this);
	if (dlg.exec() != QDialog::Accepted)
		return;
	VerticalEngine::instance().setLinkedScenes(id, dlg.selected());
}

} // namespace amadeus
