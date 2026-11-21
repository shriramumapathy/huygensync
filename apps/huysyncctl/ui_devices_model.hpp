// 'huysyncctl ui', Devices screen: the part with no drawing in it. What device.list says, keys in, API
// requests out. The list is asked for when the screen opens, every few seconds while it is open, and at
// once when the daemon announces a device or a Bluetooth job. Pure and unit-tested; ui_view_devices.cpp
// draws it.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"

namespace huysync::ctl {

// One row: an output the daemon can play on, or a Bluetooth device it knows.
struct DeviceRow {
  enum class Kind { kOutput, kBluetooth } kind = Kind::kOutput;
  std::string id;  // the output id, or the Bluetooth address
  std::string name;
  std::string type;  // outputs: bluetooth, analog, hdmi, ...
  bool in_group = false;
  bool known = false;  // the group had it before: it joins again by itself
  bool paired = false;
  bool trusted = false;
  bool connected = false;
  bool audio_sink = true;
  std::optional<int> battery;
  std::optional<int> rssi;
  std::string codec;                // Bluetooth: the codec it plays now ("sbc", "aac", ...), when known
  std::vector<std::string> codecs;  // and the ones it can be switched to
  std::string codec_reason;         // codec policy auto: why the daemon chose it
};

class DevicesModel {
 public:
  static constexpr std::int64_t kRefreshMs = 3000;

  // The screen opened or closed: open, it asks for the list now and then every kRefreshMs.
  void set_visible(bool visible);
  // A device.list reply.
  void on_list(const api::Json& result);
  // An 'event' notification: devices, the group and Bluetooth jobs make the list stale.
  void on_event(const api::Json& event);
  // What telemetry says about the group (auto_join).
  void on_group(const api::Json& group);
  void on_key(std::string_view token);
  void select(std::size_t row);

  std::vector<TuneRequest> take_requests(std::int64_t now_ms);
  void on_reply(const TuneRequest& request, const std::string& error);

  [[nodiscard]] const std::vector<DeviceRow>& rows() const { return rows_; }
  [[nodiscard]] std::size_t selected() const { return selected_; }
  [[nodiscard]] bool scanning() const { return scanning_; }
  [[nodiscard]] bool auto_join() const { return auto_join_; }
  [[nodiscard]] bool codecs_auto() const { return codecs_auto_; }
  [[nodiscard]] bool self_heal() const { return self_heal_; }
  [[nodiscard]] bool loaded() const { return loaded_; }
  [[nodiscard]] const std::string& message() const { return message_; }

 private:
  void act(std::string_view action);
  void bluetooth(const DeviceRow& r, const char* op);
  // Asks for the next codec the selected speaker offers, after the one it plays.
  void next_codec(const DeviceRow& r);

  std::vector<DeviceRow> rows_;
  std::size_t selected_ = 0;
  std::vector<TuneRequest> immediate_;
  bool visible_ = false;
  bool stale_ = true;
  bool loaded_ = false;
  bool scanning_ = false;
  bool auto_join_ = true;
  bool codecs_auto_ = false;
  bool self_heal_ = false;
  std::int64_t last_list_ms_ = -kRefreshMs;
  std::string message_;
};

}  // namespace huysync::ctl
