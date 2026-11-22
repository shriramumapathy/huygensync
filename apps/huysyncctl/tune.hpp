// 'huysyncctl tune': setting each output's lag by ear, in the terminal. This header is the part with no
// terminal in it: keys in, API requests out, and a frame of text for a given size. All of it is pure and
// unit-tested; terminal.hpp does the raw-mode I/O and main.cpp connects the two to the daemon.
// "Lag" is the output's downstream latency (codec, radio, the earbud's own buffer): the one figure the
// computer cannot see, so it is the one a person sets.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"

namespace huysync::ctl {

enum class Key {
  kUp,
  kDown,
  kLess,      // lag down by one step
  kMore,      // lag up by one step
  kLessFast,  // five steps
  kMoreFast,
  kStep1,
  kStep2,
  kStep3,
  kStep4,
  kMute,
  kSolo,
  kZero,
  kUndo,
  kClick,
  kQuit,
};

// Turns the bytes a terminal sends (arrow escape sequences, letters) into keys; anything else is dropped.
std::vector<Key> decode_keys(std::string_view bytes);

struct TuneRequest {
  std::string method;
  api::Json params;
};

struct TuneOutput {
  std::string id;
  std::string name;
  std::string state;
  std::string lag_source;
  double lag_ms = 0.0;      // what the daemon uses now
  double initial_ms = 0.0;  // what it used when this output was first seen: 'undo' goes back to it
  double error_ms = 0.0;
  double queued_ms = 0.0;
  std::int64_t xruns = 0;
  bool muted = false;
  bool muted_here = false;          // muted from this screen: put back when it closes
  std::optional<double> target_ms;  // set by a key and not yet confirmed by the daemon
  bool unsent = false;
  std::int64_t hold_until_ms = 0;  // telemetry older than our own change is ignored until then
  std::deque<double> history;      // recent host-side errors, newest last
  [[nodiscard]] double shown_ms() const { return target_ms.value_or(lag_ms); }
};

class TuneModel {
 public:
  static constexpr double kMaxLagMs = 2000.0;
  static constexpr double kSteps[4] = {1.0, 5.0, 25.0, 100.0};

  void update(const api::Json& telemetry, std::int64_t now_ms);
  void on_key(Key key);
  // Selects an output by its position; out of range is ignored.
  void select(std::size_t output) {
    if (output < outputs_.size()) selected_ = output;
  }
  // Requests that are due. Lag changes are sent at most every 120 ms per output, so a held key does not
  // flood the daemon (each one is also written to its device database); the last value always goes out.
  std::vector<TuneRequest> take_requests(std::int64_t now_ms);
  // The daemon's answer to a request from take_requests: `error` is empty when it was accepted.
  void on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms);
  // What puts back the aids of this screen when it closes: outputs it muted are unmuted, and system audio
  // replaces the test ticks. Lag values stay; they are the point.
  [[nodiscard]] std::vector<TuneRequest> closing_requests() const;

  [[nodiscard]] const std::vector<TuneOutput>& outputs() const { return outputs_; }
  [[nodiscard]] std::size_t selected() const { return selected_; }
  [[nodiscard]] double step_ms() const { return kSteps[step_]; }
  [[nodiscard]] std::size_t step_index() const { return step_; }
  [[nodiscard]] bool quit() const { return quit_; }
  [[nodiscard]] const std::string& message() const { return message_; }
  [[nodiscard]] const api::Json& engine() const { return engine_; }
  [[nodiscard]] const api::Json& group() const { return group_; }

 private:
  void nudge(double delta_ms);
  void set_target(TuneOutput& o, double ms);
  void mute(TuneOutput& o, bool muted);
  void cycle_click();

  std::vector<TuneOutput> outputs_;
  std::vector<TuneRequest> immediate_;
  std::size_t selected_ = 0;
  std::size_t step_ = 2;
  int click_ = 0;  // 0: whatever was playing; 1: slow ticks; 2: fast ticks
  std::int64_t last_lag_send_ms_ = -1000;
  bool quit_ = false;
  std::string message_;
  api::Json engine_ = api::Json::object();
  api::Json group_ = api::Json::object();
};

// The lag that fills a lag bar: the smallest of a few round values that holds every output's lag.
double lag_bar_scale(const std::vector<TuneOutput>& outputs);
// Where an output's lag came from, in words.
const char* lag_source_text(const std::string& source);

// One full frame for a terminal of `cols` x `rows`, at most `rows` lines, no line wider than `cols`.
// With `color` false the frame holds no escape sequences at all.
std::string render_tune(const TuneModel& model, int cols, int rows, bool color);

}  // namespace huysync::ctl
