// MixSource: several sources played at once, each with its own gain, and optionally ducking: while one of
// them (the voice, a microphone) is above a threshold, the others are turned down by a set depth, with an
// attack and a release. Music drops while someone speaks into the microphone, and comes back after.
// Contract: every child must run at the timeline rate (48 kHz); each is converted to float stereo and the
// output is the sum of child x gain (x the ducking gain for the ones that are not the voice). A child that
// delivers less than asked (a live one between bursts) contributes silence for the rest of that block;
// one that ended stays silent. The mix ends when every child has ended. The mix is live if any child is.
// Thread-safety: read() on the ingest thread; the control block (gains) from any thread. read() is
// real-time safe apart from the children's own reads: everything is allocated in create().
#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

struct DuckSettings {
  bool enabled = false;
  std::size_t voice = 0;        // which child is the voice
  float threshold_db = -40.0F;  // the voice counts as speaking above this (peak, dBFS)
  float depth_db = -12.0F;      // how far the others go down, -60..0
  float attack_ms = 20.0F;      // 1..1000
  float release_ms = 500.0F;    // 10..5000
};
Status validate(const DuckSettings& d, std::size_t children);

// Shared between the mix (which reads it) and the API (which sets it), so a gain can be changed while the
// engine owns the source, and setting one after the source is gone is harmless.
class MixControl {
 public:
  explicit MixControl(const std::vector<float>& gains);
  void set_gain(std::size_t child, float gain) noexcept;
  [[nodiscard]] float gain(std::size_t child) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return gains_.size(); }
  // The ducking gain the mix applies now (linear), for display.
  [[nodiscard]] float duck_gain() const noexcept { return duck_.load(std::memory_order_relaxed); }
  void publish_duck(float g) noexcept { duck_.store(g, std::memory_order_relaxed); }

 private:
  std::vector<std::atomic<float>> gains_;
  std::atomic<float> duck_{1.0F};
};

class MixSource final : public source::AudioSource {
 public:
  static constexpr std::size_t kMaxChildren = 8;
  static constexpr std::size_t kBlockFrames = 1024;

  static Result<std::unique_ptr<MixSource>> create(std::vector<std::unique_ptr<source::AudioSource>> children,
                                                   std::shared_ptr<MixControl> control,
                                                   DuckSettings duck = {});

  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;  // HUYSYNC_RT
  void interrupt() noexcept override;

 private:
  struct Child {
    std::unique_ptr<source::AudioSource> source;
    std::vector<std::byte> bytes;  // one block of the child's own format, plus a partial frame
    std::size_t held = 0;          // bytes in `bytes`
    std::vector<float> samples;    // its channels, as float
    std::vector<float> stereo;     // this block, stereo; zero where it delivered nothing
    bool ended = false;
  };
  MixSource() = default;
  // Fills child.stereo with up to `frames` frames; the rest is silence. HUYSYNC_RT
  void pull(Child& c, std::size_t frames, Duration timeout) noexcept;
  float duck_step(float voice_peak) noexcept;  // HUYSYNC_RT

  source::SourceInfo info_;
  std::vector<Child> children_;
  std::shared_ptr<MixControl> control_;
  DuckSettings duck_{};
  double detector_ = 0.0;      // the voice's peak envelope, linear
  double reduction_db_ = 0.0;  // the ducking now, <= 0
  double attack_coef_ = 0.0;
  double release_coef_ = 0.0;
  double detector_release_ = 0.0;
  std::vector<float> mix_;
};

}  // namespace huysync::sources
