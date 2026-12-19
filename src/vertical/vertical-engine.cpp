#include "vertical-engine.hpp"

#include <algorithm>
#include <cstdio>
#include <random>

#include <callback/calldata.h>
#include <callback/signal.h>
#include <plugin-support.h>
#include <util/bmem.h>

#include "config/config-serialization.hpp"
#include "util/obs-raii.hpp"

namespace amadeus {

namespace {

constexpr const char *kDataKey = "amadeus_vertical";

std::string newSceneId()
{
	static std::mt19937_64 rng{std::random_device{}()};
	char buf[17];
	std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(rng()));
	return buf;
}

struct SourceRef {
	obs_source_t *p = nullptr;
	explicit SourceRef(obs_source_t *s) : p(s) {}
	~SourceRef() { obs_source_release(p); }
	SourceRef(const SourceRef &) = delete;
	SourceRef &operator=(const SourceRef &) = delete;
};

// Runs on whatever thread libobs raises "source_remove"; hops to the UI thread.
void onSourceRemoveSignal(void *, calldata_t *cd)
{
	obs_source_t *src = nullptr;
	calldata_get_ptr(cd, "source", &src);
	if (!src)
		return;
	const char *name = obs_source_get_name(src);
	if (!name)
		return;
	auto *copy = new std::string(name);
	obs_queue_task(
		OBS_TASK_UI,
		[](void *p) {
			std::unique_ptr<std::string> n(static_cast<std::string *>(p));
			VerticalEngine::instance().onSourceRemoved(*n);
		},
		copy, false);
}

} // namespace

struct VerticalEngine::RtItem {
	VerticalItem cfg;
	obs_sceneitem_t *live = nullptr; // owned reference; null while the source is missing
};

struct VerticalEngine::RtScene {
	std::string id;
	std::string name;
	std::vector<std::string> linked;
	obs_scene_t *scene = nullptr; // private scene
	std::vector<RtItem> items;
};

VerticalEngine &VerticalEngine::instance()
{
	static VerticalEngine e;
	return e;
}

// ---- canvas -----------------------------------------------------------------------------

bool VerticalEngine::start(const VerticalCanvas &cfg, std::string &error)
{
	if (running_) {
		error = "The vertical canvas is already running";
		return false;
	}

	obs_video_info ovi{};
	if (!obs_get_video_info(&ovi)) {
		error = "OBS video is not initialized";
		return false;
	}

	const uint32_t w = static_cast<uint32_t>(std::max(cfg.width, 16)) & ~1u;
	const uint32_t h = static_cast<uint32_t>(std::max(cfg.height, 16)) & ~1u;

	// The mix is driven by the graphics thread: it can never run faster than the main canvas.
	const double mainFps = ovi.fps_den ? static_cast<double>(ovi.fps_num) / ovi.fps_den : 60.0;
	if (cfg.fps > 0 && cfg.fps < mainFps - 0.01) {
		ovi.fps_num = static_cast<uint32_t>(cfg.fps);
		ovi.fps_den = 1;
	}
	ovi.base_width = ovi.output_width = w;
	ovi.base_height = ovi.output_height = h;

	obs_view_t *v = obs_view_create();
	if (!v) {
		error = "Could not create the vertical view";
		return false;
	}
	video_t *vid = obs_view_add2(v, &ovi);
	if (!vid) {
		obs_view_destroy(v);
		error = "Could not create the vertical video pipeline";
		return false;
	}

	{
		std::lock_guard lock(renderMutex_);
		view_ = v;
	}
	width_ = w;
	height_ = h;
	fps_ = ovi.fps_den ? static_cast<double>(ovi.fps_num) / ovi.fps_den : 60.0;
	cfg_ = cfg;
	studio_ = cfg.studioMode;
	transition_ = cfg.transition;
	video_.store(vid);
	running_.store(true);

	connectSignals();
	showProgram();
	obs_log(LOG_INFO, "vertical canvas started (%ux%u @ %.2f fps)", w, h, fps_);
	notifyListeners(EngineEvent::Running);
	return true;
}

bool VerticalEngine::stop(bool force)
{
	if (!running_)
		return true;
	if (!force && busy_ && busy_()) {
		obs_log(LOG_WARNING, "vertical canvas still in use by an output; not stopping");
		return false;
	}

	running_.store(false);
	video_.store(nullptr);

	// render() becomes a no-op first; the lock is NOT held while libobs tears the view down
	// (that may need the graphics context, which the graphics thread holds while rendering).
	obs_view_t *v = nullptr;
	{
		std::lock_guard lock(renderMutex_);
		v = view_;
		view_ = nullptr;
	}
	obs_view_set_source(v, 0, nullptr);
	releaseTransitions(); // the view no longer references them
	obs_view_remove(v);
	obs_view_destroy(v);

	obs_log(LOG_INFO, "vertical canvas stopped");
	notifyListeners(EngineEvent::Running);
	return true;
}

bool VerticalEngine::reconfigure(const VerticalCanvas &cfg, std::string &error)
{
	if (!running_) {
		cfg_ = cfg;
		studio_ = cfg.studioMode;
		transition_ = cfg.transition;
		return true;
	}
	if (cfg.width == static_cast<int>(width_) && cfg.height == static_cast<int>(height_) && cfg.fps == cfg_.fps)
		return true;
	if (!stop(false)) {
		error = "Stop the vertical outputs before changing the canvas";
		return false;
	}
	return start(cfg, error);
}

void VerticalEngine::render() const
{
	std::lock_guard lock(renderMutex_);
	if (view_)
		obs_view_render(view_);
}

void VerticalEngine::renderPreview() const
{
	std::lock_guard lock(renderMutex_);
	if (view_ && previewSource_)
		obs_source_video_render(previewSource_);
}

// ---- scenes -----------------------------------------------------------------------------

VerticalEngine::RtScene *VerticalEngine::find(const std::string &id) const
{
	for (const auto &s : scenes_)
		if (s->id == id)
			return s.get();
	return nullptr;
}

std::vector<VerticalScene> VerticalEngine::scenes() const
{
	std::vector<VerticalScene> out;
	out.reserve(scenes_.size());
	for (const auto &s : scenes_) {
		VerticalScene v;
		v.id = s->id;
		v.name = s->name;
		v.linkedScenes = s->linked;
		for (const auto &it : s->items)
			v.items.push_back(it.cfg);
		out.push_back(std::move(v));
	}
	return out;
}

std::string VerticalEngine::addScene(const std::string &name)
{
	auto sc = std::make_unique<RtScene>();
	sc->id = newSceneId();
	sc->name = name.empty() ? "Vertical Scene" : name;
	sc->scene = obs_scene_create_private(("amadeus vertical " + sc->id).c_str());
	if (!sc->scene)
		return {};

	const std::string id = sc->id;
	scenes_.push_back(std::move(sc));
	notifyListeners(EngineEvent::Scenes);
	if (activeId_.empty())
		setActiveScene(id);
	return id;
}

bool VerticalEngine::removeScene(const std::string &id)
{
	auto it = std::find_if(scenes_.begin(), scenes_.end(), [&](const auto &s) { return s->id == id; });
	if (it == scenes_.end())
		return false;

	const bool wasActive = activeId_ == id;
	const bool wasProgram = programId_ == id;
	if (wasActive) {
		std::lock_guard lock(renderMutex_);
		previewSource_ = nullptr; // render thread must not touch the scene being deleted
	}
	if (wasProgram && running_ && currentTransition_)
		obs_transition_clear(currentTransition_); // drop the transition's reference to the scene

	for (auto &item : (*it)->items)
		dropLive(item);
	obs_scene_release((*it)->scene);
	scenes_.erase(it);

	notifyListeners(EngineEvent::Scenes);
	const std::string fallback = scenes_.empty() ? std::string() : scenes_.front()->id;
	if (wasActive) {
		activeId_ = fallback;
		selected_ = -1;
		syncPreviewSource();
		notifyListeners(EngineEvent::ActiveScene);
		notifyListeners(EngineEvent::Selection);
	}
	if (wasProgram) {
		TransitionSettings cut;
		cut.type = "cut";
		cut.durationMs = 0;
		switchProgram(studio_ ? fallback : activeId_, cut);
	}
	return true;
}

bool VerticalEngine::renameScene(const std::string &id, const std::string &name)
{
	RtScene *s = find(id);
	if (!s || name.empty())
		return false;
	s->name = name;
	notifyListeners(EngineEvent::Scenes);
	return true;
}

bool VerticalEngine::setLinkedScenes(const std::string &id, const std::vector<std::string> &mainScenes)
{
	RtScene *s = find(id);
	if (!s)
		return false;
	s->linked.clear();
	for (const auto &n : mainScenes)
		if (!n.empty() && std::find(s->linked.begin(), s->linked.end(), n) == s->linked.end())
			s->linked.push_back(n);
	notifyListeners(EngineEvent::Scenes);
	return true;
}

void VerticalEngine::syncPreviewSource()
{
	RtScene *sc = find(activeId_);
	std::lock_guard lock(renderMutex_);
	previewSource_ = sc ? obs_scene_get_source(sc->scene) : nullptr;
}

static int kindIndex(const std::string &type, int durationMs)
{
	if (durationMs <= 0)
		return 0;
	if (type == "fade")
		return 1;
	if (type == "fade_black")
		return 2;
	return 0;
}

obs_source_t *VerticalEngine::transitionFor(const std::string &kind)
{
	const int i = kind == "fade" ? 1 : kind == "fade_black" ? 2 : 0;
	if (!transitions_[i]) {
		static const char *const kIds[3] = {"cut_transition", "fade_transition", "fade_to_color_transition"};
		static const char *const kNames[3] = {"amadeus vertical cut", "amadeus vertical fade",
						      "amadeus vertical fade to black"};
		ObsDataPtr settings(obs_data_create());
		if (i == 2)
			obs_data_set_int(settings.get(), "color", 0xFF000000); // opaque black (ABGR)
		obs_source_t *t = obs_source_create_private(kIds[i], kNames[i], settings.get());
		if (!t) {
			obs_log(LOG_WARNING, "could not create the '%s' transition", kIds[i]);
			return nullptr;
		}
		obs_transition_set_size(t, width_, height_);
		obs_transition_set_alignment(t, OBS_ALIGN_CENTER);
		obs_transition_set_scale_type(t, OBS_TRANSITION_SCALE_ASPECT);
		transitions_[i] = t;
	}
	return transitions_[i];
}

// Same hand-over OBS does when the current transition type changes: the new transition takes
// over the active scene of the old one without a visual glitch.
void VerticalEngine::useTransition(obs_source_t *t)
{
	if (!t || t == currentTransition_ || !view_)
		return;
	if (currentTransition_) {
		obs_transition_swap_begin(t, currentTransition_);
		obs_view_set_source(view_, 0, t);
		obs_transition_swap_end(t, currentTransition_);
	} else {
		obs_view_set_source(view_, 0, t);
	}
	currentTransition_ = t;
}

void VerticalEngine::releaseTransitions()
{
	for (auto &t : transitions_) {
		if (t)
			obs_source_release(t);
		t = nullptr;
	}
	currentTransition_ = nullptr;
}

// Puts `id` on program using `t`. Never blocks: obs_transition_start() animates on the graphics thread.
void VerticalEngine::switchProgram(const std::string &id, const TransitionSettings &t)
{
	programId_ = id;
	if (running_ && view_) {
		int kind = kindIndex(t.type, t.durationMs);
		if (currentTransition_) { // nothing on air yet: the first scene simply appears (cut)
			obs_source_t *on = obs_transition_get_active_source(currentTransition_);
			if (!on)
				kind = 0;
			obs_source_release(on);
		}
		obs_source_t *tr = transitionFor(kind == 1 ? "fade" : kind == 2 ? "fade_black" : "cut");
		RtScene *sc = find(id);
		if (tr) {
			useTransition(tr);
			if (!sc) {
				obs_transition_clear(tr);
			} else {
				obs_source_t *dest = obs_scene_get_source(sc->scene);
				obs_source_t *active = obs_transition_get_active_source(tr);
				const bool hasActive = active != nullptr;
				obs_source_release(active);
				if (kind == 0 || !hasActive)
					obs_transition_set(tr, dest);
				else
					obs_transition_start(tr, OBS_TRANSITION_MODE_AUTO, static_cast<uint32_t>(t.durationMs), dest);
			}
		}
	}
	notifyListeners(EngineEvent::Program);
}

void VerticalEngine::showProgram()
{
	if (!running_ || !view_)
		return;
	if (activeId_.empty() && !scenes_.empty())
		activeId_ = scenes_.front()->id;
	if (!studio_ || !find(programId_))
		programId_ = activeId_;
	syncPreviewSource();

	obs_source_t *cut = transitionFor("cut");
	if (!cut)
		return;
	useTransition(cut);
	RtScene *sc = find(programId_);
	if (sc)
		obs_transition_set(cut, obs_scene_get_source(sc->scene));
	else
		obs_transition_clear(cut);
}

bool VerticalEngine::setActiveScene(const std::string &id)
{
	RtScene *s = find(id);
	if (!s && !id.empty())
		return false;
	if (id == activeId_)
		return true;
	activeId_ = id;
	selected_ = -1;
	syncPreviewSource();
	if (!studio_)
		switchProgram(id, transition_); // without Studio mode every scene change goes live
	notifyListeners(EngineEvent::ActiveScene);
	notifyListeners(EngineEvent::Selection);
	return true;
}

void VerticalEngine::setStudioMode(bool on)
{
	if (studio_ == on)
		return;
	studio_ = on;
	if (!on && programId_ != activeId_ && find(programId_)) {
		// Leaving Studio mode: the preview scene disappears, program stays (as in OBS).
		activeId_ = programId_;
		selected_ = -1;
		syncPreviewSource();
		notifyListeners(EngineEvent::ActiveScene);
		notifyListeners(EngineEvent::Selection);
	}
	notifyListeners(EngineEvent::Program);
}

void VerticalEngine::setTransitionSettings(const TransitionSettings &t)
{
	transition_ = t;
	notifyListeners(EngineEvent::Program);
}

bool VerticalEngine::transitionToProgram(const std::string &type)
{
	if (!studio_ || activeId_.empty() || activeId_ == programId_)
		return false;
	TransitionSettings t = transition_;
	if (!type.empty()) {
		t.type = type;
		if (type != "cut" && t.durationMs <= 0)
			t.durationMs = 300;
	}
	switchProgram(activeId_, t);
	return true;
}

std::string VerticalEngine::activeSceneId() const
{
	return activeId_;
}

bool VerticalEngine::onMainSceneChanged(const std::string &mainSceneName)
{
	if (mainSceneName.empty())
		return false;
	for (const auto &s : scenes_) {
		if (std::find(s->linked.begin(), s->linked.end(), mainSceneName) == s->linked.end())
			continue;
		if (s->id == programId_)
			return false;
		if (!studio_)
			return setActiveScene(s->id);
		switchProgram(s->id, transition_); // Studio mode: linking drives program, not the scene being edited
		return true;
	}
	return false;
}

// ---- items ------------------------------------------------------------------------------

void VerticalEngine::applyLive(RtItem &it) const
{
	if (!it.live)
		return;
	const VerticalItem &c = it.cfg;
	obs_sceneitem_set_alignment(it.live, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
	obs_sceneitem_set_bounds_type(it.live, OBS_BOUNDS_NONE);
	const vec2 pos = {c.x, c.y};
	const vec2 scale = {c.scaleX, c.scaleY};
	obs_sceneitem_set_pos(it.live, &pos);
	obs_sceneitem_set_scale(it.live, &scale);
	obs_sceneitem_set_rot(it.live, c.rotation);
	const obs_sceneitem_crop crop = {c.cropLeft, c.cropTop, c.cropRight, c.cropBottom};
	obs_sceneitem_set_crop(it.live, &crop);
	obs_sceneitem_set_visible(it.live, c.visible);
	obs_sceneitem_set_locked(it.live, c.locked);
}

void VerticalEngine::attachLive(RtScene &sc, RtItem &it, obs_source_t *source) const
{
	obs_sceneitem_t *si = obs_scene_add(sc.scene, source);
	if (!si)
		return;
	obs_sceneitem_addref(si); // keep it while it lives in the model
	it.live = si;
	applyLive(it);
}

void VerticalEngine::dropLive(RtItem &it) const
{
	if (!it.live)
		return;
	obs_sceneitem_remove(it.live);
	obs_sceneitem_release(it.live);
	it.live = nullptr;
}

void VerticalEngine::applyOrder(RtScene &sc) const
{
	int pos = 0;
	for (auto &it : sc.items)
		if (it.live)
			obs_sceneitem_set_order_position(it.live, pos++);
}

size_t VerticalEngine::itemCount(const std::string &sceneId) const
{
	const RtScene *s = find(sceneId);
	return s ? s->items.size() : 0;
}

std::optional<ItemInfo> VerticalEngine::item(const std::string &sceneId, size_t index) const
{
	const RtScene *s = find(sceneId);
	if (!s || index >= s->items.size())
		return std::nullopt;
	const RtItem &it = s->items[index];
	ItemInfo info;
	info.cfg = it.cfg;
	info.missing = it.live == nullptr;
	if (it.live) {
		if (obs_source_t *src = obs_sceneitem_get_source(it.live)) {
			info.srcW = static_cast<int>(obs_source_get_width(src));
			info.srcH = static_cast<int>(obs_source_get_height(src));
		}
	}
	return info;
}

bool VerticalEngine::addItem(const std::string &sceneId, const std::string &sourceName, size_t *newIndex)
{
	RtScene *s = find(sceneId);
	if (!s || sourceName.empty())
		return false;
	SourceRef src(obs_get_source_by_name(sourceName.c_str()));
	if (!src.p)
		return false;

	RtItem it;
	it.cfg.source = sourceName;
	attachLive(*s, it, src.p);
	if (!it.live)
		return false;

	// Fit the new source inside the canvas (cameras, captures, ...). Unsized sources stay 1:1.
	const int sw = static_cast<int>(obs_source_get_width(src.p));
	const int sh = static_cast<int>(obs_source_get_height(src.p));
	if (sw > 0 && sh > 0) {
		geom::ItemGeom g;
		g.srcW = sw;
		g.srcH = sh;
		g = geom::fit(g, static_cast<float>(width_), static_cast<float>(height_));
		it.cfg.x = g.x;
		it.cfg.y = g.y;
		it.cfg.scaleX = g.scaleX;
		it.cfg.scaleY = g.scaleY;
		applyLive(it);
	}

	s->items.push_back(std::move(it));
	if (newIndex)
		*newIndex = s->items.size() - 1;
	notifyListeners(EngineEvent::Items);
	if (s->id == activeId_) {
		selected_ = static_cast<int>(s->items.size()) - 1;
		notifyListeners(EngineEvent::Selection);
	}
	return true;
}

bool VerticalEngine::removeItem(const std::string &sceneId, size_t index)
{
	RtScene *s = find(sceneId);
	if (!s || index >= s->items.size())
		return false;
	dropLive(s->items[index]);
	s->items.erase(s->items.begin() + static_cast<std::ptrdiff_t>(index));
	notifyListeners(EngineEvent::Items);
	if (s->id == activeId_ && selected_ >= 0) {
		if (static_cast<size_t>(selected_) == index)
			selected_ = -1;
		else if (static_cast<size_t>(selected_) > index)
			--selected_;
		notifyListeners(EngineEvent::Selection);
	}
	return true;
}

bool VerticalEngine::moveItem(const std::string &sceneId, size_t from, size_t to)
{
	RtScene *s = find(sceneId);
	if (!s || from >= s->items.size() || to >= s->items.size())
		return false;
	if (from == to)
		return true;

	RtItem moved = std::move(s->items[from]);
	s->items.erase(s->items.begin() + static_cast<std::ptrdiff_t>(from));
	s->items.insert(s->items.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
	applyOrder(*s);

	if (s->id == activeId_ && selected_ >= 0) {
		int sel = selected_;
		const int f = static_cast<int>(from), t = static_cast<int>(to);
		if (sel == f)
			sel = t;
		else if (f < t && sel > f && sel <= t)
			--sel;
		else if (f > t && sel >= t && sel < f)
			++sel;
		selected_ = sel;
		notifyListeners(EngineEvent::Selection);
	}
	notifyListeners(EngineEvent::Items);
	return true;
}

bool VerticalEngine::setItemGeom(const std::string &sceneId, size_t index, const geom::ItemGeom &g)
{
	RtScene *s = find(sceneId);
	if (!s || index >= s->items.size())
		return false;
	RtItem &it = s->items[index];
	it.cfg.x = g.x;
	it.cfg.y = g.y;
	it.cfg.scaleX = g.scaleX;
	it.cfg.scaleY = g.scaleY;
	it.cfg.cropLeft = g.cropL;
	it.cfg.cropTop = g.cropT;
	it.cfg.cropRight = g.cropR;
	it.cfg.cropBottom = g.cropB;
	applyLive(it);
	notifyListeners(EngineEvent::Items);
	return true;
}

bool VerticalEngine::setItemVisible(const std::string &sceneId, size_t index, bool visible)
{
	RtScene *s = find(sceneId);
	if (!s || index >= s->items.size())
		return false;
	s->items[index].cfg.visible = visible;
	applyLive(s->items[index]);
	notifyListeners(EngineEvent::Items);
	return true;
}

bool VerticalEngine::setItemLocked(const std::string &sceneId, size_t index, bool locked)
{
	RtScene *s = find(sceneId);
	if (!s || index >= s->items.size())
		return false;
	s->items[index].cfg.locked = locked;
	applyLive(s->items[index]);
	notifyListeners(EngineEvent::Items);
	return true;
}

void VerticalEngine::select(int index)
{
	const RtScene *s = find(activeId_);
	if (!s || index < 0 || static_cast<size_t>(index) >= s->items.size())
		index = -1;
	if (index == selected_)
		return;
	selected_ = index;
	notifyListeners(EngineEvent::Selection);
}

// ---- persistence / collection life cycle -------------------------------------------------

void VerticalEngine::clear()
{
	{
		std::lock_guard lock(renderMutex_);
		previewSource_ = nullptr;
	}
	if (running_ && currentTransition_)
		obs_transition_clear(currentTransition_); // release the transition's scene reference
	for (auto &s : scenes_) {
		for (auto &it : s->items)
			dropLive(it);
		obs_scene_release(s->scene);
	}
	scenes_.clear();
	activeId_.clear();
	programId_.clear();
	selected_ = -1;
	notifyListeners(EngineEvent::Scenes);
	notifyListeners(EngineEvent::ActiveScene);
	notifyListeners(EngineEvent::Items);
	notifyListeners(EngineEvent::Selection);
	notifyListeners(EngineEvent::Program);
}

void VerticalEngine::saveTo(obs_data_t *data) const
{
	ObsDataPtr root(obs_data_create());
	obs_data_array_t *arr = verticalScenesToArray(scenes());
	obs_data_set_array(root.get(), "scenes", arr);
	obs_data_array_release(arr);
	obs_data_set_string(root.get(), "active", activeId_.c_str());
	obs_data_set_obj(data, kDataKey, root.get());
}

void VerticalEngine::loadFrom(obs_data_t *data)
{
	clear();

	ObsDataPtr root(obs_data_get_obj(data, kDataKey));
	if (!root)
		return;

	obs_data_array_t *arr = obs_data_get_array(root.get(), "scenes");
	std::vector<VerticalScene> loaded = verticalScenesFromArray(arr);
	obs_data_array_release(arr);
	const std::string active = obs_data_get_string(root.get(), "active");

	for (auto &vs : loaded) {
		auto sc = std::make_unique<RtScene>();
		sc->id = vs.id.empty() ? newSceneId() : vs.id;
		if (find(sc->id))
			sc->id = newSceneId();
		sc->name = vs.name.empty() ? "Vertical Scene" : vs.name;
		sc->linked = vs.linkedScenes;
		sc->scene = obs_scene_create_private(("amadeus vertical " + sc->id).c_str());
		if (!sc->scene)
			continue;
		for (auto &vi : vs.items) {
			RtItem it;
			it.cfg = vi;
			SourceRef src(obs_get_source_by_name(vi.source.c_str()));
			if (src.p)
				attachLive(*sc, it, src.p);
			sc->items.push_back(std::move(it));
		}
		applyOrder(*sc);
		scenes_.push_back(std::move(sc));
	}

	activeId_ = find(active) ? active : (scenes_.empty() ? std::string() : scenes_.front()->id);
	programId_ = activeId_;
	showProgram();
	notifyListeners(EngineEvent::Scenes);
	notifyListeners(EngineEvent::ActiveScene);
	notifyListeners(EngineEvent::Items);
}

void VerticalEngine::relinkMissing()
{
	bool changed = false;
	for (auto &s : scenes_) {
		bool sceneChanged = false;
		for (auto &it : s->items) {
			if (it.live)
				continue;
			SourceRef src(obs_get_source_by_name(it.cfg.source.c_str()));
			if (!src.p)
				continue;
			attachLive(*s, it, src.p);
			sceneChanged |= it.live != nullptr;
		}
		if (sceneChanged)
			applyOrder(*s);
		changed |= sceneChanged;
	}
	if (changed)
		notifyListeners(EngineEvent::Items);
}

void VerticalEngine::onSourceRemoved(const std::string &name)
{
	// The signal fires on removal, but a later undo/rename can bring the name back:
	// keep the model entry as a placeholder and only drop the live item.
	bool changed = false;
	for (auto &s : scenes_)
		for (auto &it : s->items)
			if (it.live && it.cfg.source == name) {
				SourceRef cur(obs_get_source_by_name(name.c_str()));
				// Still present (a different source took the name): nothing to do.
				if (cur.p && !obs_source_removed(cur.p))
					continue;
				dropLive(it);
				changed = true;
			}
	if (changed)
		notifyListeners(EngineEvent::Items);
}

// ---- signals / listeners -------------------------------------------------------------------

void VerticalEngine::connectSignals()
{
	if (signalsConnected_)
		return;
	signal_handler_connect(obs_get_signal_handler(), "source_remove", onSourceRemoveSignal, nullptr);
	signalsConnected_ = true;
}

void VerticalEngine::disconnectSignals()
{
	if (!signalsConnected_)
		return;
	signal_handler_disconnect(obs_get_signal_handler(), "source_remove", onSourceRemoveSignal, nullptr);
	signalsConnected_ = false;
}

uint64_t VerticalEngine::addListener(std::function<void(EngineEvent)> fn)
{
	const uint64_t t = nextToken_++;
	listeners_.emplace_back(t, std::move(fn));
	return t;
}

void VerticalEngine::removeListener(uint64_t token)
{
	listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
					[&](const auto &p) { return p.first == token; }),
			 listeners_.end());
}

void VerticalEngine::notifyListeners(EngineEvent ev)
{
	const auto copy = listeners_; // listeners may unregister while being called
	for (const auto &l : copy)
		l.second(ev);
}

void VerticalEngine::shutdown()
{
	disconnectSignals();
	stop(true);
	clear();
	listeners_.clear();
}

} // namespace amadeus
