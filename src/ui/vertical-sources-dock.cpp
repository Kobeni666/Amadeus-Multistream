#include "vertical-sources-dock.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <QAbstractItemView>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <obs.h>

#include "ui/vertical-dialogs.hpp"
#include "ui/vertical-ui-common.hpp"
#include "vertical/vertical-engine.hpp"

namespace amadeus {

using ui::tx;

namespace {

struct Names {
	std::vector<std::string> sources;
	std::vector<std::string> scenes;
};

bool enumSource(void *param, obs_source_t *src)
{
	auto *n = static_cast<Names *>(param);
	if (!(obs_source_get_output_flags(src) & OBS_SOURCE_VIDEO))
		return true;
	if (obs_source_is_group(src))
		return true;
	if (const char *name = obs_source_get_name(src))
		n->sources.emplace_back(name);
	return true;
}

bool enumScene(void *param, obs_source_t *src)
{
	auto *n = static_cast<Names *>(param);
	if (const char *name = obs_source_get_name(src))
		n->scenes.emplace_back(name);
	return true;
}

} // namespace

VerticalSourcesDock::VerticalSourcesDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("amadeusDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(QString::fromUtf8(ui::kVerticalStyle));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(8, 8, 8, 8);
	root->setSpacing(8);

	list_ = new QListWidget(this);
	list_->setDragDropMode(QAbstractItemView::InternalMove);
	list_->setDefaultDropAction(Qt::MoveAction);
	list_->setSelectionMode(QAbstractItemView::SingleSelection);
	root->addWidget(list_, 1);

	auto *row1 = new QHBoxLayout();
	add_ = new QToolButton(this);
	add_->setText(tx("Sources.Add"));
	add_->setPopupMode(QToolButton::InstantPopup);
	add_->setMenu(new QMenu(add_));
	connect(add_->menu(), &QMenu::aboutToShow, this, &VerticalSourcesDock::fillAddMenu);
	remove_ = new QPushButton(tx("Sources.Remove"), this);
	up_ = new QPushButton(QStringLiteral("\u25B2"), this);
	down_ = new QPushButton(QStringLiteral("\u25BC"), this);
	top_ = new QPushButton(QStringLiteral("\u2912"), this);
	bottom_ = new QPushButton(QStringLiteral("\u2913"), this);
	up_->setToolTip(tx("Sources.Up"));
	down_->setToolTip(tx("Sources.Down"));
	top_->setToolTip(tx("Sources.Top"));
	bottom_->setToolTip(tx("Sources.Bottom"));
	for (QWidget *w : {static_cast<QWidget *>(add_), static_cast<QWidget *>(remove_)})
		row1->addWidget(w);
	row1->addStretch(1);
	for (QWidget *w : {static_cast<QWidget *>(up_), static_cast<QWidget *>(down_), static_cast<QWidget *>(top_),
			   static_cast<QWidget *>(bottom_)})
		row1->addWidget(w);
	root->addLayout(row1);

	auto *row2 = new QHBoxLayout();
	lock_ = new QPushButton(tx("Sources.Lock"), this);
	transform_ = new QPushButton(tx("Sources.Transform"), this);
	arrange_ = new QToolButton(this);
	arrange_->setText(tx("Sources.Arrange"));
	arrange_->setPopupMode(QToolButton::InstantPopup);
	auto *menu = new QMenu(arrange_);
	const char *keys[] = {"Sources.Fit", "Sources.Fill", "Sources.Stretch", "Sources.Center"};
	for (int i = 0; i < 4; ++i)
		connect(menu->addAction(tx(keys[i])), &QAction::triggered, this, [this, i] { onArrange(i); });
	arrange_->setMenu(menu);
	row2->addWidget(lock_);
	row2->addWidget(transform_);
	row2->addWidget(arrange_);
	row2->addStretch(1);
	root->addLayout(row2);

	connect(list_, &QListWidget::currentRowChanged, this, &VerticalSourcesDock::onRowChanged);
	connect(list_, &QListWidget::itemChanged, this, &VerticalSourcesDock::onItemChanged);
	connect(list_->model(), &QAbstractItemModel::rowsMoved, this, &VerticalSourcesDock::onRowsMoved);
	connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { onTransform(); });
	connect(remove_, &QPushButton::clicked, this, &VerticalSourcesDock::onRemove);
	connect(up_, &QPushButton::clicked, this, [this] { onMove(0); });
	connect(down_, &QPushButton::clicked, this, [this] { onMove(1); });
	connect(top_, &QPushButton::clicked, this, [this] { onMove(2); });
	connect(bottom_, &QPushButton::clicked, this, [this] { onMove(3); });
	connect(lock_, &QPushButton::clicked, this, &VerticalSourcesDock::onLock);
	connect(transform_, &QPushButton::clicked, this, &VerticalSourcesDock::onTransform);

	listener_ = VerticalEngine::instance().addListener([this](EngineEvent ev) {
		switch (ev) {
		case EngineEvent::Items:
		case EngineEvent::ActiveScene:
		case EngineEvent::Scenes:
			rebuild();
			break;
		case EngineEvent::Selection:
			syncSelection();
			break;
		default:
			break;
		}
	});
	rebuild();
}

VerticalSourcesDock::~VerticalSourcesDock()
{
	VerticalEngine::instance().removeListener(listener_);
}

int VerticalSourcesDock::rowToIndex(int row) const
{
	return row < 0 ? -1 : list_->count() - 1 - row; // list is top-first, the engine bottom-first
}

int VerticalSourcesDock::selectedIndex() const
{
	return rowToIndex(list_->currentRow());
}

void VerticalSourcesDock::rebuild()
{
	if (updating_)
		return;
	updating_ = true;
	list_->clear();

	VerticalEngine &eng = VerticalEngine::instance();
	const std::string scene = eng.activeSceneId();
	const size_t n = eng.itemCount(scene);
	for (size_t k = n; k-- > 0;) { // top first
		const auto info = eng.item(scene, k);
		if (!info)
			continue;
		QString label = QString::fromStdString(info->cfg.source);
		if (info->missing)
			label += tx("Sources.Missing");
		if (info->cfg.locked)
			label = QStringLiteral("\U0001F512 ") + label;
		auto *item = new QListWidgetItem(label, list_);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
		item->setCheckState(info->cfg.visible ? Qt::Checked : Qt::Unchecked);
		item->setData(Qt::UserRole, static_cast<int>(k)); // engine index at build time
	}
	const int sel = eng.selected();
	if (sel >= 0 && static_cast<size_t>(sel) < n)
		list_->setCurrentRow(static_cast<int>(n) - 1 - sel);
	updating_ = false;

	const bool has = scene.empty() == false;
	add_->setEnabled(has);
	const bool any = list_->currentRow() >= 0;
	for (QPushButton *b : {remove_, up_, down_, top_, bottom_, lock_, transform_})
		b->setEnabled(any);
	arrange_->setEnabled(any);
}

void VerticalSourcesDock::syncSelection()
{
	if (updating_)
		return;
	updating_ = true;
	const int sel = VerticalEngine::instance().selected();
	list_->setCurrentRow(sel < 0 ? -1 : list_->count() - 1 - sel);
	updating_ = false;
	const bool any = list_->currentRow() >= 0;
	for (QPushButton *b : {remove_, up_, down_, top_, bottom_, lock_, transform_})
		b->setEnabled(any);
	arrange_->setEnabled(any);
}

void VerticalSourcesDock::onRowChanged(int row)
{
	if (updating_)
		return;
	VerticalEngine::instance().select(rowToIndex(row));
	const bool any = row >= 0;
	for (QPushButton *b : {remove_, up_, down_, top_, bottom_, lock_, transform_})
		b->setEnabled(any);
	arrange_->setEnabled(any);
}

void VerticalSourcesDock::onItemChanged(QListWidgetItem *item)
{
	if (updating_)
		return;
	const int row = list_->row(item);
	VerticalEngine &eng = VerticalEngine::instance();
	eng.setItemVisible(eng.activeSceneId(), static_cast<size_t>(rowToIndex(row)),
			   item->checkState() == Qt::Checked);
}

void VerticalSourcesDock::onRowsMoved()
{
	if (updating_)
		return;
	// Drag and drop reordered the rows: replay that order on the engine. Each row remembers
	// the engine index it had when the list was built.
	VerticalEngine &eng = VerticalEngine::instance();
	const std::string scene = eng.activeSceneId();
	const int n = list_->count();
	std::vector<int> current(static_cast<size_t>(n)); // current[engineIndex] = original index
	for (int i = 0; i < n; ++i)
		current[static_cast<size_t>(i)] = i;

	updating_ = true; // one rebuild at the end
	for (int target = 0; target < n; ++target) {
		const int want = list_->item(n - 1 - target)->data(Qt::UserRole).toInt();
		const auto it = std::find(current.begin(), current.end(), want);
		if (it == current.end())
			continue;
		const int from = static_cast<int>(it - current.begin());
		if (from == target)
			continue;
		eng.moveItem(scene, static_cast<size_t>(from), static_cast<size_t>(target));
		current.erase(current.begin() + from);
		current.insert(current.begin() + target, want);
	}
	updating_ = false;
	QMetaObject::invokeMethod(this, "rebuild", Qt::QueuedConnection); // not inside the model signal
}

void VerticalSourcesDock::fillAddMenu()
{
	QMenu *menu = add_->menu();
	menu->clear();

	Names names;
	obs_enum_sources(enumSource, &names);
	obs_enum_scenes(enumScene, &names);
	std::sort(names.sources.begin(), names.sources.end());
	std::sort(names.scenes.begin(), names.scenes.end());

	const std::string scene = VerticalEngine::instance().activeSceneId();
	auto add = [&](QMenu *m, const std::string &name) {
		connect(m->addAction(QString::fromStdString(name)), &QAction::triggered, this,
			[scene, name] { VerticalEngine::instance().addItem(scene, name); });
	};
	for (const auto &s : names.sources)
		add(menu, s);
	if (!names.scenes.empty()) {
		if (!names.sources.empty())
			menu->addSeparator();
		QMenu *sub = menu->addMenu(tx("Sources.Scenes"));
		for (const auto &s : names.scenes)
			add(sub, s);
	}
	if (menu->isEmpty())
		menu->addAction(tx("Sources.NoneAvailable"))->setEnabled(false);
}

void VerticalSourcesDock::onRemove()
{
	const int idx = selectedIndex();
	if (idx >= 0)
		VerticalEngine::instance().removeItem(VerticalEngine::instance().activeSceneId(), static_cast<size_t>(idx));
}

void VerticalSourcesDock::onMove(int where)
{
	VerticalEngine &eng = VerticalEngine::instance();
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	const int last = list_->count() - 1;
	int to = idx;
	switch (where) {
	case 0:
		to = std::min(idx + 1, last); // "up" = towards the top of the stack
		break;
	case 1:
		to = std::max(idx - 1, 0);
		break;
	case 2:
		to = last;
		break;
	case 3:
		to = 0;
		break;
	}
	eng.moveItem(eng.activeSceneId(), static_cast<size_t>(idx), static_cast<size_t>(to));
}

void VerticalSourcesDock::onLock()
{
	VerticalEngine &eng = VerticalEngine::instance();
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	const auto info = eng.item(eng.activeSceneId(), static_cast<size_t>(idx));
	if (info)
		eng.setItemLocked(eng.activeSceneId(), static_cast<size_t>(idx), !info->cfg.locked);
}

void VerticalSourcesDock::onTransform()
{
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	TransformDialog dlg(VerticalEngine::instance().activeSceneId(), static_cast<size_t>(idx), this);
	dlg.exec();
}

void VerticalSourcesDock::onArrange(int mode)
{
	VerticalEngine &eng = VerticalEngine::instance();
	const std::string scene = eng.activeSceneId();
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	const auto info = eng.item(scene, static_cast<size_t>(idx));
	if (!info || info->missing || info->srcW <= 0 || info->srcH <= 0)
		return;

	geom::ItemGeom g;
	g.x = info->cfg.x;
	g.y = info->cfg.y;
	g.scaleX = info->cfg.scaleX;
	g.scaleY = info->cfg.scaleY;
	g.cropL = info->cfg.cropLeft;
	g.cropT = info->cfg.cropTop;
	g.cropR = info->cfg.cropRight;
	g.cropB = info->cfg.cropBottom;
	g.srcW = info->srcW;
	g.srcH = info->srcH;

	const float W = static_cast<float>(eng.width()), H = static_cast<float>(eng.height());
	switch (mode) {
	case 0:
		g = geom::fit(g, W, H);
		break;
	case 1:
		g = geom::fill(g, W, H);
		break;
	case 2:
		g = geom::stretch(g, W, H);
		break;
	default:
		g = geom::center(g, W, H);
		break;
	}
	eng.setItemGeom(scene, static_cast<size_t>(idx), g);
}

} // namespace amadeus
