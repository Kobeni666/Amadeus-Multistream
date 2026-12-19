#pragma once

#include <string>

#include "config/config-types.hpp"

namespace amadeus::chat {

// Pure helpers (no Qt) so they can be unit tested.

inline bool safeToken(const std::string &s)
{
	if (s.empty() || s.size() > 64)
		return false;
	for (char c : s) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
				c == '_' || c == '-';
		if (!ok)
			return false;
	}
	return true;
}

inline bool isHttpUrl(const std::string &u)
{
	return u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0;
}

// Chat (pop-out) URL for a slot; empty when the slot is not configured.
// An explicit URL wins. TikTok has no pop-out chat: it needs the full live URL.
inline std::string buildUrl(const ChatSlot &s)
{
	if (isHttpUrl(s.url))
		return s.url;
	if (!safeToken(s.channel))
		return {};
	if (s.platform == "twitch")
		return "https://www.twitch.tv/popout/" + s.channel + "/chat?popout=";
	if (s.platform == "kick")
		return "https://kick.com/popout/" + s.channel + "/chat";
	if (s.platform == "youtube")
		return "https://www.youtube.com/live_chat?is_popout=1&v=" + s.channel;
	return {};
}

inline const char *platformTitleKey(const std::string &platform)
{
	if (platform == "twitch")
		return "Chat.Twitch";
	if (platform == "kick")
		return "Chat.Kick";
	if (platform == "youtube")
		return "Chat.YouTube";
	if (platform == "tiktok")
		return "Chat.TikTok";
	return "Chat.Custom";
}

} // namespace amadeus::chat
