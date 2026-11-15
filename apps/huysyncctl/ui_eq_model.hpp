// 'huysyncctl ui', EQ screen: the part with no drawing in it. Telemetry and keys in, API requests out, and
// the response curve of what is on the screen. Pure and unit-tested; ui_view_eq.cpp draws it.
// The keys act on one equaliser at a time: the selected output's own, or the group's.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/dsp/biquad_eq.hpp"
#include "huysync/dsp/crossover.hpp"

#include "tune.hpp"

namespace huysync::ctl {

enum class EqTarget { kOutput, kGroup };

// One equaliser as the screen holds it: what the daemon has, or what a key set and the daemon has not
// confirmed yet.
struct EqEdit {
  std::vector<dsp::EqBand> bands;  // the bands in use, in the daemon's order
  bool bypass = false;
  bool bypassed_here = false;  // put back when the screen closes
  std::string preset = "flat";
  bool unsent = false;             // bands changed by a key and not sent yet
  bool changed = false;            // something was changed since the last take_requests
  std::int64_t hold_until_ms = 0;  // telemetry older than our own change is ignored until then
};

struct EqOutput {
  std::string id;
  std::string name;
  EqEdit eq;  // its hold also covers the crossover and the role
  dsp::CrossoverSettings crossover{};
  bool crossover_unsent = false;
  std::string role = "full";
};

class EqModel {
 public:
  static constexpr double kGainStepDb = 0.5;
  static constexpr int kFast = 5;

  // The outputs are the "devices" of the frame, in its order: the same list UiModel keeps.
  void update(const api::Json& telemetry, std::int64_t now_ms);
  // One key, as the bytes a terminal sends, for the output at position `output`. Unknown keys are dropped.
  void on_key(std::string_view token, std::size_t output);
  // The gain of the selected band, `steps` half decibels up; for a pointer's wheel.
  void adjust_gain(int steps, std::size_t output);
  void select_band(std::size_t band, std::size_t output);

  // Requests that are due. Values that change while a key is held go out at most every 60 ms.
  std::vector<TuneRequest> take_requests(std::int64_t now_ms);
  void on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms);
  // What ends the comparisons started here: an equaliser bypassed from this screen plays again.
  [[nodiscard]] std::vector<TuneRequest> closing_requests() const;

  [[nodiscard]] const std::vector<EqOutput>& outputs() const { return outputs_; }
  [[nodiscard]] const EqEdit& group() const { return group_; }
  [[nodiscard]] EqTarget target() const { return target_; }
  [[nodiscard]] std::size_t band() const { return band_; }
  [[nodiscard]] const std::string& message() const { return message_; }
  // The equaliser the keys act on; nullptr when the target is an output and there is none.
  [[nodiscard]] const EqEdit* edit(std::size_t output) const;
  // What the output at `output` plays of each frequency, in decibels: crossover, its equaliser and the
  // group's, as they are on the screen.
  [[nodiscard]] std::vector<double> response_db(std::size_t output, std::span<const double> hz) const;

 private:
  EqEdit* edit(std::size_t output);
  EqOutput* at(std::size_t output);
  void on_band_key(std::string_view token, EqEdit& e);
  void on_output_key(std::string_view token, EqOutput& o);
  void touch_bands(EqEdit& e);
  void send_edit(std::size_t output, const char* key, const api::Json& value);
  void cycle_preset(std::size_t output, int step);
  void toggle_bypass(std::size_t output);
  void paste(std::size_t output);

  std::vector<EqOutput> outputs_;
  EqEdit group_;
  EqTarget target_ = EqTarget::kOutput;
  std::size_t band_ = 0;
  std::optional<std::vector<dsp::EqBand>> clipboard_;
  std::vector<TuneRequest> immediate_;
  std::int64_t last_send_ms_ = -1000;
  std::string message_;
};

}  // namespace huysync::ctl
