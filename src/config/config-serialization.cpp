#include "config-serialization.hpp"

#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include <obs.h>
#include <util/platform.h>

namespace amadeus {
namespace {

struct DataDeleter {
	void operator()(obs_data_t *d) const noexcept { obs_data_release(d); }
};
struct ArrayDeleter {
	void operator()(obs_data_array_t *a) const noexcept { obs_data_array_release(a); }
};
using DataPtr = std::unique_ptr<obs_data_t, DataDeleter>;
using ArrayPtr = std::unique_ptr<obs_data_array_t, ArrayDeleter>;

std::string getString(obs_data_t *d, const char *key)
{
	const char *v = obs_data_get_string(d, key);
	return v ? v : "";
}

int getInt(obs_data_t *d, const char *key)
{
	return static_cast<int>(obs_data_get_int(d, key));
}

float getFloat(obs_data_t *d, const char *key)
{
	return static_cast<float>(obs_data_get_double(d, key));
}

const char *canvasToString(Canvas c)
{
	return c == Canvas::Vertical ? "vertical" : "horizontal";
}

Canvas canvasFromString(const std::string &s)
{
	return s == "vertical" ? Canvas::Vertical : Canvas::Horizontal;
}

// Serialize a vector into an obs_data_array using `fn(const T&) -> DataPtr`.
template<typename T, typename Fn> ArrayPtr toArray(const std::vector<T> &items, Fn fn)
{
	ArrayPtr arr(obs_data_array_create());
	for (const auto &item : items) {
		DataPtr d = fn(item);
		obs_data_array_push_back(arr.get(), d.get());
	}
	return arr;
}

// Deserialize an obs_data_array into a vector using `fn(obs_data_t*) -> T`.
template<typename T, typename Fn> std::vector<T> fromRawArray(obs_data_array_t *arr, Fn fn)
{
	std::vector<T> out;
	if (!arr)
		return out;

	const size_t count = obs_data_array_count(arr);
	out.reserve(count);
	for (size_t i = 0; i < count; ++i) {
		DataPtr item(obs_data_array_item(arr, i));
		if (item)
			out.push_back(fn(item.get()));
	}
	return out;
}

template<typename T, typename Fn> std::vector<T> fromArray(obs_data_t *parent, const char *key, Fn fn)
{
	ArrayPtr arr(obs_data_get_array(parent, key));
	return fromRawArray<T>(arr.get(), fn);
}

// ---- StreamTarget ----------------------------------------------------------

DataPtr toData(const StreamTarget &t)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "id", t.id.c_str());
	obs_data_set_string(d.get(), "name", t.name.c_str());
	obs_data_set_string(d.get(), "platform", t.platform.c_str());
	obs_data_set_string(d.get(), "server", t.server.c_str());
	obs_data_set_string(d.get(), "key", t.key.c_str());
	obs_data_set_string(d.get(), "canvas", canvasToString(t.canvas));
	obs_data_set_bool(d.get(), "enabled", t.enabled);
	obs_data_set_string(d.get(), "mode", t.mode == OutputMode::Custom ? "custom" : "copy");
	obs_data_set_int(d.get(), "width", t.width);
	obs_data_set_int(d.get(), "height", t.height);
	obs_data_set_string(d.get(), "video_encoder", t.videoEncoder.c_str());
	obs_data_set_string(d.get(), "encoder_preset", t.encoderPreset.c_str());
	obs_data_set_int(d.get(), "video_bitrate", t.videoBitrate);
	obs_data_set_int(d.get(), "keyint_sec", t.keyintSec);
	obs_data_set_string(d.get(), "audio_encoder", t.audioEncoder.c_str());
	obs_data_set_int(d.get(), "audio_bitrate", t.audioBitrate);
	obs_data_set_int(d.get(), "audio_track", t.audioTrack);
	obs_data_set_bool(d.get(), "auto_reconnect", t.autoReconnect);
	obs_data_set_int(d.get(), "retry_delay_sec", t.retryDelaySec);
	obs_data_set_int(d.get(), "max_retries", t.maxRetries);
	return d;
}

StreamTarget targetFromData(obs_data_t *d)
{
	obs_data_set_default_string(d, "platform", "custom");
	obs_data_set_default_string(d, "canvas", "horizontal");
	obs_data_set_default_string(d, "mode", "copy");
	obs_data_set_default_bool(d, "enabled", true);
	obs_data_set_default_int(d, "video_bitrate", 6000);
	obs_data_set_default_int(d, "keyint_sec", 2);
	obs_data_set_default_string(d, "audio_encoder", "ffmpeg_aac");
	obs_data_set_default_int(d, "audio_bitrate", 160);
	obs_data_set_default_int(d, "audio_track", 1);
	obs_data_set_default_bool(d, "auto_reconnect", true);
	obs_data_set_default_int(d, "retry_delay_sec", 2);

	StreamTarget t;
	t.id = getString(d, "id");
	t.name = getString(d, "name");
	t.platform = getString(d, "platform");
	t.server = getString(d, "server");
	t.key = getString(d, "key");
	t.canvas = canvasFromString(getString(d, "canvas"));
	t.enabled = obs_data_get_bool(d, "enabled");
	t.mode = getString(d, "mode") == "custom" ? OutputMode::Custom : OutputMode::CopyMain;
	t.width = getInt(d, "width");
	t.height = getInt(d, "height");
	t.videoEncoder = getString(d, "video_encoder");
	t.encoderPreset = getString(d, "encoder_preset");
	t.videoBitrate = getInt(d, "video_bitrate");
	t.keyintSec = getInt(d, "keyint_sec");
	t.audioEncoder = getString(d, "audio_encoder");
	t.audioBitrate = getInt(d, "audio_bitrate");
	t.audioTrack = getInt(d, "audio_track");
	t.autoReconnect = obs_data_get_bool(d, "auto_reconnect");
	t.retryDelaySec = getInt(d, "retry_delay_sec");
	t.maxRetries = getInt(d, "max_retries");
	return t;
}

// ---- Vertical scenes -------------------------------------------------------

DataPtr toData(const VerticalItem &i)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "source", i.source.c_str());
	obs_data_set_double(d.get(), "x", i.x);
	obs_data_set_double(d.get(), "y", i.y);
	obs_data_set_double(d.get(), "scale_x", i.scaleX);
	obs_data_set_double(d.get(), "scale_y", i.scaleY);
	obs_data_set_double(d.get(), "rotation", i.rotation);
	obs_data_set_int(d.get(), "crop_left", i.cropLeft);
	obs_data_set_int(d.get(), "crop_top", i.cropTop);
	obs_data_set_int(d.get(), "crop_right", i.cropRight);
	obs_data_set_int(d.get(), "crop_bottom", i.cropBottom);
	obs_data_set_bool(d.get(), "visible", i.visible);
	obs_data_set_bool(d.get(), "locked", i.locked);
	return d;
}

VerticalItem itemFromData(obs_data_t *d)
{
	obs_data_set_default_double(d, "scale_x", 1.0);
	obs_data_set_default_double(d, "scale_y", 1.0);
	obs_data_set_default_bool(d, "visible", true);

	VerticalItem i;
	i.source = getString(d, "source");
	i.x = getFloat(d, "x");
	i.y = getFloat(d, "y");
	i.scaleX = getFloat(d, "scale_x");
	i.scaleY = getFloat(d, "scale_y");
	i.rotation = getFloat(d, "rotation");
	i.cropLeft = getInt(d, "crop_left");
	i.cropTop = getInt(d, "crop_top");
	i.cropRight = getInt(d, "crop_right");
	i.cropBottom = getInt(d, "crop_bottom");
	i.visible = obs_data_get_bool(d, "visible");
	i.locked = obs_data_get_bool(d, "locked");
	return i;
}

DataPtr toData(const VerticalScene &s)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "id", s.id.c_str());
	obs_data_set_string(d.get(), "name", s.name.c_str());

	ArrayPtr linked(obs_data_array_create());
	for (const auto &name : s.linkedScenes) {
		DataPtr entry(obs_data_create());
		obs_data_set_string(entry.get(), "name", name.c_str());
		obs_data_array_push_back(linked.get(), entry.get());
	}
	obs_data_set_array(d.get(), "linked_scenes", linked.get());

	ArrayPtr items = toArray(s.items, [](const VerticalItem &i) { return toData(i); });
	obs_data_set_array(d.get(), "items", items.get());
	return d;
}

VerticalScene sceneFromData(obs_data_t *d)
{
	VerticalScene s;
	s.id = getString(d, "id");
	s.name = getString(d, "name");
	for (auto &name : fromArray<std::string>(d, "linked_scenes", [](obs_data_t *e) { return getString(e, "name"); }))
		if (!name.empty())
			s.linkedScenes.push_back(std::move(name));
	s.items = fromArray<VerticalItem>(d, "items", itemFromData);
	return s;
}

// ---- VerticalCanvas --------------------------------------------------------

DataPtr toData(const VerticalOutputSettings &o)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "directory", o.directory.c_str());
	obs_data_set_string(d.get(), "format", o.format.c_str());
	obs_data_set_string(d.get(), "filename_format", o.filenameFormat.c_str());
	obs_data_set_string(d.get(), "video_encoder", o.videoEncoder.c_str());
	obs_data_set_string(d.get(), "encoder_preset", o.encoderPreset.c_str());
	obs_data_set_int(d.get(), "video_bitrate", o.videoBitrate);
	obs_data_set_int(d.get(), "keyint_sec", o.keyintSec);
	obs_data_set_string(d.get(), "audio_encoder", o.audioEncoder.c_str());
	obs_data_set_int(d.get(), "audio_bitrate", o.audioBitrate);
	obs_data_set_int(d.get(), "audio_track", o.audioTrack);
	obs_data_set_int(d.get(), "replay_seconds", o.replaySeconds);
	return d;
}

VerticalOutputSettings outputFromData(obs_data_t *d)
{
	const VerticalOutputSettings def;
	obs_data_set_default_string(d, "format", def.format.c_str());
	obs_data_set_default_string(d, "filename_format", def.filenameFormat.c_str());
	obs_data_set_default_string(d, "video_encoder", def.videoEncoder.c_str());
	obs_data_set_default_int(d, "video_bitrate", def.videoBitrate);
	obs_data_set_default_int(d, "keyint_sec", def.keyintSec);
	obs_data_set_default_string(d, "audio_encoder", def.audioEncoder.c_str());
	obs_data_set_default_int(d, "audio_bitrate", def.audioBitrate);
	obs_data_set_default_int(d, "audio_track", def.audioTrack);
	obs_data_set_default_int(d, "replay_seconds", def.replaySeconds);

	VerticalOutputSettings o;
	o.directory = getString(d, "directory");
	o.format = getString(d, "format");
	o.filenameFormat = getString(d, "filename_format");
	o.videoEncoder = getString(d, "video_encoder");
	o.encoderPreset = getString(d, "encoder_preset");
	o.videoBitrate = getInt(d, "video_bitrate");
	o.keyintSec = getInt(d, "keyint_sec");
	o.audioEncoder = getString(d, "audio_encoder");
	o.audioBitrate = getInt(d, "audio_bitrate");
	o.audioTrack = getInt(d, "audio_track");
	o.replaySeconds = getInt(d, "replay_seconds");
	return o;
}

DataPtr toData(const TransitionSettings &t)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "type", t.type.c_str());
	obs_data_set_int(d.get(), "duration_ms", t.durationMs);
	return d;
}

TransitionSettings transitionFromData(obs_data_t *d)
{
	const TransitionSettings def;
	obs_data_set_default_string(d, "type", def.type.c_str());
	obs_data_set_default_int(d, "duration_ms", def.durationMs);
	TransitionSettings t;
	t.type = getString(d, "type");
	t.durationMs = getInt(d, "duration_ms");
	return t;
}

DataPtr toData(const ChatSlot &c)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "id", c.id.c_str());
	obs_data_set_string(d.get(), "platform", c.platform.c_str());
	obs_data_set_string(d.get(), "channel", c.channel.c_str());
	obs_data_set_string(d.get(), "url", c.url.c_str());
	return d;
}

ChatSlot chatFromData(obs_data_t *d)
{
	ChatSlot c;
	c.id = getString(d, "id");
	c.platform = getString(d, "platform");
	c.channel = getString(d, "channel");
	c.url = getString(d, "url");
	return c;
}

DataPtr toData(const VerticalCanvas &v)
{
	DataPtr d(obs_data_create());
	obs_data_set_bool(d.get(), "enabled", v.enabled);
	obs_data_set_int(d.get(), "width", v.width);
	obs_data_set_int(d.get(), "height", v.height);
	obs_data_set_int(d.get(), "fps", v.fps);
	obs_data_set_bool(d.get(), "studio_mode", v.studioMode);
	DataPtr trans = toData(v.transition);
	obs_data_set_obj(d.get(), "transition", trans.get());
	DataPtr out = toData(v.output);
	obs_data_set_obj(d.get(), "output", out.get());
	return d;
}

VerticalCanvas verticalFromData(obs_data_t *d)
{
	obs_data_set_default_int(d, "width", 1080);
	obs_data_set_default_int(d, "height", 1920);
	obs_data_set_default_int(d, "fps", 60);

	VerticalCanvas v;
	v.enabled = obs_data_get_bool(d, "enabled");
	v.width = getInt(d, "width");
	v.height = getInt(d, "height");
	v.fps = getInt(d, "fps");
	v.studioMode = obs_data_get_bool(d, "studio_mode");
	DataPtr trans(obs_data_get_obj(d, "transition"));
	if (trans)
		v.transition = transitionFromData(trans.get());
	DataPtr out(obs_data_get_obj(d, "output"));
	if (out)
		v.output = outputFromData(out.get());
	return v;
}

// ---- Profile / Settings ----------------------------------------------------

DataPtr toData(const Profile &p)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "id", p.id.c_str());
	obs_data_set_string(d.get(), "name", p.name.c_str());
	obs_data_set_string(d.get(), "obs_profile", p.obsProfile.c_str());

	DataPtr vertical = toData(p.vertical);
	obs_data_set_obj(d.get(), "vertical", vertical.get());
	DataPtr mainTrans = toData(p.mainTransition);
	obs_data_set_obj(d.get(), "main_transition", mainTrans.get());

	ArrayPtr targets = toArray(p.targets, [](const StreamTarget &t) { return toData(t); });
	obs_data_set_array(d.get(), "targets", targets.get());
	return d;
}

Profile profileFromData(obs_data_t *d)
{
	Profile p;
	p.id = getString(d, "id");
	p.name = getString(d, "name");
	p.obsProfile = getString(d, "obs_profile");

	DataPtr vertical(obs_data_get_obj(d, "vertical"));
	if (vertical)
		p.vertical = verticalFromData(vertical.get());
	DataPtr mainTrans(obs_data_get_obj(d, "main_transition"));
	if (mainTrans)
		p.mainTransition = transitionFromData(mainTrans.get());

	p.targets = fromArray<StreamTarget>(d, "targets", targetFromData);
	return p;
}

DataPtr toData(const Workspace &w)
{
	DataPtr d(obs_data_create());
	obs_data_set_string(d.get(), "name", w.name.c_str());
	obs_data_set_string(d.get(), "state", w.state.c_str());
	return d;
}

Workspace workspaceFromData(obs_data_t *d)
{
	Workspace w;
	w.name = getString(d, "name");
	w.state = getString(d, "state");
	return w;
}

DataPtr toData(const Settings &s)
{
	DataPtr d(obs_data_create());
	obs_data_set_int(d.get(), "version", s.version);
	obs_data_set_string(d.get(), "active_profile", s.activeProfileId.c_str());
	ArrayPtr profiles = toArray(s.profiles, [](const Profile &p) { return toData(p); });
	obs_data_set_array(d.get(), "profiles", profiles.get());
	ArrayPtr seeded(obs_data_array_create());
	for (const auto &id : s.seededDocks) {
		DataPtr e(obs_data_create());
		obs_data_set_string(e.get(), "id", id.c_str());
		obs_data_array_push_back(seeded.get(), e.get());
	}
	obs_data_set_array(d.get(), "seeded_docks", seeded.get());
	ArrayPtr chats = toArray(s.chats, [](const ChatSlot &c) { return toData(c); });
	obs_data_set_array(d.get(), "chats", chats.get());
	ArrayPtr ws = toArray(s.workspaces, [](const Workspace &w) { return toData(w); });
	obs_data_set_array(d.get(), "workspaces", ws.get());
	obs_data_set_string(d.get(), "active_workspace", s.activeWorkspace.c_str());
	obs_data_set_bool(d.get(), "replace_obs_preview", s.replaceObsPreview);
	obs_data_set_bool(d.get(), "swap_default_applied", s.swapDefaultApplied);
	return d;
}

} // namespace

LoadStatus loadSettings(const std::string &path, Settings &out)
{
	DataPtr root(obs_data_create_from_json_file_safe(path.c_str(), "bak"));
	if (!root)
		return os_file_exists(path.c_str()) ? LoadStatus::Invalid : LoadStatus::NotFound;

	Settings s;
	s.version = getInt(root.get(), "version");
	if (s.version <= 0)
		s.version = kConfigVersion;
	s.activeProfileId = getString(root.get(), "active_profile");
	s.profiles = fromArray<Profile>(root.get(), "profiles", profileFromData);
	for (auto &id : fromArray<std::string>(root.get(), "seeded_docks", [](obs_data_t *e) { return getString(e, "id"); }))
		if (!id.empty())
			s.seededDocks.push_back(std::move(id));
	s.chats = fromArray<ChatSlot>(root.get(), "chats", chatFromData);
	s.workspaces = fromArray<Workspace>(root.get(), "workspaces", workspaceFromData);
	s.activeWorkspace = getString(root.get(), "active_workspace");
	s.replaceObsPreview = obs_data_get_bool(root.get(), "replace_obs_preview");
	s.swapDefaultApplied = obs_data_get_bool(root.get(), "swap_default_applied");

	out = std::move(s);
	return LoadStatus::Loaded;
}

obs_data_array_t *verticalScenesToArray(const std::vector<VerticalScene> &scenes)
{
	return toArray(scenes, [](const VerticalScene &s) { return toData(s); }).release();
}

std::vector<VerticalScene> verticalScenesFromArray(obs_data_array_t *array)
{
	return fromRawArray<VerticalScene>(array, sceneFromData);
}

bool saveSettings(const std::string &path, const Settings &settings)
{
	DataPtr root = toData(settings);
	return obs_data_save_json_safe(root.get(), path.c_str(), "tmp", "bak");
}

} // namespace amadeus
