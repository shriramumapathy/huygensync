// Home Assistant over MQTT (P27), the part with no network in it: what HuygenSync looks like to Home
// Assistant (its discovery messages), what each entity reads now (state messages), and what a command
// from Home Assistant asks the API to do.
//   number  volume (0-100 %)                  select  scene, zone
//   switch  night mode, sleep (30 min), each speaker's mute
//   sensor  sync spread (ms), each speaker's battery (%) and health
// Topics: <prefix>/<component>/<node>/<object>/config for discovery; huysync/<node>/... for state and
// commands ("/set"); huysync/<node>/status is "online", or "offline" (the will) when HuygenSync goes.
// Thread-safety: pure functions.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"

namespace huysync::backends::mqtt {

struct HaNames {
  std::string node = "huysync";
  std::string prefix = "homeassistant";
  [[nodiscard]] std::string base() const { return "huysync/" + node; }
};

struct HaSpeaker {
  std::string id;
  std::string name;
  bool muted = false;
  std::optional<double> battery;
  std::string health;
};

struct HaSnapshot {
  double volume = 0.0;  // the group's, linear
  bool night = false;
  double sleep_minutes = 0.0;
  std::string scene;
  std::vector<std::string> scenes;
  std::string zone = "main";
  std::vector<std::string> zones{"main"};
  double skew_ms = 0.0;
  std::vector<HaSpeaker> speakers;
};

// From the API's answers to state.get, group.list, scene.list and zone.list (any may be missing).
HaSnapshot snapshot_from(const api::Json& state, const api::Json& group_list, const api::Json& scenes,
                         const api::Json& zones);

struct HaMessage {
  std::string topic;
  std::string payload;
  bool retain = true;
};

std::vector<HaMessage> discovery(const HaSnapshot& s, const HaNames& n);
std::vector<HaMessage> states(const HaSnapshot& s, const HaNames& n);
// The topics to subscribe to for commands.
std::vector<std::string> command_filters(const HaNames& n);

// A command: an API request ({"method", "params"}), or a zone to talk to from now on.
struct HaCommand {
  std::optional<api::Json> request;
  std::optional<std::string> zone;
};
std::optional<HaCommand> command(std::string_view topic, std::string_view payload, const HaSnapshot& s,
                                 const HaNames& n);

// A speaker id as an MQTT topic level and Home Assistant object id: [a-z0-9_] only.
std::string slug(std::string_view id);

}  // namespace huysync::backends::mqtt
