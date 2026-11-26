// Internal: reads the current source, reassembles whole frames from arbitrary byte counts (finding 13),
// converts to float stereo, resamples to the timeline rate and writes the ring.
//   pulled source: keeps the ring `lead` ahead of the schedule's ingest position.
//   live source:   writes what arrives; the IngestRateController trims the resampler so the fill stays at
//                  its target. This is the one place source-clock error is absorbed.
// Switching sources while playing fades the old one out over 10 ms and the new one in over 10 ms, so a
// switch never clicks. A live old source that stops delivering is cut after 50 ms.
// Sources are handed over through a queue; the replaced one goes back through another queue so it is
// destroyed on the control thread, not here.
// Thread-safety: tick()/run() on the ingest thread; offer()/take_retired() on the control thread.
// Real-time safe: tick() apart from the source read, which may block up to its timeout.
#pragma once

#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

#include "huysync/dsp/loudness.hpp"
#include "huysync/dsp/resampler.hpp"
#include "huysync/dsp/voice.hpp"
#include "huysync/source/audio_source.hpp"
#include "huysync/sync/ingest_rate_controller.hpp"
#include "huysync/timeline/timeline_ring.hpp"
#include "huysync/util/clock.hpp"
#include "huysync/util/seqlock.hpp"
#include "huysync/util/spsc_queue.hpp"

#include "output_channel.hpp"

namespace huysync::engine::detail {

struct SourceSlot {
  std::unique_ptr<source::AudioSource> source;
  std::unique_ptr<dsp::Resampler> resampler;
};

struct IngestStatus {
  bool active = false;
  bool end_of_stream = false;
  double fill_ms = 0.0;
  double trim = 0.0;
  double loudness_lufs = 0.0;  // the source's loudness as the normaliser estimates it
  double loudness_gain_db = 0.0;
  // Where the current source's frame 0 sits on the time line (frames written from it so far, counted back
  // from the write position): true across a skip, new with each source. Watch reads the media time heard
  // from it. False until the source's first frame is written.
  bool anchored = false;
  double anchor = 0.0;
};

class IngestWorker {
 public:
  static constexpr std::size_t kBlockFrames = 1024;

  IngestWorker(timeline::TimelineRing& ring, const util::SeqLock<ScheduleState>& schedule, util::Clock& clock,
               Duration lead, sync::IngestControllerConfig controller);

  // Control side. Builds the resampler for the source's format (allocation happens here).
  Status offer(std::unique_ptr<source::AudioSource> src);
  std::optional<SourceSlot> take_retired();

  void tick(Duration read_timeout);  // HUYSYNC_RT (except the source read)
  void run(const std::stop_token& stop, Duration period);
  void wake() noexcept;
  [[nodiscard]] IngestStatus status() const noexcept { return status_.load(); }
  // Control side; taken over by the ingest thread on its next tick.
  void set_loudness(const dsp::LoudnessSettings& s) noexcept { loudness_.store(s); }
  void set_voice(const dsp::VoiceSettings& s) noexcept { voice_settings_.store(s); }

 private:
  void adopt() noexcept;
  void swap_to_pending() noexcept;
  void reset_for_current() noexcept;
  // Applies the fade envelopes to `frames` resampled frames in out_. Returns how many to write.
  std::size_t apply_fades(std::size_t frames) noexcept;
  // Reads up to `max_frames` source frames, converts and resamples them into the ring.
  std::size_t pump(std::size_t max_frames, Duration timeout) noexcept;

  timeline::TimelineRing& ring_;
  const util::SeqLock<ScheduleState>& schedule_;
  util::Clock& clock_;
  Duration lead_;
  sync::IngestRateController controller_;
  std::unique_ptr<util::Waiter> waiter_;
  util::SpscQueue<SourceSlot> incoming_{4};
  util::SpscQueue<SourceSlot> retired_{8};
  static constexpr std::size_t kFadeFrames = 480;  // 10 ms
  static constexpr Duration kMaxFadeWait = std::chrono::milliseconds(50);
  SourceSlot current_;
  SourceSlot pending_;
  std::size_t fade_out_left_ = 0;
  std::size_t fade_in_left_ = 0;
  TimePoint fade_started_{};
  bool eos_ = false;
  std::int64_t written_ = 0;  // frames written to the ring from the current source
  bool live_ = false;
  bool resync_live_ = true;
  double nominal_ratio_ = 1.0;
  TimePoint last_tick_{};
  std::vector<std::byte> bytes_;  // raw bytes, may hold a partial frame between reads
  std::size_t bytes_held_ = 0;
  std::vector<float> samples_;  // source channels, float
  std::vector<float> stereo_;   // timeline-rate input to the resampler
  std::vector<float> out_;      // resampled frames for the ring
  util::SeqLock<IngestStatus> status_;
  util::SeqLock<dsp::LoudnessSettings> loudness_;
  dsp::LoudnessNormalizer normalizer_;  // on everything written to the ring, after the fades
  util::SeqLock<dsp::VoiceSettings> voice_settings_;
  dsp::VoiceProcessor voice_;  // dialogue and mono, after the normaliser
};

}  // namespace huysync::engine::detail
