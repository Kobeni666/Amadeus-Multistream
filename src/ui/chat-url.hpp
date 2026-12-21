#pragma once

#include <string>
#include <vector>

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

struct Input {
	std::string channel;
	std::string url;
};

inline std::string lower(std::string s)
{
	for (auto &c : s)
		if (c >= 'A' && c <= 'Z')
			c = char(c - 'A' + 'a');
	return s;
}

// Turns whatever the user typed (name, @name, "twitch.tv/name?lang=es", full pop-out or live URL)
// into either a plain channel name or an explicit http(s) URL.
inline Input normalizeInput(const std::string &platform, std::string text)
{
	Input out;
	auto trim = [](std::string &t) {
		while (!t.empty() && (t.front() == ' ' || t.front() == '\t'))
			t.erase(t.begin());
		while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r' || t.back() == '\n'))
			t.pop_back();
	};
	trim(text);
	if (!text.empty() && text.front() == '@')
		text.erase(text.begin());
	if (text.empty())
		return out;
	if (safeToken(text)) {
		out.channel = text;
		return out;
	}

	// Split "scheme://host/path?query#frag".
	std::string rest = text;
	bool hadScheme = false;
	if (auto p = rest.find("://"); p != std::string::npos) {
		rest = rest.substr(p + 3);
		hadScheme = true;
	}
	std::string query;
	if (auto q = rest.find_first_of("#?"); q != std::string::npos) {
		query = rest.substr(q);
		rest = rest.substr(0, q);
	}
	std::string host = rest, path;
	if (auto sl = rest.find('/'); sl != std::string::npos) {
		host = rest.substr(0, sl);
		path = rest.substr(sl + 1);
	}
	const std::string h = lower(host);
	const bool looksLikeHost = h.find('.') != std::string::npos;

	if (looksLikeHost) {
		std::vector<std::string> seg;
		size_t i = 0;
		while (i <= path.size()) {
			size_t j = path.find('/', i);
			if (j == std::string::npos)
				j = path.size();
			if (j > i)
				seg.push_back(path.substr(i, j - i));
			i = j + 1;
		}
		const bool tw = h.find("twitch.tv") != std::string::npos;
		const bool ki = h.find("kick.com") != std::string::npos;
		if ((tw || ki) && !seg.empty()) {
			// ".../popout/<name>/chat" or ".../<name>"
			std::string name = (seg[0] == "popout" && seg.size() > 1) ? seg[1] : seg[0];
			if (safeToken(name) && (platform == "twitch" || platform == "kick" || platform == "custom")) {
				out.channel = name;
				return out;
			}
		}
		if (h.find("youtube.com") != std::string::npos || h.find("youtu.be") != std::string::npos) {
			std::string id;
			if (auto v = query.find("v="); v != std::string::npos) {
				id = query.substr(v + 2);
				id = id.substr(0, id.find_first_of("&#"));
			} else if (h.find("youtu.be") != std::string::npos && !seg.empty()) {
				id = seg[0];
			} else if (seg.size() > 1 && (seg[0] == "live" || seg[0] == "shorts")) {
				id = seg[1];
			}
			if (platform == "youtube" && safeToken(id)) {
				out.channel = id;
				return out;
			}
		}
		out.url = hadScheme ? text : "https://" + text;
		return out;
	}
	out.channel = text; // invalid token: buildUrl() will report "not configured"
	return out;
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
