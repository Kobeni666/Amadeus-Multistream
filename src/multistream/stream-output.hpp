#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <obs.h>

#include "config/config-types.hpp"

namespace amadeus {

// Posted from libobs signal threads; consumed by OutputManager's worker.
struct OutputEvent {
	enum class Type { Started, Stopped };

	std::string targetId;
	uint64_t generation = 0;
	Type type = Type::Started;
	int code = 0;       // OBS_OUTPUT_* (Stopped only)
	std::string error;  // human readable (Stopped only)
};
using OutputEventSink = std::function<void(OutputEvent)>;

struct OutputStats {
	uint64_t bytes = 0;
	int frames = 0;
	int dropped = 0;
	float congestion = 0.0f;
};

struct StartContext {
	obs_output_t *mainOutput = nullptr; // CopyMain: running main stream output (borrowed)
	video_t *video = nullptr;           // Custom: video pipeline of the target canvas (borrowed)
};

std::string describeStopCode(int code);
// Errors that retrying cannot fix (bad key, unsupported format, encoder failure...).
bool isFatalStopCode(int code);

// One RTMP/RTMPS output (service + output + optional private encoders).
// Not thread safe on its own: OutputManager serializes access.
class StreamOutput {
public:
	StreamOutput(const StreamTarget &cfg, uint64_t generation, OutputEventSink sink);
	~StreamOutput();

	StreamOutput(const StreamOutput &) = delete;
	StreamOutput &operator=(const StreamOutput &) = delete;

	// Builds everything and calls obs_output_start. Connection result arrives as events.
	bool start(const StartContext &ctx, std::string &error);

	void stop();      // graceful, asynchronous: a Stopped event follows
	void forceStop(); // immediate

	uint64_t generation() const { return generation_; }
	OutputStats stats() const;

private:
	bool createService(std::string &error);
	bool createOutput(std::string &error);
	bool attachMainEncoders(obs_output_t *mainOutput, std::string &error);
	bool createCustomEncoders(video_t *video, std::string &error);
	void connectSignals();
	void disconnectSignals();

	static void onStartSignal(void *data, calldata_t *cd);
	static void onStopSignal(void *data, calldata_t *cd);

	StreamTarget cfg_;
	uint64_t generation_;
	OutputEventSink sink_;

	obs_service_t *service_ = nullptr;
	obs_output_t *output_ = nullptr;
	obs_encoder_t *videoEncoder_ = nullptr; // owned reference (shared or private)
	obs_encoder_t *audioEncoder_ = nullptr; // owned reference (shared or private)
	bool signalsConnected_ = false;
};

} // namespace amadeus
