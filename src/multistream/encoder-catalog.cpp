#include "encoder-catalog.hpp"

#include <cctype>
#include <cstring>

#include <obs.h>

namespace amadeus {
namespace {

bool iequals(const char *a, const char *b)
{
	if (!a || !b)
		return false;
	while (*a && *b) {
		if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b)))
			return false;
		++a;
		++b;
	}
	return *a == *b;
}

std::vector<EncoderInfo> enumerate(enum obs_encoder_type type, const char *codec)
{
	std::vector<EncoderInfo> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); ++i) {
		if (!id || obs_get_encoder_type(id) != type)
			continue;
		if (!iequals(obs_get_encoder_codec(id), codec))
			continue;
		const uint32_t caps = obs_get_encoder_caps(id);
		if (caps & (OBS_ENCODER_CAP_DEPRECATED | OBS_ENCODER_CAP_INTERNAL))
			continue;
		const char *display = obs_encoder_get_display_name(id);
		out.push_back({id, display ? display : id});
	}
	return out;
}

} // namespace

std::vector<EncoderInfo> availableVideoEncoders()
{
	return enumerate(OBS_ENCODER_VIDEO, "h264");
}

std::vector<EncoderInfo> availableAudioEncoders()
{
	return enumerate(OBS_ENCODER_AUDIO, "aac");
}

std::vector<std::string> knownPresetsFor(const std::string &id)
{
	if (id.empty() || id == "obs_x264")
		return {"ultrafast", "superfast", "veryfast", "faster", "fast", "medium"};
	if (id.find("nvenc") != std::string::npos)
		return {"p1", "p2", "p3", "p4", "p5", "p6", "p7"};
	return {};
}

} // namespace amadeus
