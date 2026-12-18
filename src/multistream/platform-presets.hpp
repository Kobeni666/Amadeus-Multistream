#pragma once

#include <iterator>
#include <string_view>

namespace amadeus {

// Streaming platforms offered in the UI. `server` is the usual ingest URL and can be
// edited by the user; empty means the platform gives a per-account URL (TikTok...).
struct PlatformPreset {
	const char *id;
	const char *label;
	const char *server;
	const char *accent; // brand color, used for the generated icon
	const char *glyph;  // short text painted on the icon
};

inline constexpr PlatformPreset kPlatformPresets[] = {
	{"twitch", "Twitch", "rtmp://live.twitch.tv/app", "#9146FF", "T"},
	{"youtube", "YouTube", "rtmp://a.rtmp.youtube.com/live2", "#FF0000", "Y"},
	// Kick shows its ingest URL in the creator dashboard; this is the common default.
	{"kick", "Kick", "rtmps://fa723fc1b171.global-contacts.live-video.net:443/app", "#53FC18", "K"},
	// TikTok gives a different server per account (Live Studio / stream key page).
	{"tiktok", "TikTok", "", "#FE2C55", "TT"},
	{"facebook", "Facebook", "rtmps://live-api-s.facebook.com:443/rtmp/", "#1877F2", "F"},
	{"custom", "Custom", "", "#6B7280", "RTMP"},
};

inline const PlatformPreset &findPlatformPreset(std::string_view id)
{
	for (const auto &p : kPlatformPresets)
		if (id == p.id)
			return p;
	return kPlatformPresets[std::size(kPlatformPresets) - 1];
}

} // namespace amadeus
