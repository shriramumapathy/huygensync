#include "home_assistant.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace huysync::backends::mqtt {
namespace {

using api::Json;

constexpr double kSleepMinutes = 30.0;

Json device(const HaNames& n) {
  return Json{{"identifiers", Json::array({"huysync_" + n.node})},
              {"name", "HuygenSync"},
              {"manufacturer", "HuygenSync"}};
}

HaMessage config(const HaNames& n, std::string_view component, const std::string& object, Json body) {
  body["unique_id"] = n.node + "_" + object;
  body["object_id"] = n.node + "_" + object;
  body["availability_topic"] = n.base() + "/status";
  body["device"] = device(n);
  return {n.prefix + "/" + std::string(component) + "/" + n.node + "/" + object + "/config", api::dump(body),
          true};
}

std::string on_off(bool b) { return b ? "ON" : "OFF"; }

std::string number_text(double v, int decimals) {
  if (decimals == 0) return api::dump(Json(static_cast<long long>(std::llround(v))));  // "42", not "42.0"
  const double scale = std::pow(10.0, decimals);
  return api::dump(Json(std::round(v * scale) / scale));
}

}  // namespace

std::string slug(std::string_view id) {
  std::string out;
  for (const char c : id) {
    const auto u = static_cast<unsigned char>(c);
    out += std::isalnum(u) ? static_cast<char>(std::tolower(u)) : '_';
  }
  return out.substr(0, 64);
}

HaSnapshot snapshot_from(const Json& state, const Json& group_list, const Json& scenes, const Json& zones) {
  HaSnapshot s;
  // Any of the answers may be missing (not here yet) or not what was expected: take what is there.
  const auto object = [](const Json& j, const char* key) {
    return j.is_object() && j.contains(key) && j[key].is_object() ? j[key] : Json::object();
  };
  const auto array = [](const Json& j, const char* key) {
    return j.is_object() && j.contains(key) && j[key].is_array() ? j[key] : Json::array();
  };
  const auto number = [](const Json& j, const char* key, double d) {
    return j.is_object() && j.contains(key) && j[key].is_number() ? j[key].get<double>() : d;
  };
  const auto flag = [](const Json& j, const char* key) {
    return j.is_object() && j.contains(key) && j[key].is_boolean() && j[key].get<bool>();
  };
  const auto text = [](const Json& j, const char* key, std::string d) {
    return j.is_object() && j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : d;
  };
  const Json engine = object(state, "engine");
  const Json group = object(state, "group");
  s.volume = number(engine, "volume", 0.0);
  s.night = flag(group, "night");
  s.sleep_minutes = number(group, "sleep_minutes", 0.0);
  s.scene = text(object(group, "scene"), "current", "");
  s.zone = text(state, "zone", "main");
  const Json outputs = object(state, "outputs");
  for (const auto& [id, o] : outputs.items())
    s.speakers.push_back({id, text(o, "name", id), flag(o, "muted"), std::nullopt, ""});
  if (group_list.is_object()) {
    const Json sync = object(object(group_list, "group"), "sync");
    if (sync.contains("skew_ms") && sync["skew_ms"].is_number()) s.skew_ms = sync["skew_ms"].get<double>();
    for (const auto& m : array(group_list, "members")) {
      if (!m.is_object() || !m.contains("id") || !m["id"].is_string()) continue;
      const std::string id = m["id"].get<std::string>();
      for (auto& sp : s.speakers) {
        if (sp.id != id) continue;
        if (m.contains("battery") && m["battery"].is_number()) sp.battery = m["battery"].get<double>();
        const Json health = object(m, "health");
        if (health.contains("rating") && health["rating"].is_string())
          sp.health = health["rating"].get<std::string>();
      }
    }
  }
  for (const auto& sc : array(scenes, "scenes")) {
    if (sc.is_object() && sc.contains("name") && sc["name"].is_string())
      s.scenes.push_back(sc["name"].get<std::string>());
  }
  if (const Json zs = array(zones, "zones"); !zs.empty()) {
    s.zones.clear();
    for (const auto& z : zs) {
      if (z.is_object() && z.contains("name") && z["name"].is_string())
        s.zones.push_back(z["name"].get<std::string>());
    }
  }
  return s;
}

std::vector<HaMessage> discovery(const HaSnapshot& s, const HaNames& n) {
  const std::string b = n.base();
  std::vector<HaMessage> out;
  out.push_back(config(n, "number", "volume",
                       Json{{"name", "Volume"},
                            {"command_topic", b + "/volume/set"},
                            {"state_topic", b + "/volume/state"},
                            {"min", 0},
                            {"max", 100},
                            {"step", 1},
                            {"unit_of_measurement", "%"}}));
  out.push_back(config(
      n, "switch", "night",
      Json{
          {"name", "Night mode"}, {"command_topic", b + "/night/set"}, {"state_topic", b + "/night/state"}}));
  out.push_back(config(n, "switch", "sleep",
                       Json{{"name", "Sleep timer"},
                            {"command_topic", b + "/sleep/set"},
                            {"state_topic", b + "/sleep/state"}}));
  out.push_back(config(n, "select", "scene",
                       Json{{"name", "Scene"},
                            {"command_topic", b + "/scene/set"},
                            {"state_topic", b + "/scene/state"},
                            {"options", s.scenes.empty() ? Json::array({""}) : Json(s.scenes)}}));
  out.push_back(config(n, "select", "zone",
                       Json{{"name", "Zone"},
                            {"command_topic", b + "/zone/set"},
                            {"state_topic", b + "/zone/state"},
                            {"options", Json(s.zones)}}));
  out.push_back(config(
      n, "sensor", "sync",
      Json{{"name", "Sync spread"}, {"state_topic", b + "/sync/state"}, {"unit_of_measurement", "ms"}}));
  for (const auto& sp : s.speakers) {
    const std::string k = slug(sp.id);
    const std::string t = b + "/speaker/" + k;
    out.push_back(config(n, "switch", k + "_mute",
                         Json{{"name", sp.name + " mute"},
                              {"command_topic", t + "/mute/set"},
                              {"state_topic", t + "/mute/state"}}));
    out.push_back(config(n, "sensor", k + "_health",
                         Json{{"name", sp.name + " health"}, {"state_topic", t + "/health/state"}}));
    if (sp.battery)
      out.push_back(config(n, "sensor", k + "_battery",
                           Json{{"name", sp.name + " battery"},
                                {"state_topic", t + "/battery/state"},
                                {"unit_of_measurement", "%"},
                                {"device_class", "battery"}}));
  }
  return out;
}

std::vector<HaMessage> states(const HaSnapshot& s, const HaNames& n) {
  const std::string b = n.base();
  std::vector<HaMessage> out{
      {b + "/status", "online", true},
      {b + "/volume/state", number_text(std::clamp(s.volume, 0.0, 1.0) * 100.0, 0), true},
      {b + "/night/state", on_off(s.night), true},
      {b + "/sleep/state", on_off(s.sleep_minutes > 0.0), true},
      {b + "/scene/state", s.scene, true},
      {b + "/zone/state", s.zone, true},
      {b + "/sync/state", number_text(s.skew_ms, 2), true}};
  for (const auto& sp : s.speakers) {
    const std::string t = b + "/speaker/" + slug(sp.id);
    out.push_back({t + "/mute/state", on_off(sp.muted), true});
    out.push_back({t + "/health/state", sp.health.empty() ? "unknown" : sp.health, true});
    if (sp.battery) out.push_back({t + "/battery/state", number_text(*sp.battery, 0), true});
  }
  return out;
}

std::vector<std::string> command_filters(const HaNames& n) {
  return {n.base() + "/+/set", n.base() + "/speaker/+/+/set"};
}

std::optional<HaCommand> command(std::string_view topic, std::string_view payload, const HaSnapshot& s,
                                 const HaNames& n) {
  const std::string b = n.base() + "/";
  if (!topic.starts_with(b) || !topic.ends_with("/set") || payload.size() > 256) return std::nullopt;
  const std::string_view what = topic.substr(b.size(), topic.size() - b.size() - 4);
  const auto request = [](std::string method, Json params) {
    return HaCommand{Json{{"method", std::move(method)}, {"params", std::move(params)}}, std::nullopt};
  };
  const bool on = payload == "ON";
  if ((what == "night" || what == "sleep") && !on && payload != "OFF") return std::nullopt;
  if (what == "volume") {
    const Json v = Json::parse(payload, nullptr, false);
    if (!v.is_number() || !std::isfinite(v.get<double>())) return std::nullopt;
    return request("group.set_volume", Json{{"gain", std::clamp(v.get<double>(), 0.0, 100.0) / 100.0}});
  }
  if (what == "night") return request("group.night_mode", Json{{"on", on}});
  if (what == "sleep") return request("group.sleep", Json{{"minutes", on ? kSleepMinutes : 0.0}});
  if (what == "scene") {
    if (std::find(s.scenes.begin(), s.scenes.end(), payload) == s.scenes.end()) return std::nullopt;
    return request("scene.apply", Json{{"name", std::string(payload)}});
  }
  if (what == "zone") {
    if (std::find(s.zones.begin(), s.zones.end(), payload) == s.zones.end()) return std::nullopt;
    return HaCommand{std::nullopt, std::string(payload)};
  }
  if (what.starts_with("speaker/") && what.ends_with("/mute")) {
    const std::string_view k = what.substr(8, what.size() - 8 - 5);
    for (const auto& sp : s.speakers) {
      if (slug(sp.id) == k && (on || payload == "OFF"))
        return request("output.mute", Json{{"id", sp.id}, {"muted", on}});
    }
  }
  return std::nullopt;
}

}  // namespace huysync::backends::mqtt
