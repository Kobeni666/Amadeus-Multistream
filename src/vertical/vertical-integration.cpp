#include "vertical-integration.hpp"

#include <memory>

#include <obs.h>
#include <plugin-support.h>
#include <util/bmem.h>

#include "config/config-manager.hpp"
#include "multistream/output-manager.hpp"
#include "vertical-engine.hpp"
#include "vertical-outputs.hpp"

namespace amadeus::vertical {

namespace {

bool g_initialized = false;
bool g_shutdown = false;

VerticalCanvas activeCanvas()
{
	const Settings s = ConfigManager::instance().snapshot();
	const Profile *p = s.activeProfile();
	return p ? p->vertical : VerticalCanvas{};
}

void persist(const VerticalCanvas &cfg)
{
	ConfigManager::instance().update([&](Settings &s) {
		if (Profile *p = s.activeProfile())
			p->vertical = cfg;
	});
}

// Scene collection save/load: vertical scenes reference sources by name, so they live in
// the collection (modules section) instead of config.json.
void onSaveLoad(obs_data_t *data, bool saving, void *)
{
	if (g_shutdown)
		return;
	if (saving) {
		VerticalEngine::instance().saveTo(data);
		VerticalOutputs::instance().saveHotkeys(data);
	} else {
		VerticalEngine::instance().loadFrom(data);
		VerticalOutputs::instance().loadHotkeys(data);
	}
}

std::string currentProgramScene()
{
	obs_source_t *src = obs_frontend_get_current_scene();
	if (!src)
		return {};
	const char *name = obs_source_get_name(src);
	std::string out = name ? name : "";
	obs_source_release(src);
	return out;
}

// Makes the canvas match the active profile (used after load / profile switch).
void applyProfile()
{
	VerticalEngine &eng = VerticalEngine::instance();
	const VerticalCanvas cfg = activeCanvas();
	std::string err;
	if (cfg.enabled) {
		if (eng.running())
			eng.reconfigure(cfg, err);
		else
			eng.start(cfg, err);
	} else if (eng.running()) {
		eng.stop(false);
	}
	if (!err.empty())
		obs_log(LOG_WARNING, "vertical canvas: %s", err.c_str());
	eng.setTransitionSettings(cfg.transition);
	eng.setStudioMode(cfg.studioMode);
	applyLinkedToProgram();
}

} // namespace

void init()
{
	if (g_initialized)
		return;
	g_initialized = true;
	g_shutdown = false;

	VerticalEngine::instance().setBusyCheck([] {
		VerticalOutputs::instance().poll();
		return VerticalOutputs::instance().anyActive() ||
		       OutputManager::instance().activeOnCanvas(Canvas::Vertical);
	});
	OutputManager::instance().setVideoProvider(Canvas::Vertical, [] { return VerticalEngine::instance().video(); });

	VerticalOutputs::instance().registerHotkeys();
	obs_frontend_add_save_callback(onSaveLoad, nullptr);
}

void shutdown()
{
	if (!g_initialized || g_shutdown)
		return;
	g_shutdown = true;
	obs_frontend_remove_save_callback(onSaveLoad, nullptr);

	// Order matters: nothing may hold the vertical video pipeline when the view goes away.
	OutputManager::instance().shutdown();
	OutputManager::instance().setVideoProvider(Canvas::Vertical, nullptr);
	VerticalOutputs::instance().shutdown();
	VerticalEngine::instance().shutdown();
}

void applyLinkedToProgram()
{
	const std::string name = currentProgramScene();
	if (!name.empty())
		VerticalEngine::instance().onMainSceneChanged(name);
}

bool setEnabled(bool enabled, std::string &error)
{
	VerticalEngine &eng = VerticalEngine::instance();
	VerticalCanvas cfg = activeCanvas();
	if (enabled) {
		if (!eng.running() && !eng.start(cfg, error))
			return false;
		applyLinkedToProgram();
	} else if (!eng.stop(false)) {
		error = "Stop the vertical stream targets, recording and replay buffer first";
		return false;
	}
	cfg.enabled = enabled;
	persist(cfg);
	return true;
}

bool applySettings(const VerticalCanvas &cfg, std::string &error)
{
	VerticalEngine &eng = VerticalEngine::instance();
	VerticalCanvas next = cfg;
	next.enabled = eng.running() || activeCanvas().enabled;
	if (!eng.reconfigure(next, error))
		return false;
	persist(next);
	return true;
}

void setStudioMode(bool on)
{
	VerticalEngine::instance().setStudioMode(on);
	VerticalCanvas cfg = activeCanvas();
	cfg.studioMode = on;
	persist(cfg);
}

void setTransition(const TransitionSettings &t)
{
	VerticalEngine::instance().setTransitionSettings(t);
	VerticalCanvas cfg = activeCanvas();
	cfg.transition = t;
	persist(cfg);
}

void onFrontendEvent(enum obs_frontend_event event)
{
	if (g_shutdown)
		return;
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		applyProfile();
		break;

	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		applyLinkedToProgram();
		break;

	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		VerticalEngine::instance().relinkMissing();
		applyLinkedToProgram();
		break;

	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
		VerticalEngine::instance().relinkMissing();
		break;

	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		// The collection's sources are about to be destroyed: drop our references first.
		VerticalEngine::instance().clear();
		break;

	default:
		break;
	}
}

} // namespace amadeus::vertical
