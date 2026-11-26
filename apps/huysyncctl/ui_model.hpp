// 'huysyncctl ui': the full-screen terminal interface. This header is the part with no terminal and no
// drawing in it: telemetry and keys in, API requests out. It is pure and unit-tested; ui_view.hpp draws it
// and ui_app.hpp connects the two to a terminal and the daemon.
// Sections, as the terminal board draws them (Tab, 1 to 6, F1 to F6): Now (how in sync the zone is, what
// plays, every speaker with its lane; Enter opens the selected speaker's details: volume, balance, matrix,
// polarity, mute, solo, with meters and a spectrum), Speakers (outputs and Bluetooth devices: add, remove,
// find, pair, connect; ui_devices_model.hpp), Sound (the equaliser and crossover of each output and the
// group's equaliser, ui_eq_model.hpp; s applies the next scene), Room (calibration and room correction),
// Tune (the lag of each output, by ear: the model of 'huysyncctl tune') and System (health, ownership,
// latency, resampler, source, zones; ui_panels_model.hpp).
// ':' opens a command line that takes every 'huysyncctl' command (ui_command_model.hpp).
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"
#include "ui_command_model.hpp"
#include "ui_devices_model.hpp"
#include "ui_eq_model.hpp"
#include "ui_form_model.hpp"
#include "ui_panels_model.hpp"
#include "ui_sound_model.hpp"

namespace huysync::ctl {

// Members of a telemetry frame, read without trusting their types.
double json_number(const api::Json& j, const char* key, double fallback = 0.0);
std::string json_text(const api::Json& j, const char* key, std::string fallback = {});
api::Json json_object(const api::Json& j, const char* key);

// The six sections of the terminal board (Tab, 1 to 6, F1 to F6), and the selected speaker's details
// (Enter on Now), which is not a section of its own.
enum class UiScreen { kHome, kSpeakers, kSound, kWatch, kRoom, kTune, kSettings, kMixer };
inline constexpr std::size_t kUiTabs = 7;
std::string_view to_string(UiScreen screen);

// What the left and right keys change on the Mixer screen.
enum class MixControl { kVolume, kBalance, kLL, kLR, kRL, kRR };
inline constexpr std::size_t kMixControls = 6;

struct UiOutput {
  std::string id;
  std::string name;
  std::string state;
  std::string route;
  std::string lag_source;
  // Settings: what the daemon has, or what a key set here and the daemon has not confirmed yet.
  double gain = 1.0;
  double balance = 0.0;
  std::array<double, 4> matrix{1.0, 0.0, 0.0, 1.0};  // ll, lr, rl, rr
  bool muted = false;
  bool solo = false;
  bool inverted = false;
  // Measurements.
  std::array<double, 2> peak_db{-120.0, -120.0};
  std::array<double, 2> rms_db{-120.0, -120.0};
  std::array<double, 2> peak_hold_db{-120.0, -120.0};  // the highest recent peak, falling slowly
  double limiter_db = 0.0;
  std::vector<double> spectrum_db;
  double error_ms = 0.0;
  double queued_ms = 0.0;
  double lag_ms = 0.0;
  double trim_ppm = 0.0;
  double rate_hz = 0.0;
  int battery = -1;  // percent; -1: mains, or not reported
  std::int64_t xruns = 0;
  std::int64_t resyncs = 0;
  std::int64_t reconnects = 0;
  std::deque<double> history;  // recent host-side sync errors, newest last
  // Bookkeeping for changes made here.
  unsigned unsent = 0;             // bits of UiModel::kVolumeBit ...: values set by a key and not sent yet
  bool changed = false;            // something was changed since the last take_requests
  std::int64_t hold_until_ms = 0;  // telemetry older than our own change is ignored until then
  bool soloed_here = false;        // put back when the screen closes
};

class UiModel {
 public:
  static constexpr unsigned kVolumeBit = 1U;
  static constexpr unsigned kBalanceBit = 2U;
  static constexpr unsigned kMatrixBit = 4U;
  static constexpr double kMaxGain = 4.0;     // the API's limit, +12 dB
  static constexpr double kSilentDb = -60.0;  // below this a volume is shown and sent as silence
  static constexpr double kVolumeStepDb = 1.0;
  static constexpr double kMixStep = 0.05;  // balance and matrix cells
  static constexpr int kFast = 5;           // steps taken with Shift held

  void update(const api::Json& telemetry, std::int64_t now_ms);
  // Keys, as the bytes a terminal sends. Unknown bytes are dropped.
  void on_input(std::string_view bytes);
  // The same actions for a pointer.
  void show(UiScreen screen);
  void select(std::size_t output);
  void focus(MixControl control);
  // Changes what the current screen adjusts by `steps`: the focused control on the Mixer, the lag on Tune,
  // the group's volume on Now, the gain of the selected band on Sound.
  void adjust(int steps);
  void toggle_mute();
  void toggle_solo();
  void toggle_polarity();
  void adjust_master(int steps);
  void select_band(std::size_t band);

  // Requests that are due. Values that change while a key is held go out at most every 60 ms.
  std::vector<TuneRequest> take_requests(std::int64_t now_ms);
  // The daemon's answer to a request from take_requests: `error` is empty when it was accepted.
  void on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms);
  // The result of an accepted request, for the screens that read one (Devices reads device.list).
  void on_result(const TuneRequest& request, const api::Json& result);
  // The params of an 'event' notification from the daemon.
  void on_event(const api::Json& event);
  // What puts back the aids of this interface when it closes: solos set here, and what Tune put in place.
  [[nodiscard]] std::vector<TuneRequest> closing_requests() const;

  [[nodiscard]] UiScreen screen() const { return screen_; }
  [[nodiscard]] const std::vector<UiOutput>& outputs() const { return outputs_; }
  [[nodiscard]] std::size_t selected() const { return selected_; }
  [[nodiscard]] MixControl control() const { return control_; }
  [[nodiscard]] double master_gain() const { return master_; }
  [[nodiscard]] bool quit() const { return quit_; }
  // The overlay with every key of the screen in front ('?' opens and closes it; Esc closes it).
  [[nodiscard]] bool keys_open() const { return keys_open_; }
  [[nodiscard]] const std::string& message() const;
  [[nodiscard]] const api::Json& engine() const { return engine_; }
  [[nodiscard]] const api::Json& group() const { return group_; }
  [[nodiscard]] const std::vector<double>& spectrum_hz() const { return spectrum_hz_; }
  // How far apart the speakers were over the last minute: the worst of each half second, the newest last.
  [[nodiscard]] const std::deque<double>& spread_history() const { return spread_history_; }
  [[nodiscard]] const TuneModel& tune() const { return tune_; }
  [[nodiscard]] const EqModel& eq() const { return eq_; }
  [[nodiscard]] const DevicesModel& devices() const { return devices_; }
  [[nodiscard]] const SoundModel& sound() const { return sound_; }
  // The key an action of the dashboard has now (the daemon's shortcut table; the default until it answers).
  [[nodiscard]] std::string shortcut(std::string_view action, std::string_view fallback) const;
  [[nodiscard]] const CommandLine& command() const { return command_; }
  // A section's further actions (o): the list, a form, its reply.
  [[nodiscard]] const FormModel& form() const { return form_; }
  [[nodiscard]] const RoomModel& room() const { return room_; }
  [[nodiscard]] const SystemModel& system_panel() const { return system_; }
  [[nodiscard]] const WatchModel& watch() const { return watch_; }
  [[nodiscard]] const std::string& zone() const { return zone_; }
  // x pressed once on Now: the next x removes the selected speaker from the zone.
  [[nodiscard]] bool confirming_remove() const { return confirm_remove_; }
  void open_command_line() { command_.open(); }
  // A zone asked for from the command line ('use') or the System screen ('w'), once. The caller points
  // the link at it and then calls enter_zone.
  std::optional<std::string> take_zone();
  // A theme asked for from the command line ('theme NAME'), once.
  std::optional<std::string> take_theme() { return command_.take_theme(); }
  // Starts over in another zone: nothing of the old one stays; the screen and the command line do.
  void enter_zone(const std::string& zone);
  void zone_refused(const std::string& zone, const std::string& why) {
    message_ = "zone " + zone + ": " + why;
  }
  void select_device(std::size_t row) { devices_.select(row); }

  // A linear gain as decibels, never below kSilentDb.
  static double gain_to_db(double gain);
  // The gain `steps` decibel steps away from `gain`: silence below kSilentDb, never above kMaxGain.
  static double step_gain(double gain, int steps);

 private:
  void on_token(std::string_view token);
  bool on_global(std::string_view token);
  void on_mixer_key(std::string_view token);
  void on_eq_key(std::string_view token);
  bool on_now_key(std::string_view token);
  void adjust_control(UiOutput& o, int steps);
  void reset_control(UiOutput& o);
  void cycle_route(UiOutput& o);
  void send_now(UiOutput& o, const char* method, const char* key, const api::Json& value);
  void sync_selection();
  UiOutput* current();

  UiScreen screen_ = UiScreen::kHome;
  bool confirm_remove_ = false;  // x on Now asks once, x again removes
  MixControl control_ = MixControl::kVolume;
  std::vector<UiOutput> outputs_;
  std::size_t selected_ = 0;
  std::vector<TuneRequest> immediate_;
  // Shortcuts: action -> {default key, key now}, from shortcuts.get; asked for at the start and when they
  // change.
  std::map<std::string, std::pair<std::string, std::string>> shortcuts_;
  bool shortcuts_stale_ = false;  // ui_app asks once at the start; a shortcuts_changed event asks again
  // A dashboard key as the sound model knows it: a changed key becomes its action's default; a default key
  // that moved elsewhere does nothing.
  [[nodiscard]] std::string translate_shortcut(std::string_view token) const;
  double master_ = 1.0;
  bool master_unsent_ = false;
  bool master_changed_ = false;
  std::int64_t master_hold_until_ms_ = 0;
  std::int64_t last_send_ms_ = -1000;
  std::int64_t last_update_ms_ = -1;
  bool quit_ = false;
  bool keys_open_ = false;
  std::string message_;
  api::Json engine_ = api::Json::object();
  api::Json group_ = api::Json::object();
  std::vector<double> spectrum_hz_;
  std::deque<double> spread_history_;
  std::int64_t spread_at_ms_ = 0;
  TuneModel tune_;
  EqModel eq_;
  DevicesModel devices_;
  SoundModel sound_;
  CommandLine command_;
  FormModel form_;
  RoomModel room_;
  SystemModel system_;
  WatchModel watch_;
  std::string zone_ = "main";
};

}  // namespace huysync::ctl
