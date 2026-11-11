// Optional Resampler backed by libsamplerate (BSD-2-Clause).
// Contract: same as huysync::dsp::Resampler, with one caveat: libsamplerate does not expose its internal
// phase, so position() is integrated from the ratios used (exact for the ratio sequence) and does not
// include the filter's constant group delay. Every output using this adapter shares that constant, so it
// cancels between outputs that all use it; do not mix it with the built-in resampler in one group.
// Thread-safety and real-time safety: as the interface; src_process does not allocate.
#pragma once

#include <memory>

#include "huysync/dsp/resampler.hpp"

namespace huysync::backends::samplerate {

std::unique_ptr<dsp::Resampler> make_samplerate_resampler(dsp::ResamplerQuality quality,
                                                          std::uint32_t channels, std::size_t max_block);

}  // namespace huysync::backends::samplerate
