#include "huysync/dsp/output_chain.hpp"

#include <algorithm>

namespace huysync::dsp {

OutputChain::OutputChain(const ChainConfig& config)
    : config_(config),
      nominal_ratio_(config.timeline_rate / config.device_rate),
      resampler_(make_resampler(
          config.quality, 2, nominal_ratio_,
          static_cast<std::size_t>(static_cast<double>(config.max_block_frames) * kMaxRatio) + 64)),
      upmix_(config.timeline_rate),
      mix_(config.timeline_rate),
      crossover_(config.timeline_rate),
      eq_(config.timeline_rate),
      hearing_(config.timeline_rate),
      group_eq_(config.timeline_rate),
      compressor_(config.timeline_rate),
      gain_(config.timeline_rate),
      fade_(config.timeline_rate, std::max(config.fade_in_ms, 1.0)),
      meter_(config.timeline_rate),
      dither_(config.device_bits, config.dither_seed),
      scratch_(resampler_->max_input_block() * 2) {
  resampler_->set_ratio(nominal_ratio_);
  reset(static_cast<double>(resampler_->lookahead()));
}

void OutputChain::set_params(const ChainParams& p) noexcept {
  params_ = p;
  upmix_.set(p.upmix);
  mix_.set(p.mix);
  crossover_.set(p.crossover);
  eq_.set(p.eq_bypass ? EqSettings{} : p.eq);
  hearing_.set(p.hearing);
  group_eq_.set(p.group_eq_bypass ? EqSettings{} : p.group_eq);
  compressor_.set(p.compressor);
  gain_.set_target(p.silent() ? 0.0F : p.gain * p.master_gain);
}

void OutputChain::fade_in() noexcept {
  if (config_.fade_in_ms <= 0.0) return;
  fade_.jump(0.0F);
  fade_.set_target(1.0F);
}

void OutputChain::set_ratio(double ratio) noexcept { resampler_->set_ratio(ratio); }

void OutputChain::reset(double initial_position) noexcept {
  resampler_->reset(initial_position);
  fetched_ = 0;
}

void OutputChain::render(std::span<float> out, InputFetcher& in) noexcept {
  std::size_t done = 0;
  const std::size_t total = out.size() / 2;
  while (done < total) {
    // Feed exactly what the remaining output needs, in blocks the resampler accepts.
    const std::size_t need = std::min(resampler_->input_needed(total - done), resampler_->max_input_block());
    std::span<float> block{scratch_.data(), need * 2};
    if (need > 0) {
      in.fetch(block);
      fetched_ += static_cast<std::int64_t>(need);
      upmix_.process(block);
      mix_.process(block);
      crossover_.process(block);
      eq_.process(block);
      hearing_.process(block);
      group_eq_.process(block);
      const float reduction = compressor_.process(block);
      gain_.process(block);
      fade_.process(block);
      const float limited = limiter_.process(block);
      meter_.process(block, limited, reduction);
    }
    const auto r = resampler_->process(block, out.subspan(done * 2));
    done += r.produced;
    if (r.produced == 0 && need == 0) break;  // cannot happen with a consistent resampler; never spin
  }
  if (done < total) std::fill(out.begin() + static_cast<std::ptrdiff_t>(done * 2), out.end(), 0.0F);
  dither_.process(out);
  // Nothing beyond full scale reaches a device: a float device would pass it on, an integer one wrap or
  // clip in a way of its own.
  for (float& v : out) v = std::clamp(v, -1.0F, 1.0F);
}

}  // namespace huysync::dsp
