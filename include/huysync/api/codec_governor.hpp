// Codec governor: picks each Bluetooth speaker's codec so that the whole group fits the radio, for the
// group's "auto" codec policy.
//   plan_codecs()  pure: the codec each speaker should play. Each starts at the best one it offers; a weak
//                  or struggling link is held to a low-rate codec; then, while the group needs more than
//                  the adapter's airtime budget, the costliest speaker steps to a cheaper codec.
//   CodecGovernor  when to act on the plan. Switching drops a speaker's sound for a moment, so it happens
//                  only when a speaker joins or leaves the group, or when one has been struggling for a
//                  while (and then only to a cheaper codec); never during a calibration, and at most once
//                  per speaker per `min_between`.
// The bitrates are typical A2DP figures at 48 kHz, not measurements; the budget is a setting.
// Thread-safety: none; the control thread owns it. Not real-time safe.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

// Typical bitrate of a codec in kbit/s, at 48 kHz.
[[nodiscard]] int codec_kbps(device::Codec c) noexcept;

inline constexpr int kDefaultAirtimeKbps = 1200;  // what one adapter carries without dropouts, typically
inline constexpr int kWeakLinkDbm = -75;          // weaker than this: a low-rate codec only

struct CodecSpeaker {
  DeviceId id;
  std::vector<device::Codec> offered;
  std::optional<device::Codec> current;
  std::optional<int> rssi;  // dBm, when the adapter reports it
  bool struggling = false;  // glitching for a sustained time
};

struct CodecPick {
  DeviceId id;
  device::Codec codec = device::Codec::kSbc;
  std::string reason;  // shown to the user: why this codec
};

// One pick per speaker that offers at least one codec, in the order given.
[[nodiscard]] std::vector<CodecPick> plan_codecs(const std::vector<CodecSpeaker>& speakers,
                                                 int budget_kbps = kDefaultAirtimeKbps);

class CodecGovernor {
 public:
  struct Config {
    int budget_kbps = kDefaultAirtimeKbps;
    Duration min_between = std::chrono::minutes(10);
    Duration struggle_for = std::chrono::seconds(60);
  };

  CodecGovernor() = default;
  explicit CodecGovernor(Config c) : config_(c) {}

  // One speaker's health now (`poor`: its health rating is poor). Called every tick.
  void observe(const DeviceId& id, bool poor, TimePoint now);
  // Poor for at least struggle_for.
  [[nodiscard]] bool struggling(const DeviceId& id, TimePoint now) const;
  // The switches to make now. `membership_changed`: a speaker joined or left since the last call.
  [[nodiscard]] std::vector<CodecPick> decide(const std::vector<CodecSpeaker>& speakers,
                                              bool membership_changed, bool calibrating, TimePoint now) const;
  // A switch was asked for: the speaker's clock for min_between starts, and its struggle is forgotten (the
  // switch itself drops the sound for a moment).
  void switched(const DeviceId& id, TimePoint now);
  void forget(const DeviceId& id);

  [[nodiscard]] const Config& config() const noexcept { return config_; }

 private:
  Config config_{};
  std::map<DeviceId, TimePoint> poor_since_;
  std::map<DeviceId, TimePoint> last_switch_;
};

}  // namespace huysync::api
