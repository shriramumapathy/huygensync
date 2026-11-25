#include "huysync/config/config_service.hpp"

#include "huysync/api/params.hpp"

namespace huysync::config {

using api::Json;

Json config_to_json(const Config& c) {
  Json engine{{"latency_mode", std::string(sync::to_string(c.latency_mode))},
              {"resampler_quality", std::string(dsp::to_string(c.resampler_quality))},
              {"lipsync_trim_ms", c.lipsync_trim_ms}};
  engine["latency_ms"] = c.latency_ms ? Json(*c.latency_ms) : Json(nullptr);
  return Json{{"engine", engine},
              {"api",
               {{"socket", c.socket_path},
                {"http", c.http_enabled},
                {"http_port", c.http_port},
                {"remote", c.remote_enabled},
                {"remote_port", c.remote_port},
                {"remote_tls", c.remote_tls}}},
              {"controller", {{"kp", c.controller_kp}, {"ki", c.controller_ki}}},
              {"group",
               {{"kind", c.group_kind},
                {"auto_calibrate", c.auto_calibrate},
                {"auto_join", c.auto_join},
                {"self_heal", c.self_heal},
                {"codec_policy", c.codec_policy},
                {"start_source", c.start_source},
                {"battery_warn", c.battery_warn},
                {"battery_low", c.battery_low},
                {"battery_leave", c.battery_leave},
                {"battery_rejoin", c.battery_rejoin}}},
              {"ownership", {{"jack_route", c.jack_route}}},
              {"shortcuts", c.shortcuts},
              {"names", c.names},
              {"mqtt",
               {{"enabled", c.mqtt_enabled},
                {"host", c.mqtt_host},
                {"port", c.mqtt_port},
                {"user", c.mqtt_user},
                {"node", c.mqtt_node},
                {"discovery_prefix", c.mqtt_prefix}}}};
}

Result<Config> config_from_json(const Json& j) {
  api::ParamReader top(j);
  const auto engine = top.object("engine");
  const auto apis = top.object("api");
  const auto controller = top.object("controller");
  const auto group = top.object("group");
  const auto owner = top.object("ownership", false);
  const auto shortcuts = top.object("shortcuts", false);
  const auto names = top.object("names", false);
  const auto mqtt = top.object("mqtt", false);
  if (auto s = top.finish(); !s) return s.error();
  Config c;
  api::ParamReader e(*engine);
  const auto mode = e.choice("latency_mode", {"low", "balanced", "safe", "custom"});
  const auto ms = e.number("latency_ms", 0.0, to_ms(sync::kMaxGroupLatency), false);
  const auto q = e.choice("resampler_quality", {"fast", "balanced", "best"});
  const auto trim = e.number("lipsync_trim_ms", -500.0, 500.0, false);
  if (auto s = e.finish(); !s) return s.error();
  api::ParamReader a(*apis);
  const auto sock = a.string("socket", 100);
  const auto http = a.boolean("http");
  const auto port = a.integer("http_port", 0, 65535);
  const auto remote = a.boolean("remote");
  const auto rport = a.integer("remote_port", 1, 65535);
  const auto rtls = a.boolean("remote_tls", false);
  if (auto s = a.finish(); !s) return s.error();
  api::ParamReader k(*controller);
  const auto kp = k.number("kp", 0.0, 10.0);
  const auto ki = k.number("ki", 0.0, 1.0);
  if (auto s = k.finish(); !s) return s.error();
  api::ParamReader g(*group);
  const auto gkind = g.choice("kind", {"speakers", "earphones"});
  const auto gauto = g.boolean("auto_calibrate");
  const auto gjoin = g.boolean("auto_join");
  const auto gheal = g.boolean("self_heal", false);
  const auto gcodec = g.choice("codec_policy", {"fixed", "auto"}, false);
  const auto gstart = g.choice("start_source", {"loopback", "capture", "none"}, false);
  const auto bwarn = g.integer("battery_warn", 0, 100, false);
  const auto blow = g.integer("battery_low", 0, 100, false);
  const auto bleave = g.integer("battery_leave", 0, 100, false);
  const auto brejoin = g.integer("battery_rejoin", 0, 100, false);
  if (auto s = g.finish(); !s) return s.error();
  c.group_kind = *gkind;
  c.auto_calibrate = *gauto;
  c.auto_join = *gjoin;
  if (gheal) c.self_heal = *gheal;
  if (gcodec) c.codec_policy = *gcodec;
  if (gstart) c.start_source = *gstart;
  if (bwarn) c.battery_warn = static_cast<int>(*bwarn);
  if (blow) c.battery_low = static_cast<int>(*blow);
  if (bleave) c.battery_leave = static_cast<int>(*bleave);
  if (brejoin) c.battery_rejoin = static_cast<int>(*brejoin);
  if (owner) {
    api::ParamReader o(*owner);
    const auto jack = o.choice("jack_route", {"auto", "speakers", "headphones", "both"}, false);
    if (auto st = o.finish(); !st) return st.error();
    if (jack) c.jack_route = *jack;
  }
  if (shortcuts) {
    for (const auto& [name, key] : shortcuts->items()) {
      if (!key.is_string()) return Error{ErrorCode::kInvalidArgument, "shortcuts are strings"};
      c.shortcuts[name] = key.get<std::string>();
    }
  }
  if (names) {
    for (const auto& [id, name] : names->items()) {
      if (!name.is_string()) return Error{ErrorCode::kInvalidArgument, "names are strings"};
      c.names[id] = name.get<std::string>();
    }
  }
  if (mqtt) {
    api::ParamReader m(*mqtt);
    const auto en = m.boolean("enabled", false);
    const auto mhost = m.string("host", 253, false);
    const auto mport = m.integer("port", 1, 65535, false);
    const auto user = m.string("user", 128, false);
    const auto node = m.string("node", 32, false);
    const auto prefix = m.string("discovery_prefix", 64, false);
    if (auto st = m.finish(); !st) return st.error();
    if (en) c.mqtt_enabled = *en;
    if (mhost) c.mqtt_host = *mhost;
    if (mport) c.mqtt_port = static_cast<std::uint16_t>(*mport);
    if (user) c.mqtt_user = *user;
    if (node) c.mqtt_node = *node;
    if (prefix) c.mqtt_prefix = *prefix;
  }
  c.latency_mode = *sync::latency_mode_from_string(*mode);
  c.latency_ms = ms;
  c.resampler_quality = *dsp::resampler_quality_from_string(*q);
  if (trim) c.lipsync_trim_ms = *trim;
  c.socket_path = *sock;
  c.http_enabled = *http;
  c.http_port = static_cast<std::uint16_t>(*port);
  c.remote_enabled = *remote;
  c.remote_port = static_cast<std::uint16_t>(*rport);
  if (rtls) c.remote_tls = *rtls;
  c.controller_kp = *kp;
  c.controller_ki = *ki;
  if (auto s = validate(c); !s) return s.error();
  return c;
}

Status FileConfigService::load() {
  auto text = store_.read(kConfigKey);
  const std::lock_guard lock(mutex_);
  if (!text) {
    config_ = Config{};
    return text.error().code == ErrorCode::kNotFound ? ok_status() : Status(text.error());
  }
  auto c = parse_config(*text);
  if (!c) {
    config_ = Config{};
    return c.error();
  }
  config_ = *c;
  return ok_status();
}

Config FileConfigService::current() const {
  const std::lock_guard lock(mutex_);
  return config_;
}

Json FileConfigService::get() { return config_to_json(current()); }

Result<Json> FileConfigService::set(const Json& patch) {
  const std::lock_guard lock(mutex_);
  Json merged = config_to_json(config_);
  if (!patch.is_object()) return Error{ErrorCode::kInvalidArgument, "values must be an object"};
  for (const auto& [section, values] : patch.items()) {
    if (!merged.contains(section) || !values.is_object()) {
      return Error{ErrorCode::kInvalidArgument, "unknown config section '" + section + "'"};
    }
    for (const auto& [key, v] : values.items()) {
      // Shortcuts and names are open tables (one entry per changed key or renamed output); the
      // configuration checks their shape. An empty name removes the entry: the output's own name again.
      const bool open = section == "shortcuts" || section == "names";
      if (!open && !merged[section].contains(key))
        return Error{ErrorCode::kInvalidArgument, "unknown config key '" + key + "'"};
      if (section == "names" && v.is_string() && v.get<std::string>().empty()) {
        merged[section].erase(key);
        continue;
      }
      merged[section][key] = v;
    }
  }
  // Leaving custom mode drops its value rather than failing on it.
  if (merged["engine"]["latency_mode"] != "custom") merged["engine"]["latency_ms"] = nullptr;
  auto c = config_from_json(merged);
  if (!c) return c.error();
  if (auto s = store_.write(kConfigKey, serialize_config(*c)); !s) return s.error();
  config_ = *c;
  return config_to_json(config_);
}

}  // namespace huysync::config
