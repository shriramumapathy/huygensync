#include "huysync/config/config.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

#include <toml++/toml.hpp>

#include "huysync/device/device_ownership.hpp"

namespace huysync::config {
namespace {

Error corrupt(std::string msg) { return Error{ErrorCode::kCorrupt, std::move(msg)}; }

// Rejects keys the schema does not know (typos must not be silently ignored).
Status only_keys(const toml::table& t, std::set<std::string_view> allowed, std::string_view where) {
  for (const auto& [k, v] : t) {
    if (!allowed.contains(k.str())) {
      return corrupt("unknown key '" + std::string(k.str()) + "' in " + std::string(where));
    }
  }
  return ok_status();
}

template <typename T>
Result<std::optional<T>> get(const toml::table& t, std::string_view key, std::string_view where) {
  const toml::node* n = t.get(key);
  if (n == nullptr) return std::optional<T>{};
  if constexpr (std::is_same_v<T, double>) {
    if (auto v = n->value<double>()) return std::optional<T>{*v};
  } else {
    if (auto v = n->value_exact<T>()) return std::optional<T>{*v};
  }
  return corrupt("'" + std::string(key) + "' in " + std::string(where) + " has the wrong type");
}

}  // namespace

namespace {
// A level of an MQTT topic: letters, digits, '_' and '-' only (no '/', '+', '#').
bool topic_level(const std::string& s, std::size_t max) {
  if (s.empty() || s.size() > max) return false;
  return std::all_of(s.begin(), s.end(), [](char ch) {
    const auto u = static_cast<unsigned char>(ch);
    return std::isalnum(u) || ch == '_' || ch == '-';
  });
}
}  // namespace

Status validate(const Config& c) {
  if (!topic_level(c.mqtt_node, 32))
    return Error{ErrorCode::kInvalidArgument, "mqtt node: 1-32 letters, digits, _ or -"};
  if (!topic_level(c.mqtt_prefix, 64))
    return Error{ErrorCode::kInvalidArgument, "mqtt discovery_prefix: 1-64 letters, digits, _ or -"};
  if (c.mqtt_host.size() > 253 || c.mqtt_user.size() > 128)
    return Error{ErrorCode::kInvalidArgument, "mqtt host or user too long"};
  if (c.mqtt_enabled && c.mqtt_host.empty())
    return Error{ErrorCode::kInvalidArgument, "mqtt is on but has no host"};
  if (c.latency_mode == sync::LatencyMode::kCustom) {
    if (!c.latency_ms || *c.latency_ms <= 0.0 || *c.latency_ms > to_ms(sync::kMaxGroupLatency)) {
      return Error{ErrorCode::kOutOfRange, "custom latency_ms must be within 0..2500"};
    }
  } else if (c.latency_ms) {
    return Error{ErrorCode::kInvalidArgument, "latency_ms is only allowed with latency_mode = \"custom\""};
  }
  if (c.socket_path.size() > 100) return Error{ErrorCode::kOutOfRange, "socket path too long"};
  if (!(c.controller_kp > 0.0 && c.controller_kp <= 10.0))
    return Error{ErrorCode::kOutOfRange, "kp must be within 0..10"};
  if (!(c.controller_ki >= 0.0 && c.controller_ki <= 1.0))
    return Error{ErrorCode::kOutOfRange, "ki must be within 0..1"};
  if (c.group_kind != "speakers" && c.group_kind != "earphones")
    return Error{ErrorCode::kInvalidArgument, "group kind must be \"speakers\" or \"earphones\""};
  if (!(c.battery_leave >= 0 && c.battery_leave < c.battery_low && c.battery_low < c.battery_warn &&
        c.battery_warn <= 100 && c.battery_rejoin > c.battery_leave && c.battery_rejoin <= 100))
    return Error{ErrorCode::kOutOfRange,
                 "battery thresholds must be 0 <= leave < low < warn <= 100 and leave < rejoin <= 100"};
  for (const auto& [k, v] : c.shortcuts) {
    const bool name_ok =
        (k.starts_with("web_") || k.starts_with("tui_")) && k.size() <= 40 &&
        std::all_of(k.begin(), k.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || ch == '_'; });
    if (!name_ok || v.size() != 1 || v[0] <= ' ' || v[0] > '~')
      return Error{ErrorCode::kInvalidArgument,
                   "[shortcuts] entries are <web|tui>_<action> = one printable character"};
  }
  for (const auto& [id, name] : c.names) {
    const auto printable = [](const std::string& s) {
      return std::none_of(s.begin(), s.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x20; });
    };
    if (id.empty() || id.size() > 256 || name.empty() || name.size() > 64 || !printable(id) ||
        !printable(name))
      return Error{ErrorCode::kInvalidArgument,
                   "[names] entries are \"<output id>\" = a name of 1 to 64 characters"};
  }
  if (c.codec_policy != "fixed" && c.codec_policy != "auto")
    return Error{ErrorCode::kInvalidArgument, "codec policy must be \"fixed\" or \"auto\""};
  if (c.start_source != "loopback" && c.start_source != "capture" && c.start_source != "none")
    return Error{ErrorCode::kInvalidArgument, "start_source must be \"loopback\", \"capture\" or \"none\""};
  if (!device::jack_route_from_string(c.jack_route))
    return Error{ErrorCode::kInvalidArgument,
                 "jack_route must be \"auto\", \"speakers\", \"headphones\" or \"both\""};
  return ok_status();
}

Result<Config> parse_config(std::string_view text) {
  toml::parse_result parsed = toml::parse(text);
  if (!parsed) {
    const auto& e = parsed.error();
    std::ostringstream msg;
    msg << "config is not valid TOML (line " << e.source().begin.line << "): " << e.description();
    return corrupt(msg.str());
  }
  const toml::table& root = parsed.table();
  Config c;
  auto schema = get<int64_t>(root, "schema", "the file");
  if (!schema) return schema.error();
  auto version = get<int64_t>(root, "version", "the file");  // schema 1 called it "version"
  if (!version) return version.error();
  const std::int64_t v = schema->value_or(version->value_or(kConfigSchema));

  auto apply_mode = [&](const std::string& m) -> Status {
    const auto mode = sync::latency_mode_from_string(m);
    if (!mode) return corrupt("unknown latency_mode '" + m + "'");
    c.latency_mode = *mode;
    return ok_status();
  };
  auto apply_quality = [&](const std::string& q) -> Status {
    const auto qual = dsp::resampler_quality_from_string(q);
    if (!qual) return corrupt("unknown resampler_quality '" + q + "'");
    c.resampler_quality = *qual;
    return ok_status();
  };

  if (v == 1) {
    // Migration: [audio] latency/quality -> [engine]; everything else takes defaults.
    if (auto s = only_keys(root, {"version", "audio"}, "the file"); !s) return s.error();
    if (const auto* audio = root.get_as<toml::table>("audio")) {
      if (auto s = only_keys(*audio, {"latency", "quality"}, "[audio]"); !s) return s.error();
      auto lat = get<std::string>(*audio, "latency", "[audio]");
      if (!lat) return lat.error();
      if (*lat) {
        if (auto s = apply_mode(**lat); !s) return s.error();
      }
      auto q = get<std::string>(*audio, "quality", "[audio]");
      if (!q) return q.error();
      if (*q) {
        if (auto s = apply_quality(**q); !s) return s.error();
      }
    }
  } else if (v == kConfigSchema) {
    if (auto s = only_keys(
            root,
            {"schema", "engine", "api", "controller", "group", "ownership", "shortcuts", "names", "mqtt"},
            "the file");
        !s)
      return s.error();
    if (const auto* sc = root.get_as<toml::table>("shortcuts")) {
      for (const auto& [name, key] : *sc) {
        const auto* str = key.as_string();
        if (str == nullptr) return Error{ErrorCode::kCorrupt, "[shortcuts] values must be strings"};
        c.shortcuts[std::string(name.str())] = str->get();
      }
    }
    if (const auto* nm = root.get_as<toml::table>("names")) {
      for (const auto& [id, name] : *nm) {
        const auto* str = name.as_string();
        if (str == nullptr) return Error{ErrorCode::kCorrupt, "[names] values must be strings"};
        c.names[std::string(id.str())] = str->get();
      }
    }
    if (const auto* e = root.get_as<toml::table>("engine")) {
      if (auto s = only_keys(*e, {"latency_mode", "latency_ms", "resampler_quality", "lipsync_trim_ms"},
                             "[engine]");
          !s)
        return s.error();
      auto m = get<std::string>(*e, "latency_mode", "[engine]");
      if (!m) return m.error();
      if (*m) {
        if (auto s = apply_mode(**m); !s) return s.error();
      }
      auto ms = get<double>(*e, "latency_ms", "[engine]");
      if (!ms) return ms.error();
      c.latency_ms = *ms;
      auto trim = get<double>(*e, "lipsync_trim_ms", "[engine]");
      if (!trim) return trim.error();
      c.lipsync_trim_ms = trim->value_or(c.lipsync_trim_ms);
      auto q = get<std::string>(*e, "resampler_quality", "[engine]");
      if (!q) return q.error();
      if (*q) {
        if (auto s = apply_quality(**q); !s) return s.error();
      }
    }
    if (const auto* a = root.get_as<toml::table>("api")) {
      if (auto s =
              only_keys(*a, {"socket", "http", "http_port", "remote", "remote_port", "remote_tls"}, "[api]");
          !s)
        return s.error();
      auto remote = get<bool>(*a, "remote", "[api]");
      if (!remote) return remote.error();
      c.remote_enabled = remote->value_or(false);
      auto rport = get<int64_t>(*a, "remote_port", "[api]");
      if (!rport) return rport.error();
      if (rport->value_or(7480) < 1 || rport->value_or(7480) > 65535)
        return Error{ErrorCode::kOutOfRange, "remote_port must be 1..65535"};
      c.remote_port = static_cast<std::uint16_t>(rport->value_or(7480));
      auto rtls = get<bool>(*a, "remote_tls", "[api]");
      if (!rtls) return rtls.error();
      c.remote_tls = rtls->value_or(c.remote_tls);
      auto sock = get<std::string>(*a, "socket", "[api]");
      if (!sock) return sock.error();
      c.socket_path = sock->value_or("");
      auto http = get<bool>(*a, "http", "[api]");
      if (!http) return http.error();
      c.http_enabled = http->value_or(false);
      auto port = get<int64_t>(*a, "http_port", "[api]");
      if (!port) return port.error();
      if (port->value_or(0) < 0 || port->value_or(0) > 65535)
        return Error{ErrorCode::kOutOfRange, "http_port must be 0..65535"};
      c.http_port = static_cast<std::uint16_t>(port->value_or(0));
    }
    if (const auto* o = root.get_as<toml::table>("ownership")) {
      if (auto s = only_keys(*o, {"jack_route"}, "[ownership]"); !s) return s.error();
      auto jr = get<std::string>(*o, "jack_route", "[ownership]");
      if (!jr) return jr.error();
      c.jack_route = jr->value_or(c.jack_route);
    }
    if (const auto* m = root.get_as<toml::table>("mqtt")) {
      if (auto s = only_keys(*m, {"enabled", "host", "port", "user", "node", "discovery_prefix"}, "[mqtt]");
          !s)
        return s.error();
      auto en = get<bool>(*m, "enabled", "[mqtt]");
      auto host = get<std::string>(*m, "host", "[mqtt]");
      auto port = get<int64_t>(*m, "port", "[mqtt]");
      auto user = get<std::string>(*m, "user", "[mqtt]");
      auto node = get<std::string>(*m, "node", "[mqtt]");
      auto prefix = get<std::string>(*m, "discovery_prefix", "[mqtt]");
      for (const Status& st :
           {en ? ok_status() : Status(en.error()), host ? ok_status() : Status(host.error()),
            port ? ok_status() : Status(port.error()), user ? ok_status() : Status(user.error()),
            node ? ok_status() : Status(node.error()), prefix ? ok_status() : Status(prefix.error())})
        if (!st) return st.error();
      if (*port && (**port < 1 || **port > 65535))
        return Error{ErrorCode::kOutOfRange, "mqtt port must be 1..65535"};
      c.mqtt_enabled = en->value_or(false);
      c.mqtt_host = host->value_or("");
      c.mqtt_port = static_cast<std::uint16_t>(port->value_or(1883));
      c.mqtt_user = user->value_or("");
      c.mqtt_node = node->value_or(c.mqtt_node);
      c.mqtt_prefix = prefix->value_or(c.mqtt_prefix);
    }
    if (const auto* k = root.get_as<toml::table>("controller")) {
      if (auto s = only_keys(*k, {"kp", "ki"}, "[controller]"); !s) return s.error();
      auto kp = get<double>(*k, "kp", "[controller]");
      if (!kp) return kp.error();
      c.controller_kp = kp->value_or(c.controller_kp);
      auto ki = get<double>(*k, "ki", "[controller]");
      if (!ki) return ki.error();
      c.controller_ki = ki->value_or(c.controller_ki);
    }
    if (const auto* g = root.get_as<toml::table>("group")) {
      if (auto s =
              only_keys(*g,
                        {"kind", "auto_calibrate", "auto_join", "self_heal", "codec_policy", "start_source",
                         "battery_warn", "battery_low", "battery_leave", "battery_rejoin"},
                        "[group]");
          !s)
        return s.error();
      auto kind = get<std::string>(*g, "kind", "[group]");
      if (!kind) return kind.error();
      c.group_kind = kind->value_or(c.group_kind);
      auto ac = get<bool>(*g, "auto_calibrate", "[group]");
      if (!ac) return ac.error();
      c.auto_calibrate = ac->value_or(c.auto_calibrate);
      auto aj = get<bool>(*g, "auto_join", "[group]");
      if (!aj) return aj.error();
      c.auto_join = aj->value_or(c.auto_join);
      auto sh = get<bool>(*g, "self_heal", "[group]");
      if (!sh) return sh.error();
      c.self_heal = sh->value_or(c.self_heal);
      auto cp = get<std::string>(*g, "codec_policy", "[group]");
      if (!cp) return cp.error();
      c.codec_policy = cp->value_or(c.codec_policy);
      auto ss = get<std::string>(*g, "start_source", "[group]");
      if (!ss) return ss.error();
      c.start_source = ss->value_or(c.start_source);
      for (auto [key, field] :
           {std::pair{"battery_warn", &c.battery_warn}, std::pair{"battery_low", &c.battery_low},
            std::pair{"battery_leave", &c.battery_leave}, std::pair{"battery_rejoin", &c.battery_rejoin}}) {
        auto pct = get<std::int64_t>(*g, key, "[group]");
        if (!pct) return pct.error();
        if (*pct) {
          if (**pct < 0 || **pct > 100)
            return Error{ErrorCode::kOutOfRange, std::string(key) + " must be 0..100"};
          *field = static_cast<int>(**pct);
        }
      }
    }
  } else {
    return Error{ErrorCode::kUnsupported, "config schema " + std::to_string(v) + " is newer than this build"};
  }
  if (auto s = validate(c); !s) return s.error();
  return c;
}

std::string serialize_config(const Config& c) {
  toml::table engine{{"latency_mode", std::string(sync::to_string(c.latency_mode))},
                     {"resampler_quality", std::string(dsp::to_string(c.resampler_quality))}};
  if (c.lipsync_trim_ms != 0.0) engine.insert("lipsync_trim_ms", c.lipsync_trim_ms);
  if (c.latency_ms) engine.insert("latency_ms", *c.latency_ms);
  toml::table root{{"schema", kConfigSchema},
                   {"engine", engine},
                   {"api", toml::table{{"socket", c.socket_path},
                                       {"http", c.http_enabled},
                                       {"http_port", static_cast<int64_t>(c.http_port)},
                                       {"remote", c.remote_enabled},
                                       {"remote_port", static_cast<int64_t>(c.remote_port)},
                                       {"remote_tls", c.remote_tls}}},
                   {"controller", toml::table{{"kp", c.controller_kp}, {"ki", c.controller_ki}}},
                   {"group", toml::table{{"kind", c.group_kind},
                                         {"auto_calibrate", c.auto_calibrate},
                                         {"auto_join", c.auto_join},
                                         {"self_heal", c.self_heal},
                                         {"codec_policy", c.codec_policy},
                                         {"start_source", c.start_source},
                                         {"battery_warn", static_cast<int64_t>(c.battery_warn)},
                                         {"battery_low", static_cast<int64_t>(c.battery_low)},
                                         {"battery_leave", static_cast<int64_t>(c.battery_leave)},
                                         {"battery_rejoin", static_cast<int64_t>(c.battery_rejoin)}}}};
  if (c.jack_route != "auto") root.insert("ownership", toml::table{{"jack_route", c.jack_route}});
  toml::table shortcuts;
  for (const auto& [k, v] : c.shortcuts) shortcuts.insert(k, v);
  if (!shortcuts.empty()) root.insert("shortcuts", shortcuts);
  toml::table names;
  for (const auto& [id, name] : c.names) names.insert(id, name);
  if (!names.empty()) root.insert("names", names);
  if (c.mqtt_enabled || !c.mqtt_host.empty() || !c.mqtt_user.empty() || c.mqtt_node != "huysync" ||
      c.mqtt_prefix != "homeassistant" || c.mqtt_port != 1883)
    root.insert("mqtt", toml::table{{"enabled", c.mqtt_enabled},
                                    {"host", c.mqtt_host},
                                    {"port", static_cast<int64_t>(c.mqtt_port)},
                                    {"user", c.mqtt_user},
                                    {"node", c.mqtt_node},
                                    {"discovery_prefix", c.mqtt_prefix}});
  std::ostringstream out;
  out << "# HuygenSync configuration\n" << root << "\n";
  return out.str();
}

}  // namespace huysync::config
