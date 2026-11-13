#include "render.hpp"

#include <cstdio>
#include <sstream>

namespace huysync::ctl {
namespace {

using api::Json;

std::string num(const Json& j, const char* key, int decimals = 1) {
  if (!j.contains(key) || !j[key].is_number()) return "-";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.*f", decimals, j[key].get<double>());
  return buf;
}
std::string str(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : "-";
}

std::string pad(std::string s, std::size_t w) {
  if (s.size() > w) s = s.substr(0, w - 1) + "~";
  return s + std::string(w - s.size(), ' ');
}

std::string member_table(const Json& members) {
  std::ostringstream o;
  o << pad("ID", 22) << pad("STATE", 10) << pad("ERROR ms", 10) << pad("TRIM ppm", 10) << pad("QUEUED ms", 11)
    << pad("LATENCY ms", 12) << pad("SOURCE", 14) << "XRUNS\n";
  for (const auto& m : members) {
    o << pad(str(m, "id"), 22) << pad(str(m, "state"), 10) << pad(num(m, "sync_error_ms", 2), 10)
      << pad(num(m, "trim_ppm", 0), 10) << pad(num(m, "queued_ms"), 11) << pad(num(m, "latency_ms"), 12)
      << pad(str(m, "latency_source"), 14) << (m.contains("xruns") ? m["xruns"].dump() : "-") << "\n";
  }
  return o.str();
}

}  // namespace

std::string render(const std::string& method, const Json& r) {
  std::ostringstream o;
  if (method == "engine.status") {
    o << "running:        " << (r.value("running", false) ? "yes" : "no") << "\n"
      << "source:         " << (str(r, "source") == "" ? "(none)" : str(r, "source"))
      << (r.value("source_active", false) ? " (active)" : "") << "\n"
      << "outputs:        " << (r.contains("outputs") ? r["outputs"].dump() : "0") << "\n"
      << "latency mode:   " << str(r, "latency_mode") << ", group latency " << num(r, "group_latency_ms")
      << " ms\n"
      << "ingest:         fill " << num(r, "ring_fill_ms") << " ms, trim " << num(r, "ingest_trim_ppm", 0)
      << " ppm";
    return o.str();
  }
  if (method == "device.list") {
    o << pad("OUTPUT", 34) << pad("KIND", 11) << pad("BACKEND", 10) << "IN GROUP\n";
    for (const auto& d : r.value("outputs", Json::array())) {
      o << pad(str(d, "id"), 34) << pad(str(d, "kind"), 11) << pad(str(d, "backend"), 10)
        << (d.value("in_group", false) ? "yes" : "") << "   " << str(d, "name") << "\n";
    }
    const auto bt = r.value("bluetooth", Json::array());
    if (!bt.empty()) {
      o << "\n" << pad("BLUETOOTH", 19) << pad("PAIRED", 8) << pad("CONNECTED", 11) << "NAME\n";
      for (const auto& d : bt) {
        o << pad(str(d, "address"), 19) << pad(d.value("paired", false) ? "yes" : "no", 8)
          << pad(d.value("connected", false) ? "yes" : "no", 11) << str(d, "name") << "\n";
      }
    }
    return o.str();
  }
  if (method == "ownership.get") {
    if (!r.value("available", false)) return "this daemon does not take outputs from the desktop";
    o << "outputs:  " << (str(r, "state") == "owned" ? "held by HuygenSync" : "with the desktop") << "\n";
    for (const auto& h : r.value("held", Json::array())) {
      if (h.is_string()) o << "  holds    " << h.get<std::string>() << "\n";
    }
    for (const auto& h : r.value("problems", Json::array())) {
      if (h.is_string()) o << "  problem  " << h.get<std::string>() << "\n";
    }
    return o.str();
  }
  if (method == "group.list") return member_table(r.value("members", Json::array()));
  if (method == "calibration.report" && r.contains("devices")) {
    o << (r.value("ok", false) ? "calibration succeeded" : "calibration failed") << " (" << str(r, "kind")
      << ")\n";
    o << pad("ID", 22) << pad("RESULT", 8) << pad("MEASURED ms", 13) << pad("ERROR ms", 10)
      << pad("SPREAD ms", 11) << "REASON\n";
    for (const auto& d : r["devices"]) {
      o << pad(str(d, "id"), 22) << pad(d.value("ok", false) ? "ok" : "failed", 8)
        << pad(num(d, "measured_ms", 2), 13) << pad(num(d, "error_ms", 2), 10)
        << pad(num(d, "spread_ms", 2), 11) << str(d, "reason") << "\n";
    }
    return o.str();
  }
  if (r.is_object() && r.contains("id") && r.contains("state")) return member_table(Json::array({r}));
  return r.dump(2, ' ', false, Json::error_handler_t::replace);
}

std::string render_dashboard(const Json& t) {
  std::ostringstream o;
  const auto& e = t.value("engine", Json::object());
  o << "HuygenSync   source: " << str(e, "source") << "   group latency " << num(e, "group_latency_ms")
    << " ms   ring " << num(e, "ring_fill_ms") << " ms   ingest " << num(e, "ingest_trim_ppm", 0)
    << " ppm\n\n";
  o << member_table(t.value("devices", Json::array()));
  return o.str();
}

}  // namespace huysync::ctl
