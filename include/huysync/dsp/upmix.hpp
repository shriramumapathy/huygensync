// Upmix: surround from stereo (P26). One output plays one part of it:
//   front   left and right with the centre taken out (so a voice is not heard three times)
//   centre  what left and right have in common: the mid (L+R)/2, scaled by how alike they are just now
//           (their short-term correlation, 0 when they differ entirely, 1 for mono)
//   rear    the ambience: the side (L-R)/2, low-passed at 7 kHz, held back 12 ms (heard as space, not as
//           where the sound comes from), and made different on the two sides by two all-pass filters, the
//           right also inverted, so the rears do not sound like one speaker in between
// The mix matrix after it picks a side (a front or rear left plays the left of its part). Real music
// mixed for surround is not recovered; this spreads stereo, as a receiver's "surround from stereo" does.
// Contract: a change of part crossfades over 20 ms; with part none the samples pass through bit-exact.
// Thread-safety: owned by one output thread. Real-time safe: set, process. Allocates only when built.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace huysync::dsp {

enum class UpmixPart : std::uint8_t { kNone, kFront, kCentre, kRear };
std::string_view to_string(UpmixPart p) noexcept;
std::optional<UpmixPart> upmix_part_from_string(std::string_view s) noexcept;

struct UpmixSettings {
  UpmixPart part = UpmixPart::kNone;
  bool operator==(const UpmixSettings&) const noexcept = default;
};

class Upmix {
 public:
  explicit Upmix(double rate = 48000.0);
  void set(const UpmixSettings& s) noexcept;       // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  [[nodiscard]] UpmixPart part() const noexcept { return part_; }

 private:
  struct Allpass {  // Schroeder: y = -g x + d, d' = x + g y, over a delay line
    std::vector<float> line;
    std::size_t at = 0;
    float g = 0.5F;
    float run(float x) noexcept;  // HUYSYNC_RT
  };
  void part_of(UpmixPart p, float l, float r, float side_late_l, float side_late_r, float centre, float& ol,
               float& orr) const noexcept;  // HUYSYNC_RT

  UpmixPart part_ = UpmixPart::kNone;
  UpmixPart from_ = UpmixPart::kNone;  // the part faded out of
  std::uint32_t fade_len_;
  std::uint32_t fade_left_ = 0;
  // The centre's correlation, smoothed over about 50 ms.
  float smooth_;
  float ll_ = 0.0F, rr_ = 0.0F, lr_ = 0.0F;
  // The rears: a one-pole low-pass, a 12 ms delay, two all-passes.
  float lp_a_;
  float lp_ = 0.0F;
  std::vector<float> delay_;
  std::size_t delay_at_ = 0;
  Allpass ap_left_;
  Allpass ap_right_;
};

}  // namespace huysync::dsp
