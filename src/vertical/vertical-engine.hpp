#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <obs.h>

#include "config/config-types.hpp"
#include "transform-math.hpp"

namespace amadeus {

enum class EngineEvent {
	Running,     // canvas started / stopped / reconfigured
	Scenes,      // scene list or names or links changed
	ActiveScene, // the scene shown in the canvas changed
	Items,       // items of any scene changed (add/remove/order/transform/visibility)
	Selection,   // selected item changed
	Program,     // program scene / studio mode / transition settings changed
};

struct ItemInfo {
	VerticalItem cfg;
	int srcW = 0; // current size of the source (0 if missing / not rendered yet)
	int srcH = 0;
	bool missing = false; // source not present in the current scene collection
};

// The Vertical Canvas: an independent obs_view_t with its own video pipeline
// (default 1080x1920 @ 60 FPS), and the private scenes that are rendered into it.
//
// Threading: every mutating method and every accessor except video()/running() must be
// called from the UI thread. video() and running() are safe from any thread (the
// OutputManager worker calls video()). Listeners are invoked on the UI thread.
class VerticalEngine {
public:
	static VerticalEngine &instance();

	// ---- canvas ---------------------------------------------------------------------------
	// Creates the obs_view_t and its video mix. No GPU work happens while stopped.
	bool start(const VerticalCanvas &cfg, std::string &error);
	// Returns false (and does nothing) when `busy` says an output still uses the canvas,
	// unless `force` (shutdown).
	bool stop(bool force = false);
	// Applies new size/fps, restarting the canvas if needed. false = refused (busy / failed).
	bool reconfigure(const VerticalCanvas &cfg, std::string &error);

	bool running() const { return running_.load(); }
	video_t *video() const { return video_.load(); }
	uint32_t width() const { return width_; }
	uint32_t height() const { return height_; }

	// Renders the PROGRAM output (what the outputs see, transition included) into the current
	// graphics target (graphics thread, from a display draw callback). Safe against the canvas
	// being stopped concurrently.
	void render() const;
	// Renders the PREVIEW (edit) scene directly: used by the Studio-mode preview pane.
	void renderPreview() const;
	double fps() const { return fps_; }

	// Set once: tells whether an output (record/replay/multistream) still uses the canvas.
	void setBusyCheck(std::function<bool()> fn) { busy_ = std::move(fn); }

	// ---- scenes ---------------------------------------------------------------------------
	std::vector<VerticalScene> scenes() const; // copy of the model
	size_t sceneCount() const { return scenes_.size(); }
	std::string addScene(const std::string &name); // returns the new id; becomes active if first
	bool removeScene(const std::string &id);
	bool renameScene(const std::string &id, const std::string &name);
	bool setLinkedScenes(const std::string &id, const std::vector<std::string> &mainScenes);
	// The "active" scene is the PREVIEW / edit scene (what the Sources dock edits). Without
	// Studio mode it is also the program: changing it goes live with the configured transition.
	bool setActiveScene(const std::string &id);
	std::string activeSceneId() const;

	// ---- Preview -> Program ---------------------------------------------------------------------
	std::string programSceneId() const { return programId_; }
	bool studioMode() const { return studio_; }
	void setStudioMode(bool on); // leaving Studio mode: preview follows program (as in OBS)
	const TransitionSettings &transitionSettings() const { return transition_; }
	void setTransitionSettings(const TransitionSettings &t);
	// Studio mode: sends the preview scene to program. type = "" -> configured transition,
	// otherwise "cut" | "fade" | "fade_black" (duration from the settings, 300 ms if they say cut).
	// Returns false if there is nothing to do (same scene / canvas stopped). Never blocks:
	// libobs runs the animation on the graphics thread.
	bool transitionToProgram(const std::string &type = std::string());

	// Linked Scenes: the main program scene changed. Switches to the first vertical scene
	// linked to it (no change if there is none). Returns true if the active scene changed.
	bool onMainSceneChanged(const std::string &mainSceneName);

	// ---- items (index 0 = bottom, last = top) -----------------------------------------------
	size_t itemCount(const std::string &sceneId) const;
	std::optional<ItemInfo> item(const std::string &sceneId, size_t index) const;
	bool addItem(const std::string &sceneId, const std::string &sourceName, size_t *newIndex = nullptr);
	bool removeItem(const std::string &sceneId, size_t index);
	bool moveItem(const std::string &sceneId, size_t from, size_t to); // to = final index
	bool setItemGeom(const std::string &sceneId, size_t index, const geom::ItemGeom &g);
	bool setItemVisible(const std::string &sceneId, size_t index, bool visible);
	bool setItemLocked(const std::string &sceneId, size_t index, bool locked);

	// Selection inside the active scene (-1 = none).
	int selected() const { return selected_; }
	void select(int index);

	// ---- collection life cycle ----------------------------------------------------------------
	void clear(); // drops every scene (scene collection cleanup)
	void saveTo(obs_data_t *data) const;
	void loadFrom(obs_data_t *data);
	void relinkMissing();                     // sources may have appeared in the collection
	void onSourceRemoved(const std::string &name); // source deleted from the collection

	// ---- listeners (UI thread) ------------------------------------------------------------
	uint64_t addListener(std::function<void(EngineEvent)> fn);
	void removeListener(uint64_t token);

	// Last resort teardown (module unload): stop(force) + clear + signals off.
	void shutdown();

private:
	VerticalEngine() = default;
	struct RtItem;
	struct RtScene;

	RtScene *find(const std::string &id) const;
	void applyLive(RtItem &it) const;
	void attachLive(RtScene &sc, RtItem &it, obs_source_t *source) const;
	void dropLive(RtItem &it) const;
	void applyOrder(RtScene &sc) const;
	void showProgram();
	void switchProgram(const std::string &id, const TransitionSettings &t);
	obs_source_t *transitionFor(const std::string &kind);
	void useTransition(obs_source_t *t);
	void releaseTransitions();
	void syncPreviewSource();
	void notifyListeners(EngineEvent ev);
	void connectSignals();
	void disconnectSignals();

	mutable std::mutex renderMutex_; // guards writes of view_ vs. render()
	obs_view_t *view_ = nullptr;
	std::atomic<video_t *> video_{nullptr};
	std::atomic<bool> running_{false};
	std::atomic<uint32_t> width_{1080}, height_{1920};
	double fps_ = 60.0;
	VerticalCanvas cfg_;
	std::function<bool()> busy_;

	std::vector<std::unique_ptr<RtScene>> scenes_;
	std::string activeId_;  // preview / edit scene
	std::string programId_; // scene sent to the outputs
	bool studio_ = false;
	TransitionSettings transition_;
	obs_source_t *transitions_[3] = {nullptr, nullptr, nullptr}; // cut, fade, fade_black (private)
	obs_source_t *currentTransition_ = nullptr;                   // the one set as the view source
	obs_source_t *previewSource_ = nullptr; // borrowed; guarded by renderMutex_
	int selected_ = -1;
	bool signalsConnected_ = false;

	std::vector<std::pair<uint64_t, std::function<void(EngineEvent)>>> listeners_;
	uint64_t nextToken_ = 1;
};

} // namespace amadeus
