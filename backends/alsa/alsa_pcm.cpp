#include "alsa_pcm.hpp"

#include <vector>

#include "alsa_logic.hpp"

namespace huysync::backends::alsa::detail {

snd_pcm_format_t to_alsa(timeline::SampleFormat f) noexcept {
  switch (f) {
    case timeline::SampleFormat::kF32:
      return SND_PCM_FORMAT_FLOAT_LE;
    case timeline::SampleFormat::kS32:
      return SND_PCM_FORMAT_S32_LE;
    case timeline::SampleFormat::kS24In32:
      return SND_PCM_FORMAT_S24_LE;
    case timeline::SampleFormat::kS24:
      return SND_PCM_FORMAT_S24_3LE;
    case timeline::SampleFormat::kS16:
      return SND_PCM_FORMAT_S16_LE;
  }
  return SND_PCM_FORMAT_S16_LE;
}

namespace {
Error alsa_error(const char* what, int err) {
  return Error{map_error(err), std::string("ALSA ") + what + ": " + snd_strerror(err)};
}
struct ConfigDelete {
  void operator()(snd_config_t* c) const noexcept { snd_config_delete(c); }
};
}  // namespace

Result<PcmPtr> open_pcm(const std::string& name, const std::string& config, snd_pcm_stream_t stream) {
  snd_pcm_t* raw = nullptr;
  int err = 0;
  if (config.empty()) {
    err = snd_pcm_open(&raw, name.c_str(), stream, SND_PCM_NONBLOCK);
  } else {
    snd_config_t* top = nullptr;
    if ((err = snd_config_top(&top)) < 0) return alsa_error("config", err);
    const std::unique_ptr<snd_config_t, ConfigDelete> owned(top);
    snd_input_t* in = nullptr;
    if ((err = snd_input_buffer_open(&in, config.data(), static_cast<ssize_t>(config.size()))) < 0) {
      return alsa_error("config input", err);
    }
    err = snd_config_load(top, in);
    snd_input_close(in);
    if (err < 0) return alsa_error("config load", err);
    err = snd_pcm_open_lconf(&raw, name.c_str(), stream, SND_PCM_NONBLOCK, top);
  }
  if (err < 0) return alsa_error("open", err);
  return PcmPtr(raw);
}

Result<Negotiated> negotiate(snd_pcm_t* pcm, const device::StreamRequest& req, bool playback) {
  snd_pcm_hw_params_t* hw = nullptr;
  snd_pcm_hw_params_alloca(&hw);
  int err = snd_pcm_hw_params_any(pcm, hw);
  if (err < 0) return alsa_error("hw_params_any", err);
  snd_pcm_hw_params_set_rate_resample(pcm, hw, 0);  // no hidden resampling inside ALSA
  if ((err = snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0)
    return alsa_error("access", err);
  std::vector<timeline::SampleFormat> supported;
  for (auto f : {timeline::SampleFormat::kF32, timeline::SampleFormat::kS32, timeline::SampleFormat::kS24In32,
                 timeline::SampleFormat::kS24, timeline::SampleFormat::kS16}) {
    if (snd_pcm_hw_params_test_format(pcm, hw, to_alsa(f)) == 0) supported.push_back(f);
  }
  const auto fmt = choose_format(supported);
  if (!fmt) return Error{ErrorCode::kUnsupported, "ALSA: no usable sample format"};
  if ((err = snd_pcm_hw_params_set_format(pcm, hw, to_alsa(*fmt))) < 0) return alsa_error("format", err);
  unsigned channels = req.channels;
  if ((err = snd_pcm_hw_params_set_channels_near(pcm, hw, &channels)) < 0) return alsa_error("channels", err);
  unsigned rate = req.rate.hz();
  if ((err = snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, nullptr)) < 0) return alsa_error("rate", err);
  auto period = static_cast<snd_pcm_uframes_t>(to_seconds(req.period) * rate);
  if ((err = snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, nullptr)) < 0)
    return alsa_error("period", err);
  const auto target = static_cast<snd_pcm_uframes_t>(to_seconds(req.buffer_target) * rate);
  auto buffer = std::max<snd_pcm_uframes_t>(4 * target, 4 * period);
  if ((err = snd_pcm_hw_params_set_buffer_size_near(pcm, hw, &buffer)) < 0) return alsa_error("buffer", err);
  if ((err = snd_pcm_hw_params(pcm, hw)) < 0) return alsa_error("hw_params", err);

  // Read back what was actually negotiated.
  Negotiated n;
  snd_pcm_hw_params_get_rate(hw, &rate, nullptr);
  snd_pcm_hw_params_get_channels(hw, &channels);
  snd_pcm_hw_params_get_buffer_size(hw, &buffer);
  snd_pcm_hw_params_get_period_size(hw, &period, nullptr);
  n.format.rate = SampleRate{rate};
  n.format.channels = channels;
  n.format.sample = *fmt;
  n.format.buffer_size = Frames{static_cast<std::int64_t>(buffer)};
  n.format.period_size = Frames{static_cast<std::int64_t>(period)};
  n.target = std::min<std::int64_t>(static_cast<std::int64_t>(to_seconds(req.buffer_target) * rate),
                                    static_cast<std::int64_t>(buffer));

  snd_pcm_sw_params_t* sw = nullptr;
  snd_pcm_sw_params_alloca(&sw);
  snd_pcm_sw_params_current(pcm, sw);
  if (playback) {
    const auto p =
        compute_sw_params(static_cast<std::int64_t>(buffer), static_cast<std::int64_t>(period), n.target);
    snd_pcm_sw_params_set_avail_min(pcm, sw, static_cast<snd_pcm_uframes_t>(p.avail_min));
    snd_pcm_sw_params_set_start_threshold(pcm, sw, static_cast<snd_pcm_uframes_t>(p.start_threshold));
  } else {
    snd_pcm_sw_params_set_avail_min(pcm, sw, period);
  }
  snd_pcm_sw_params_set_tstamp_mode(pcm, sw, SND_PCM_TSTAMP_ENABLE);
  snd_pcm_sw_params_set_tstamp_type(pcm, sw, SND_PCM_TSTAMP_TYPE_MONOTONIC);
  if ((err = snd_pcm_sw_params(pcm, sw)) < 0) return alsa_error("sw_params", err);
  return n;
}

}  // namespace huysync::backends::alsa::detail
