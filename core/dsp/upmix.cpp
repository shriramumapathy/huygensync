#include "huysync/dsp/upmix.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace huysync::dsp {

std::string_view to_string(UpmixPart p) noexcept {
  switch (p) {
    case UpmixPart::kNone:
      return "none";
    case UpmixPart::kFront:
      return "front";
    case UpmixPart::kCentre:
      return "centre";
    case UpmixPart::kRear:
      return "rear";
  }
  return "none";
}

std::optional<UpmixPart> upmix_part_from_string(std::string_view s) noexcept {
  for (const auto p : {UpmixPart::kNone, UpmixPart::kFront, UpmixPart::kCentre, UpmixPart::kRear}) {
    if (to_string(p) == s) return p;
  }
  return std::nullopt;
}

float Upmix::Allpass::run(float x) noexcept {
  const float d = line[at];
  const float y = -g * x + d;
  line[at] = x + g * y;
  at = at + 1 == line.size() ? 0 : at + 1;
  return y;
}

Upmix::Upmix(double rate)
    : fade_len_(static_cast<std::uint32_t>(std::max(1.0, rate * 0.020))),
      smooth_(static_cast<float>(1.0 - std::exp(-1.0 / (0.050 * rate)))),
      lp_a_(static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * 7000.0 / rate))),
      delay_(static_cast<std::size_t>(std::max(1.0, rate * 0.012)), 0.0F) {
  // Delays that share no factor, so the two sides decorrelate.
  ap_left_.line.assign(static_cast<std::size_t>(std::max(1.0, rate * 0.0053)), 0.0F);
  ap_right_.line.assign(static_cast<std::size_t>(std::max(1.0, rate * 0.0079)), 0.0F);
}

void Upmix::set(const UpmixSettings& s) noexcept {
  if (s.part == part_) return;
  from_ = part_;
  part_ = s.part;
  fade_left_ = fade_len_;
}

void Upmix::part_of(UpmixPart p, float l, float r, float rear_l, float rear_r, float centre, float& ol,
                    float& orr) const noexcept {
  switch (p) {
    case UpmixPart::kNone:
      ol = l;
      orr = r;
      return;
    case UpmixPart::kFront:
      ol = l - centre;
      orr = r - centre;
      return;
    case UpmixPart::kCentre:
      ol = centre;
      orr = centre;
      return;
    case UpmixPart::kRear:
      ol = rear_l;
      orr = rear_r;
      return;
  }
}

void Upmix::process(std::span<float> stereo) noexcept {      // HUYSYNC_RT
  if (part_ == UpmixPart::kNone && fade_left_ == 0) return;  // bit-exact
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    const float l = stereo[i];
    const float r = stereo[i + 1];
    // The centre: the mid, as much as the two sides are alike.
    ll_ += smooth_ * (l * l - ll_);
    rr_ += smooth_ * (r * r - rr_);
    lr_ += smooth_ * (l * r - lr_);
    const float denom = std::sqrt(ll_ * rr_);
    const float alike = denom > 1e-12F ? std::clamp(lr_ / denom, 0.0F, 1.0F) : 0.0F;
    const float centre = alike * 0.5F * (l + r);
    // The rears: the side, low-passed, delayed, made different on each side.
    lp_ += lp_a_ * (0.5F * (l - r) - lp_);
    const float late = delay_[delay_at_];
    delay_[delay_at_] = lp_;
    delay_at_ = delay_at_ + 1 == delay_.size() ? 0 : delay_at_ + 1;
    const float rear_l = ap_left_.run(late);
    const float rear_r = -ap_right_.run(late);
    float nl = 0.0F;
    float nr = 0.0F;
    part_of(part_, l, r, rear_l, rear_r, centre, nl, nr);
    if (fade_left_ > 0) {
      float pl = 0.0F;
      float pr = 0.0F;
      part_of(from_, l, r, rear_l, rear_r, centre, pl, pr);
      const float w = static_cast<float>(fade_left_) / static_cast<float>(fade_len_);
      nl = w * pl + (1.0F - w) * nl;
      nr = w * pr + (1.0F - w) * nr;
      --fade_left_;
    }
    stereo[i] = nl;
    stereo[i + 1] = nr;
  }
}

}  // namespace huysync::dsp
