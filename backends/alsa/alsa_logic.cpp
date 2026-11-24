#include "alsa_logic.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>

namespace huysync::backends::alsa {

std::optional<timeline::SampleFormat> choose_format(const std::vector<timeline::SampleFormat>& s) noexcept {
  using F = timeline::SampleFormat;
  for (F f : {F::kF32, F::kS32, F::kS24In32, F::kS24, F::kS16}) {
    if (std::find(s.begin(), s.end(), f) != s.end()) return f;
  }
  return std::nullopt;
}

SwParams compute_sw_params(std::int64_t buffer, std::int64_t period, std::int64_t target) noexcept {
  buffer = std::max<std::int64_t>(buffer, 1);
  period = std::clamp<std::int64_t>(period, 1, buffer);
  target = std::clamp<std::int64_t>(target, period, buffer);
  return SwParams{std::clamp<std::int64_t>(buffer - target + period, 1, buffer), period};
}

namespace {
bool valid_card_id(std::string_view s) noexcept {
  return !s.empty() && s.size() <= 32 && std::all_of(s.begin(), s.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-';
  });
}
}  // namespace

std::string make_device_id(std::string_view card_id, int device) {
  return "alsa:hw:CARD=" + std::string(card_id) + ",DEV=" + std::to_string(device);
}

std::optional<std::string> pcm_name_from_id(std::string_view id) {
  constexpr std::string_view prefix = "alsa:hw:CARD=";
  if (!id.starts_with(prefix)) return std::nullopt;
  const auto rest = id.substr(prefix.size());
  const auto comma = rest.find(",DEV=");
  if (comma == std::string_view::npos) return std::nullopt;
  const auto card = rest.substr(0, comma);
  const auto dev = rest.substr(comma + 5);
  if (!valid_card_id(card) || dev.empty() || dev.size() > 2 ||
      !std::all_of(dev.begin(), dev.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    return std::nullopt;
  }
  return "hw:CARD=" + std::string(card) + ",DEV=" + std::string(dev);
}

device::DeviceKind classify(std::string_view card, std::string_view dev, std::string_view driver) noexcept {
  auto has = [](std::string_view hay, std::string_view needle) {
    return std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
             return std::tolower(static_cast<unsigned char>(a)) ==
                    std::tolower(static_cast<unsigned char>(b));
           }) != hay.end();
  };
  if (has(dev, "hdmi") || has(dev, "displayport") || has(card, "hdmi")) return device::DeviceKind::kHdmi;
  if (has(driver, "usb") || has(card, "usb")) return device::DeviceKind::kUsb;
  if (has(dev, "headphone") || is_alt_analog(dev)) return device::DeviceKind::kJack;
  return device::DeviceKind::kBuiltin;
}

bool is_alt_analog(std::string_view pcm_name) noexcept {
  return pcm_name.find("Alt Analog") != std::string_view::npos;
}

std::string output_name(std::string_view card_name, std::string_view pcm_name, bool card_has_alt) {
  const std::string card(card_name);
  if (card_has_alt) {
    if (is_alt_analog(pcm_name)) return card + ": Headphones";
    if (pcm_name.ends_with("Analog")) return card + ": Speakers";
  }
  return card + ": " + std::string(pcm_name);
}

std::int64_t fixed_frames(std::int64_t delay, std::int64_t buffer, std::int64_t avail) noexcept {
  if (delay <= 0 || buffer <= 0) return 0;
  const std::int64_t filled = std::clamp<std::int64_t>(buffer - avail, 0, buffer);
  return std::clamp<std::int64_t>(delay - filled, 0, delay);
}

std::size_t downmix_to_mono(std::span<const float> stereo, std::span<float> mono) noexcept {
  const std::size_t n = std::min(stereo.size() / 2, mono.size());
  for (std::size_t i = 0; i < n; ++i) mono[i] = 0.5F * (stereo[2 * i] + stereo[2 * i + 1]);
  return n;
}

TimePoint CaptureTimeline::place(TimePoint measured, std::size_t frames, SampleRate rate) noexcept {
  TimePoint at = anchor_ + frames_to_duration(Frames{frames_}, rate);
  const Duration off = measured - at;
  if (!anchored_ || off > kCaptureJump || off < -kCaptureJump) {
    anchored_ = true;
    anchor_ = at = measured;
    frames_ = 0;
  }
  frames_ += static_cast<std::int64_t>(frames);
  return at;
}

ErrorCode map_error(int err) noexcept {
  switch (-err) {
    case EPIPE:
      return ErrorCode::kUnderrun;
    case ENODEV:
    case ENXIO:
    case ESTRPIPE:
      return ErrorCode::kDisconnected;
    case EBUSY:
      return ErrorCode::kBusy;
    case EAGAIN:
      return ErrorCode::kTimeout;
    case ENOENT:
      return ErrorCode::kNotFound;
    case EINVAL:
      return ErrorCode::kUnsupported;
    case EACCES:
    case EPERM:
      return ErrorCode::kPermission;
    default:
      return ErrorCode::kIo;
  }
}

}  // namespace huysync::backends::alsa
