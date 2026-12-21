#pragma once

#include <string>
#include <vector>

namespace amadeus {

struct EncoderInfo {
	std::string id;
	std::string name;
};

// H.264 video encoders usable for RTMP (hardware and software), without deprecated/internal ones.
std::vector<EncoderInfo> availableVideoEncoders();

// AAC audio encoders.
std::vector<EncoderInfo> availableAudioEncoders();

// Encoder specific presets we know how to offer in the UI (empty = unknown encoder).
std::vector<std::string> knownPresetsFor(const std::string &videoEncoderId);

} // namespace amadeus
