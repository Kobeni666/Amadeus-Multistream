#include "stream-output.hpp"

#include <utility>

#include <plugin-support.h>

#include "util/obs-raii.hpp"

namespace amadeus {

std::string describeStopCode(int code)
{
	switch (code) {
	case OBS_OUTPUT_SUCCESS:
		return "Stopped";
	case OBS_OUTPUT_BAD_PATH:
		return "Invalid server URL";
	case OBS_OUTPUT_CONNECT_FAILED:
		return "Could not connect to the server";
	case OBS_OUTPUT_INVALID_STREAM:
		return "Invalid stream key or access denied";
	case OBS_OUTPUT_ERROR:
		return "Output error";
	case OBS_OUTPUT_DISCONNECTED:
		return "Disconnected from the server";
	case OBS_OUTPUT_UNSUPPORTED:
		return "The server does not support this stream format";
	case OBS_OUTPUT_NO_SPACE:
		return "Out of disk space";
	case OBS_OUTPUT_ENCODE_ERROR:
		return "Encoder error";
	case OBS_OUTPUT_HDR_DISABLED:
		return "HDR is not supported by this output";
	default:
		return "Unknown error";
	}
}

bool isFatalStopCode(int code)
{
	switch (code) {
	case OBS_OUTPUT_BAD_PATH:
	case OBS_OUTPUT_INVALID_STREAM:
	case OBS_OUTPUT_UNSUPPORTED:
	case OBS_OUTPUT_ENCODE_ERROR:
	case OBS_OUTPUT_NO_SPACE:
	case OBS_OUTPUT_HDR_DISABLED:
		return true;
	default:
		return false;
	}
}

StreamOutput::StreamOutput(const StreamTarget &cfg, uint64_t generation, OutputEventSink sink)
	: cfg_(cfg), generation_(generation), sink_(std::move(sink))
{
}

StreamOutput::~StreamOutput()
{
	if (output_) {
		disconnectSignals();
		if (obs_output_active(output_))
			obs_output_force_stop(output_);
		obs_output_release(output_);
		output_ = nullptr;
	}
	// Encoders can only go away once the output no longer uses them.
	if (videoEncoder_)
		obs_encoder_release(videoEncoder_);
	if (audioEncoder_)
		obs_encoder_release(audioEncoder_);
	if (service_)
		obs_service_release(service_);
}

bool StreamOutput::createService(std::string &error)
{
	ObsDataPtr settings(obs_data_create());
	obs_data_set_string(settings.get(), "server", cfg_.server.c_str());
	obs_data_set_string(settings.get(), "key", cfg_.key.c_str());

	const std::string name = "amadeus service " + cfg_.name;
	service_ = obs_service_create("rtmp_custom", name.c_str(), settings.get(), nullptr);
	if (!service_) {
		error = "Could not create the RTMP service";
		return false;
	}
	return true;
}

bool StreamOutput::createOutput(std::string &error)
{
	const char *type = obs_service_get_preferred_output_type(service_);
	if (!type)
		type = "rtmp_output";

	const std::string name = "amadeus output " + cfg_.name;
	output_ = obs_output_create(type, name.c_str(), nullptr, nullptr);
	if (!output_) {
		error = "Could not create the RTMP output";
		return false;
	}

	obs_output_set_service(output_, service_);
	// Reconnection is supervised by OutputManager (per target, with backoff and status),
	// so libobs' built-in reconnect is disabled.
	obs_output_set_reconnect_settings(output_, 0, 0);
	return true;
}

bool StreamOutput::attachMainEncoders(obs_output_t *mainOutput, std::string &error)
{
	if (!mainOutput) {
		error = "The main stream is not running";
		return false;
	}
	obs_encoder_t *video = obs_output_get_video_encoder(mainOutput);
	obs_encoder_t *audio = obs_output_get_audio_encoder(mainOutput, 0);
	if (!video || !audio) {
		error = "The main stream has no encoder that can be shared";
		return false;
	}
	videoEncoder_ = obs_encoder_get_ref(video);
	audioEncoder_ = obs_encoder_get_ref(audio);
	if (!videoEncoder_ || !audioEncoder_) {
		error = "The main stream encoders are shutting down";
		return false;
	}
	return true;
}

bool StreamOutput::createCustomEncoders(video_t *video, std::string &error)
{
	if (!video) {
		error = cfg_.canvas == Canvas::Vertical ? "The vertical canvas is not running"
							: "No video pipeline available";
		return false;
	}

	// ---- video
	const std::string videoId = cfg_.videoEncoder.empty() ? "obs_x264" : cfg_.videoEncoder;
	ObsDataPtr vs(obs_encoder_defaults(videoId.c_str()));
	if (!vs) {
		error = "Video encoder '" + videoId + "' is not available";
		return false;
	}
	obs_data_set_string(vs.get(), "rate_control", "CBR");
	obs_data_set_int(vs.get(), "bitrate", cfg_.videoBitrate);
	obs_data_set_int(vs.get(), "keyint_sec", cfg_.keyintSec);
	if (!cfg_.encoderPreset.empty())
		obs_data_set_string(vs.get(), "preset", cfg_.encoderPreset.c_str());

	const std::string videoName = "amadeus video " + cfg_.name;
	videoEncoder_ = obs_video_encoder_create(videoId.c_str(), videoName.c_str(), vs.get(), nullptr);
	if (!videoEncoder_) {
		error = "Could not create video encoder '" + videoId + "'";
		return false;
	}
	obs_encoder_set_video(videoEncoder_, video);

	const uint32_t srcW = video_output_get_width(video);
	const uint32_t srcH = video_output_get_height(video);
	const uint32_t w = cfg_.width > 0 ? static_cast<uint32_t>(cfg_.width) : srcW;
	const uint32_t h = cfg_.height > 0 ? static_cast<uint32_t>(cfg_.height) : srcH;
	if (w != srcW || h != srcH)
		obs_encoder_set_scaled_size(videoEncoder_, w, h);

	// ---- audio
	const std::string audioId = cfg_.audioEncoder.empty() ? "ffmpeg_aac" : cfg_.audioEncoder;
	ObsDataPtr as(obs_encoder_defaults(audioId.c_str()));
	if (!as) {
		error = "Audio encoder '" + audioId + "' is not available";
		return false;
	}
	obs_data_set_int(as.get(), "bitrate", cfg_.audioBitrate);

	const std::string audioName = "amadeus audio " + cfg_.name;
	const size_t mixer = static_cast<size_t>(cfg_.audioTrack > 0 ? cfg_.audioTrack - 1 : 0);
	audioEncoder_ = obs_audio_encoder_create(audioId.c_str(), audioName.c_str(), as.get(), mixer, nullptr);
	if (!audioEncoder_) {
		error = "Could not create audio encoder '" + audioId + "'";
		return false;
	}
	obs_encoder_set_audio(audioEncoder_, obs_get_audio());
	return true;
}

void StreamOutput::connectSignals()
{
	signal_handler_t *sh = obs_output_get_signal_handler(output_);
	signal_handler_connect(sh, "start", &StreamOutput::onStartSignal, this);
	signal_handler_connect(sh, "stop", &StreamOutput::onStopSignal, this);
	signalsConnected_ = true;
}

void StreamOutput::disconnectSignals()
{
	if (!signalsConnected_ || !output_)
		return;
	signal_handler_t *sh = obs_output_get_signal_handler(output_);
	signal_handler_disconnect(sh, "start", &StreamOutput::onStartSignal, this);
	signal_handler_disconnect(sh, "stop", &StreamOutput::onStopSignal, this);
	signalsConnected_ = false;
}

void StreamOutput::onStartSignal(void *data, calldata_t *)
{
	auto *self = static_cast<StreamOutput *>(data);
	OutputEvent ev;
	ev.targetId = self->cfg_.id;
	ev.generation = self->generation_;
	ev.type = OutputEvent::Type::Started;
	self->sink_(std::move(ev));
}

void StreamOutput::onStopSignal(void *data, calldata_t *cd)
{
	auto *self = static_cast<StreamOutput *>(data);
	OutputEvent ev;
	ev.targetId = self->cfg_.id;
	ev.generation = self->generation_;
	ev.type = OutputEvent::Type::Stopped;
	ev.code = static_cast<int>(calldata_int(cd, "code"));

	const char *last = self->output_ ? obs_output_get_last_error(self->output_) : nullptr;
	ev.error = (last && *last) ? std::string(last) : describeStopCode(ev.code);
	self->sink_(std::move(ev));
}

bool StreamOutput::start(const StartContext &ctx, std::string &error)
{
	if (!createService(error) || !createOutput(error))
		return false;

	const bool ok = cfg_.mode == OutputMode::CopyMain ? attachMainEncoders(ctx.mainOutput, error)
							   : createCustomEncoders(ctx.video, error);
	if (!ok)
		return false;

	obs_output_set_video_encoder(output_, videoEncoder_);
	obs_output_set_audio_encoder(output_, audioEncoder_, 0);

	connectSignals();
	if (!obs_output_start(output_)) {
		const char *last = obs_output_get_last_error(output_);
		error = (last && *last) ? last : "Could not start the output";
		return false;
	}
	return true;
}

void StreamOutput::stop()
{
	if (output_ && obs_output_active(output_))
		obs_output_stop(output_);
}

void StreamOutput::forceStop()
{
	if (output_ && obs_output_active(output_))
		obs_output_force_stop(output_);
}

OutputStats StreamOutput::stats() const
{
	OutputStats s;
	if (!output_)
		return s;
	s.bytes = obs_output_get_total_bytes(output_);
	s.frames = obs_output_get_total_frames(output_);
	s.dropped = obs_output_get_frames_dropped(output_);
	s.congestion = obs_output_get_congestion(output_);
	return s;
}

} // namespace amadeus
