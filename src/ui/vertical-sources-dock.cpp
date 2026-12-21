#include "vertical-sources-dock.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <QAbstractItemView>
#include <QHBoxLayout>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>

#include "ui/vertical-dialogs.hpp"
#include "ui/icons.hpp"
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
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	list_ = new QListWidget(this);
	list_->setDragDropMode(QAbstractItemView::InternalMove);
	list_->setDefaultDropAction(Qt::MoveAction);
	list_->setSelectionMode(QAbstractItemView::SingleSelection);
	list_->setMinimumHeight(24);
	root->addWidget(list_, 1);

	// One toolbar anchored to the bottom of the dock (like OBS' own Sources dock).
	auto *bar = new QWidget(this);
	bar->setFixedHeight(30);
	auto *row = new QHBoxLayout(bar);
	row->setContentsMargins(4, 2, 4, 2);
	row->setSpacing(2);

	add_ = new QToolButton(this);
	ui::styleIconButton(add_, ui::Icon::Plus, tx("Sources.Add"));
	add_->setPopupMode(QToolButton::InstantPopup);
	add_->setMenu(new QMenu(add_));
	connect(add_->menu(), &QMenu::aboutToShow, this, &VerticalSourcesDock::fillAddMenu);
	remove_ = new QPushButton(this);
	ui::styleIconButton(remove_, ui::Icon::Minus, tx("Sources.Remove"));
	properties_ = new QPushButton(this);
	ui::styleIconButton(properties_, ui::Icon::Gear, tx("Sources.Properties"));
	filters_ = new QPushButton(this);
	ui::styleIconButton(filters_, ui::Icon::Filter, tx("Sources.Filters"));
	lock_ = new QPushButton(this);
	ui::styleIconButton(lock_, ui::Icon::Lock, tx("Sources.Lock"));
	transform_ = new QPushButton(this);
	ui::styleIconButton(transform_, ui::Icon::Transform, tx("Sources.Transform"));

	arrange_ = new QToolButton(this);
	ui::styleIconButton(arrange_, ui::Icon::Arrange, tx("Sources.Arrange"));
	arrange_->setPopupMode(QToolButton::InstantPopup);
	auto *menu = new QMenu(arrange_);
	const char *keys[] = {"Sources.Fit", "Sources.Fill", "Sources.Stretch", "Sources.Center"};
	for (int i = 0; i < 4; ++i)
		connect(menu->addAction(tx(keys[i])), &QAction::triggered, this, [this, i] { onArrange(i); });
	menu->addSeparator();
	connect(menu->addAction(tx("Sources.Top")), &QAction::triggered, this, [this] { onMove(2); });
	connect(menu->addAction(tx("Sources.Bottom")), &QAction::triggered, this, [this] { onMove(3); });
	arrange_->setMenu(menu);

	up_ = new QPushButton(this);
	ui::styleIconButton(up_, ui::Icon::Up, tx("Sources.Up"));
	down_ = new QPushButton(this);
	ui::styleIconButton(down_, ui::Icon::Down, tx("Sources.Down"));
	// Kept (hidden) so the enable/disable bookkeeping stays uniform; the actions live in the arrange menu.
	top_ = new QPushButton(this);
	bottom_ = new QPushButton(this);
	top_->hide();
	bottom_->hide();

	for (QWidget *w : {static_cast<QWidget *>(add_), static_cast<QWidget *>(remove_), static_cast<QWidget *>(properties_),
			   static_cast<QWidget *>(filters_), static_cast<QWidget *>(lock_), static_cast<QWidget *>(transform_),
			   static_cast<QWidget *>(arrange_), static_cast<QWidget *>(up_), static_cast<QWidget *>(down_)})
		row->addWidget(w);
	row->addStretch(1);

	// Build stamp: lets the user confirm which build of the plugin OBS actually loaded.
	auto *buildLabel = new QLabel(QStringLiteral(AMADEUS_BUILD_TAG), this);
	buildLabel->setToolTip(QStringLiteral("Amadeus build " AMADEUS_BUILD_TAG));
	buildLabel->setEnabled(false);
	row->addWidget(buildLabel);
	root->addWidget(bar);

	connect(list_, &QListWidget::currentRowChanged, this, &VerticalSourcesDock::onRowChanged);
	connect(list_, &QListWidget::itemChanged, this, &VerticalSourcesDock::onItemChanged);
	connect(list_->model(), &QAbstractItemModel::rowsMoved, this, &VerticalSourcesDock::onRowsMoved);
	connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { onTransform(); });
	connect(remove_, &QPushButton::clicked, this, &VerticalSourcesDock::onRemove);
	connect(up_, &QPushButton::clicked, this, [this] { onMove(0); });
	connect(down_, &QPushButton::clicked, this, [this] { onMove(1); });
	connect(top_, &QPushButton::clicked, this, [this] { onMove(2); });
	connect(bottom_, &QPushButton::clicked, this, [this] { onMove(3); });
	connect(properties_, &QPushButton::clicked, this, &VerticalSourcesDock::onProperties);
	connect(filters_, &QPushButton::clicked, this, &VerticalSourcesDock::onFilters);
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

	// "New source": every video input type OBS offers (browser, image, text, window capture, ...),
	// same list as OBS' own Sources dock. The source is created, added to this vertical scene and
	// its Properties window opens.
	{
		struct Type {
			std::string id;
			QString name;
		};
		std::vector<Type> types;
		const char *id = nullptr, *unversioned = nullptr;
		for (size_t i = 0; obs_enum_input_types2(i, &id, &unversioned); ++i) {
			const uint32_t flags = obs_get_source_output_flags(id);
			if (!(flags & OBS_SOURCE_VIDEO) || (flags & OBS_SOURCE_CAP_DISABLED) || (flags & OBS_SOURCE_DEPRECATED))
				continue;
			const char *display = obs_source_get_display_name(id);
			types.push_back({id, QString::fromUtf8(display ? display : id)});
		}
		std::sort(types.begin(), types.end(), [](const Type &a, const Type &b) { return a.name.localeAwareCompare(b.name) < 0; });
		QMenu *newMenu = menu->addMenu(tx("Sources.New"));
		for (const Type &t : types) {
			const std::string tid = t.id;
			const QString tname = t.name;
			connect(newMenu->addAction(t.name), &QAction::triggered, this, [this, tid, tname] { createSource(tid, tname); });
		}
		if (types.empty())
			newMenu->setEnabled(false);
		menu->addSeparator();
	}

	const std::string scene = VerticalEngine::instance().activeSceneId();
	auto add = [&](QMenu *m, const std::string &name) {
		connect(m->addAction(QString::fromStdString(name)), &QAction::triggered, this,
			[scene, name] { VerticalEngine::instance().addItem(scene, name); });
	};
	if (!names.sources.empty()) {
		QMenu *existing = menu->addMenu(tx("Sources.Existing"));
		for (const auto &s : names.sources)
			add(existing, s);
	}
	if (!names.scenes.empty()) {
		QMenu *sub = menu->addMenu(tx("Sources.Scenes"));
		for (const auto &s : names.scenes)
			add(sub, s);
	}
}

// Unique OBS source name: "Browser", "Browser 2", ...
static std::string uniqueSourceName(const std::string &base)
{
	std::string name = base;
	for (int n = 2;; ++n) {
		obs_source_t *existing = obs_get_source_by_name(name.c_str());
		if (!existing)
			return name;
		obs_source_release(existing);
		name = base + " " + std::to_string(n);
	}
}

void VerticalSourcesDock::createSource(const std::string &typeId, const QString &displayName)
{
	VerticalEngine &eng = VerticalEngine::instance();
	const std::string scene = eng.activeSceneId();
	if (scene.empty())
		return;

	bool ok = false;
	const QString entered = QInputDialog::getText(this, displayName, tx("Sources.NewName"), QLineEdit::Normal,
						      QString::fromStdString(uniqueSourceName(displayName.toStdString())), &ok)
					.trimmed();
	if (!ok || entered.isEmpty())
		return;
	std::string name = entered.toStdString();
	if (obs_source_t *dup = obs_get_source_by_name(name.c_str())) {
		obs_source_release(dup);
		name = uniqueSourceName(name); // never hijack an existing source
	}

	obs_source_t *src = obs_source_create(typeId.c_str(), name.c_str(), nullptr, nullptr);
	if (!src)
		return;
	eng.addItem(scene, name);
	obs_frontend_open_source_properties(src); // OBS' own window: URL, size, file, text, ...
	obs_source_release(src);
}

void VerticalSourcesDock::onProperties()
{
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	const auto info = VerticalEngine::instance().item(VerticalEngine::instance().activeSceneId(), static_cast<size_t>(idx));
	if (!info || info->missing)
		return;
	if (obs_source_t *src = obs_get_source_by_name(info->cfg.source.c_str())) {
		obs_frontend_open_source_properties(src);
		obs_source_release(src);
	}
}

void VerticalSourcesDock::onFilters()
{
	const int idx = selectedIndex();
	if (idx < 0)
		return;
	const auto info = VerticalEngine::instance().item(VerticalEngine::instance().activeSceneId(), static_cast<size_t>(idx));
	if (!info || info->missing)
		return;
	if (obs_source_t *src = obs_get_source_by_name(info->cfg.source.c_str())) {
		obs_frontend_open_source_filters(src);
		obs_source_release(src);
	}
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
