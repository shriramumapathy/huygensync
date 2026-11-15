// The frequency response of an output's chain, computed from its parameters: what the interfaces draw.
// Contract: chain_response_db is the gain, in decibels, that the crossover, the output's equaliser and the
// group's equaliser together give a steady tone of each frequency. Volume, the matrix and the limiter are
// not part of it. A bypassed equaliser counts as flat.
// Thread-safety: pure functions. Not real-time safe (log_spaced allocates).
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "huysync/dsp/output_chain.hpp"

namespace huysync::dsp {

// `n` frequencies from `lo` to `hi`, evenly spaced on a logarithmic axis.
std::vector<double> log_spaced(double lo, double hi, std::size_t n);

double eq_response_db(const EqSettings& eq, double hz, double rate) noexcept;
double crossover_response_db(const CrossoverSettings& crossover, double hz, double rate) noexcept;

// `db[i]` for `hz[i]`; the shorter of the two spans decides how many.
void chain_response_db(const ChainParams& params, double rate, std::span<const double> hz,
                       std::span<double> db) noexcept;

}  // namespace huysync::dsp
