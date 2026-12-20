#include "main-transitions.hpp"

#include <obs.h>
#include <plugin-support.h>

namespace amadeus::maintrans {

const char *const kTypes[3] = {"cut", "fade", "fade_black"};
const char *const kObsIds[3] = {"cut_transition", "fade_transition", "fade_to_color_transition"};

namespace {

bool g_quickPending = false;
std::string g_prevName;
int g_prevDuration = 300;

std::string findName(const char *obsId)
{
	std::string name;
	obs_frontend_source_list list = {};
	obs_frontend_get_transitions(&list);
	for (size_t i = 0; i < list.sources.num && name.empty(); ++i) {
		obs_source_t *s = list.sources.array[i];
		const char *id = obs_source_get_id(s);
		if (id && std::string(id) == obsId)
			name = obs_source_get_name(s);
	}
	obs_frontend_source_list_free(&list);
	return name;
}

bool setByName(const std::string &name)
{
	bool ok = false;
	obs_frontend_source_list list = {};
	obs_frontend_get_transitions(&list);
	for (size_t i = 0; i < list.sources.num && !ok; ++i) {
		obs_source_t *s = list.sources.array[i];
		if (name == obs_source_get_name(s)) {
			obs_frontend_set_current_transition(s);
			ok = true;
		}
	}
	obs_frontend_source_list_free(&list);
	return ok;
}

std::string nameOf(obs_source_t *s)
{
	std::string n = s ? obs_source_get_name(s) : "";
	obs_source_release(s);
	return n;
}

void restore()
{
	if (!g_quickPending)
		return;
	g_quickPending = false;
	if (!g_prevName.empty())
		setByName(g_prevName);
	obs_frontend_set_transition_duration(g_prevDuration);
}

} // namespace

bool studioActive()
{
	return obs_frontend_preview_program_mode_active();
}

void setStudio(bool on)
{
	obs_frontend_set_preview_program_mode(on);
}

void trigger()
{
	if (studioActive())
		obs_frontend_preview_program_trigger_transition();
}

int currentType()
{
	obs_source_t *cur = obs_frontend_get_current_transition();
	int idx = kFade;
	if (cur) {
		const char *id = obs_source_get_id(cur);
		for (int i = 0; id && i < 3; ++i)
			if (std::string(id) == kObsIds[i])
				idx = i;
	}
	obs_source_release(cur);
	return idx;
}

int currentDuration()
{
	return obs_frontend_get_transition_duration();
}

bool setTypeAndDuration(int type, int durationMs)
{
	if (type < 0 || type > 2)
		return false;
	const std::string name = findName(kObsIds[type]);
	if (name.empty()) {
		obs_log(LOG_WARNING, "main canvas: OBS has no '%s' transition", kObsIds[type]);
		return false;
	}
	setByName(name);
	obs_frontend_set_transition_duration(durationMs);
	return true;
}

bool quickPending()
{
	return g_quickPending;
}

bool quick(int kind, int durationMs)
{
	if (!studioActive() || g_quickPending || kind < 0 || kind > 2)
		return false;
	const std::string wanted = findName(kObsIds[kind]);
	if (wanted.empty()) {
		obs_log(LOG_WARNING, "main canvas: OBS has no '%s' transition", kObsIds[kind]);
		return false;
	}
	g_prevName = nameOf(obs_frontend_get_current_transition());
	g_prevDuration = obs_frontend_get_transition_duration();
	g_quickPending = true;
	setByName(wanted);
	obs_frontend_set_transition_duration(kind == kCut ? 0 : (durationMs > 0 ? durationMs : 300));
	obs_frontend_preview_program_trigger_transition();
	return true;
}

bool onFrontendEvent(enum obs_frontend_event event)
{
	if (event == OBS_FRONTEND_EVENT_TRANSITION_STOPPED && g_quickPending) {
		restore();
		return true;
	}
	return false;
}

std::string programSceneName()
{
	return nameOf(obs_frontend_get_current_scene());
}

std::string previewSceneName()
{
	return studioActive() ? nameOf(obs_frontend_get_current_preview_scene()) : programSceneName();
}

} // namespace amadeus::maintrans
