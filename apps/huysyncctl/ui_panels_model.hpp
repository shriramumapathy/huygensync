// 'huysyncctl ui', the Room and System screens. Each asks the daemon for what it shows (as the CLI prints
// it: render) when it comes to the front and when an event says it changed, and turns keys into requests.
// Room: c calibrate the group, v verify the selected output, x stop the running calibration, m measure the
// room, a apply the proposal, u undo it, r read again.
// System: d run the health check, t take the outputs over, g give them back, j next headphone-jack route,
// l next latency mode, e next resampler quality, s stop the source, w talk to the next zone, r read again.
// Pure and unit-tested. Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"

namespace huysync::ctl {

// What a panel screen shows: one block of text per method it reads, in order.
class PanelModel {
 public:
  void set_visible(bool visible);
  void on_reply(const TuneRequest& request, const std::string& error);
  void on_result(const TuneRequest& request, const api::Json& result);
  std::vector<TuneRequest> take_requests();

  [[nodiscard]] const std::string& message() const { return message_; }
  // The text read for `method`, line by line; empty until it arrived.
  [[nodiscard]] std::vector<std::string> block(const std::string& method) const;

 protected:
  explicit PanelModel(std::vector<std::string> reads) : reads_(std::move(reads)) {}
  void refresh() { stale_ = true; }
  void send(std::string method, api::Json params, std::string saying);
  [[nodiscard]] bool visible() const { return visible_; }
  // Hooks for the screens: a result they read more of than its text, a refusal of a read.
  virtual void on_read(const std::string& /*method*/, const api::Json& /*result*/) {}
  virtual std::optional<std::string> on_refused_read(const std::string& /*method*/,
                                                     const std::string& /*error*/) {
    return std::nullopt;
  }

  std::string message_;

 public:
  virtual ~PanelModel() = default;
  PanelModel(const PanelModel&) = default;
  PanelModel& operator=(const PanelModel&) = default;

 private:
  std::vector<std::string> reads_;
  std::map<std::string, std::string> text_;
  std::vector<TuneRequest> immediate_;
  bool visible_ = false;
  bool stale_ = true;
};

class RoomModel final : public PanelModel {
 public:
  RoomModel() : PanelModel({"calibration.report", "room.proposal"}) {}
  // `selected` is the output chosen on the other screens (its id), for verify.
  bool on_key(std::string_view token, const std::string& selected);
  void on_event(const api::Json& event);
  [[nodiscard]] std::int64_t running_job() const { return job_; }
  [[nodiscard]] bool has_proposal() const { return proposal_; }
  // The last calibration and room measurement as the daemon sent them; empty objects until read.
  [[nodiscard]] const api::Json& report() const { return report_; }
  [[nodiscard]] const api::Json& proposal() const { return proposal_json_; }

 private:
  void on_read(const std::string& method, const api::Json& result) override;
  std::optional<std::string> on_refused_read(const std::string& method, const std::string& error) override;
  std::int64_t job_ = 0;  // the calibration or room job running, 0 when none
  bool proposal_ = false;
  api::Json report_ = api::Json::object();
  api::Json proposal_json_ = api::Json::object();
};

class SystemModel final : public PanelModel {
 public:
  static constexpr const char* kLatencyModes[] = {"low", "balanced", "safe"};
  static constexpr const char* kQualities[] = {"fast", "balanced", "best"};
  static constexpr const char* kJackRoutes[] = {"auto", "speakers", "headphones", "both"};

  // state.get is read for the settings the keys step through; it is not shown.
  SystemModel()
      : PanelModel(
            {"system.doctor", "ownership.get", "zone.list", "source.list", "engine.status", "state.get"}) {}
  bool on_key(std::string_view token);
  [[nodiscard]] const std::string& latency_mode() const { return latency_mode_; }
  [[nodiscard]] const std::string& quality() const { return quality_; }
  [[nodiscard]] const std::string& jack_route() const { return jack_route_; }
  void on_event(const api::Json& event);
  // The zone the 'w' key asked for, once.
  std::optional<std::string> take_zone();
  void set_zone(std::string zone) { zone_ = std::move(zone); }
  [[nodiscard]] const std::string& zone() const { return zone_; }
  [[nodiscard]] const std::vector<std::string>& zones() const { return zones_; }
  // What was read, as the daemon sent it: drawn as cards, never as the CLI's text.
  [[nodiscard]] const api::Json& doctor() const { return doctor_; }
  [[nodiscard]] const api::Json& ownership() const { return ownership_; }
  [[nodiscard]] const api::Json& zone_list() const { return zone_list_; }
  [[nodiscard]] const api::Json& engine_status() const { return engine_status_; }
  [[nodiscard]] const api::Json& sources() const { return sources_; }

 private:
  void on_read(const std::string& method, const api::Json& result) override;
  std::string zone_ = "main";
  std::vector<std::string> zones_;
  std::optional<std::string> next_zone_;
  std::string latency_mode_;
  std::string quality_;
  std::string jack_route_;
  api::Json doctor_ = api::Json::object();
  api::Json ownership_ = api::Json::object();
  api::Json zone_list_ = api::Json::object();
  api::Json engine_status_ = api::Json::object();
  api::Json sources_ = api::Json::object();
};

// Watch: the video open, where its picture plays, and the keys that steer it. space plays or pauses, the
// left and right arrows go 10 s back or on, n shows the picture on the next place it can play, , and . make
// that place's picture delay 10 ms shorter or longer, x stops and closes. Opening a file is 'w' in the
// screen's actions ('o'), which asks for its path. The position comes with telemetry (on_telemetry).
class WatchModel final : public PanelModel {
 public:
  WatchModel() : PanelModel({"state.get", "watch.targets"}) {}
  bool on_key(std::string_view token);
  void on_event(const api::Json& event);
  void on_telemetry(const api::Json& watch);
  [[nodiscard]] const api::Json& state() const { return state_; }
  [[nodiscard]] const api::Json& targets() const { return targets_; }
  [[nodiscard]] double position_s() const { return position_s_; }
  [[nodiscard]] bool playing() const { return playing_; }

 private:
  void on_read(const std::string& method, const api::Json& result) override;
  api::Json state_ = api::Json::object();
  api::Json targets_ = api::Json::array();
  double position_s_ = 0.0;
  bool playing_ = false;
};

}  // namespace huysync::ctl
