#include "huysync/api/api_server.hpp"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>

#include "huysync/api/params.hpp"

#include "zone.hpp"

namespace huysync::api {

bool restricted_method(std::string_view method) noexcept {
  for (const char* m : {"engine.shutdown", "config.set", "ownership.takeover", "ownership.release",
                        "remote.pair", "remote.revoke", "remote.invite", "zone.remove", "system.web_url",
                        "source.pick_file", "watch.open"}) {
    if (method == m) return true;
  }
  return false;
}

bool valid_zone_name(std::string_view name) noexcept {
  return !name.empty() && name.size() <= 32 && std::all_of(name.begin(), name.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  });
}

// Zones, transports and clients. A request names its zone with a "zone" member next to "huysync"
// (absent: main); the server takes it off and hands the request to that zone. A client hears the events
// of the zones it has sent a request to; a request without a zone is main's, so a client that knows
// nothing of zones sees exactly what it saw before there were any.
class ApiServer::Impl {
 public:
  Impl(engine::Engine& engine, util::Clock& clock, Services services, ApiServerConfig config)
      : clock_(clock), base_(std::move(services)), config_(std::move(config)) {
    zones_[kMainZone] = make_zone(kMainZone, engine, nullptr, base_);
    if (base_.zones) {
      for (const auto& name : base_.zones->load()) {
        if (name != kMainZone && valid_zone_name(name)) (void)create_zone(name, false);
      }
    }
  }

  ~Impl() { stop(); }

  // Each transport gets an adapter so client ids are unique across transports.
  class Adapter final : public TransportSink {
   public:
    Adapter(Impl& impl, Transport& t, ClientId base) : impl_(impl), transport_(t), base_(base) {}
    void on_open(ClientId c) override { impl_.opened(base_ + c, this); }
    void on_message(ClientId c, std::string m) override { impl_.message(base_ + c, std::move(m)); }
    void on_close(ClientId c) override { impl_.closed(base_ + c); }
    bool send(ClientId global, std::string m) { return transport_.send(global - base_, std::move(m)); }
    [[nodiscard]] bool restricted(ClientId global) const { return transport_.restricted(global - base_); }
    [[nodiscard]] std::string scope(ClientId global) const { return transport_.scope(global - base_); }
    Transport& transport() { return transport_; }

   private:
    Impl& impl_;
    Transport& transport_;
    ClientId base_;
  };

  void add_transport(Transport& t) {
    const ClientId base = static_cast<ClientId>(adapters_.size() + 1) << 40;
    adapters_.push_back(std::make_unique<Adapter>(*this, t, base));
  }

  Status start() {
    stopped_ = false;
    for (auto& z : all_zones()) z->start();
    for (auto& a : adapters_) {
      if (auto s = a->transport().start(*a); !s) return s;
    }
    return ok_status();
  }

  // Idempotent: a stopped server never touches its transports again (they may already be gone).
  void stop() {
    if (stopped_) return;
    stopped_ = true;
    for (auto& a : adapters_) a->transport().stop();
    for (auto& z : all_zones()) z->stop();
  }

  std::size_t run_pending() {
    std::size_t n = 0;
    for (auto& z : all_zones()) n += z->run_pending();
    return n;
  }

  CommandExecutor& executor() { return zone(kMainZone)->executor(); }
  JobManager& jobs() { return zone(kMainZone)->jobs(); }
  std::size_t clients() const {
    const std::lock_guard lock(mutex_);
    return clients_.size();
  }

 private:
  using ZonePtr = std::shared_ptr<detail::Zone>;

  ZonePtr make_zone(const std::string& name, engine::Engine& engine, std::shared_ptr<engine::Engine> owned,
                    Services services) {
    return std::make_shared<detail::Zone>(
        name, engine, std::move(owned), clock_, std::move(services), config_,
        [this, name](const Json& event) { broadcast(name, event); },
        [this, name](ClientId c, std::string m) { send(c, std::move(m)); },
        [this, name](const DeviceId& id) { return held_elsewhere(name, id); },
        [this](CommandExecutor& ex, detail::Zone& z) { register_zone_commands(ex, z); });
  }

  ZonePtr zone(const std::string& name) const {
    const std::lock_guard lock(zones_mutex_);
    const auto it = zones_.find(name);
    return it == zones_.end() ? nullptr : it->second;
  }

  std::vector<ZonePtr> all_zones() const {
    const std::lock_guard lock(zones_mutex_);
    std::vector<ZonePtr> v;
    for (const auto& [n, z] : zones_) v.push_back(z);
    return v;
  }

  std::optional<std::string> held_elsewhere(const std::string& self, const DeviceId& id) const {
    for (const auto& z : all_zones()) {
      if (z->name() != self && z->engine().output(id)) return z->name();
    }
    return std::nullopt;
  }

  Status save_zones() {
    if (!base_.zones) return ok_status();
    std::vector<std::string> names;
    for (const auto& z : all_zones()) {
      if (z->name() != kMainZone) names.push_back(z->name());
    }
    return base_.zones->save(names);
  }

  Status create_zone(const std::string& name, bool persist) {
    if (!valid_zone_name(name))
      return Error{ErrorCode::kInvalidArgument, "a zone name is 1..32 lower-case letters, digits or '-'"};
    if (zone(name)) return Error{ErrorCode::kAlreadyExists, "there is a zone of that name"};
    if (!config_.make_engine) return Error{ErrorCode::kUnsupported, "this daemon plays one zone only"};
    auto engine = config_.make_engine();
    if (!engine) return engine.error();
    // The extra zones share the devices, sources and stores, but not what belongs to one group: the
    // remembered members (auto-join stays with main), the lip-sync report and the volume of the HuygenSync
    // sink.
    Services s = base_;
    s.members = nullptr;
    s.latency_reporters.clear();
    s.desktop_volume = nullptr;
    s.zones = nullptr;
    auto z = make_zone(name, **engine, *engine, std::move(s));
    z->context().auto_join = false;
    if (!stopped_) z->start();
    {
      const std::lock_guard lock(zones_mutex_);
      zones_[name] = std::move(z);
    }
    return persist ? save_zones() : ok_status();
  }

  // Runs on `caller`'s executor; a zone cannot stop the executor it is running on.
  Status remove_zone(const std::string& name, const std::string& caller) {
    if (name == kMainZone) return Error{ErrorCode::kInvalidArgument, "the main zone stays"};
    if (name == caller)
      return Error{ErrorCode::kInvalidArgument, "remove a zone from another zone (e.g. main)"};
    ZonePtr z;
    {
      const std::lock_guard lock(zones_mutex_);
      const auto it = zones_.find(name);
      if (it == zones_.end()) return Error{ErrorCode::kNotFound, "no such zone"};
      z = std::move(it->second);
      zones_.erase(it);
    }
    z->stop();  // its outputs are closed with its engine, when the last reference goes
    return save_zones();
  }

  Json remote_status() const {
    Json devices = Json::array();
    if (config_.remote) {
      for (const auto& d : config_.remote->devices())
        devices.push_back(Json{{"id", d.id},
                               {"name", d.name},
                               {"paired_at", d.paired_at},
                               {"scope", d.scope},
                               {"expires_at", d.expires_at}});
    }
    Json out = config_.remote_endpoint ? config_.remote_endpoint() : Json{{"enabled", false}};
    out["available"] = config_.remote != nullptr;
    out["devices"] = devices;
    out["pairing_left_s"] = config_.remote ? config_.remote->pairing_left_s() : 0.0;
    return out;
  }

  void register_zone_commands(CommandExecutor& ex, detail::Zone& self) {
    ex.register_method(
        {"remote.status",
         "The phone remote: whether this computer listens on the network, where, and the paired "
         "devices.",
         {}},
        [this](const Args&, const CallContext& call) -> Result<Json> {
          Json out = remote_status();
          // Who asks: a page shows a paired phone or a guest only what it may use.
          out["caller"] = "computer";
          if (is_restricted(call.client)) {
            const auto g = grant_of(call.client);
            out["caller"] = !g || g->kind == Grant::Kind::kDevice ? "paired"
                            : g->kind == Grant::Kind::kListener   ? "listener"
                                                                  : "speaker";
            if (g && g->kind == Grant::Kind::kListener) out["output"] = g->output;
          }
          return out;
        });
    ex.register_method(
        {"remote.pair",
         "A one-time code (5 minutes) a phone enters, or opens as a link, to pair. Only from this "
         "computer.",
         {}},
        [this](const Args&, const CallContext&) -> Result<Json> {
          if (!config_.remote) return Error{ErrorCode::kUnavailable, "the phone remote is not set up"};
          const auto p = config_.remote->begin_pairing();
          Json out = remote_status();
          out["code"] = p.code;
          out["expires_in_s"] = to_seconds(p.expires_in);
          return out;
        });
    ex.register_method(
        {"remote.invite",
         "A guest link: a listener changes only their own output (silent disco), a speaker only plays the "
         "group's sound (P21). Lasts `hours` (0: until revoked; at most 48). Only from this computer.",
         {param::choice("kind", {"listener", "speaker"}), param::string("output", 128).optional(),
          param::string("name", 64).optional(), param::number("hours", 0.0, 48.0).optional()}},
        [this](const Args& a, const CallContext&) -> Result<Json> {
          if (!config_.remote) return Error{ErrorCode::kUnavailable, "the phone remote is not set up"};
          std::string scope = a.str("kind");
          if (scope == "listener") {
            const auto output = a.opt_str("output");
            if (!output)
              return Error{ErrorCode::kInvalidArgument, "a listener needs the output they control"};
            scope += ":" + *output;
          }
          const std::string name =
              a.opt_str("name").value_or(scope == "speaker" ? "Guest speaker" : "Listener");
          const auto lifetime = std::chrono::duration_cast<Duration>(
              std::chrono::duration<double, std::ratio<3600>>(a.opt_num("hours").value_or(12.0)));
          auto r = config_.remote->invite(scope, name, lifetime);
          if (!r) return r.error();
          Json links = Json::array();
          const Json st = remote_status();
          for (const auto& u : st.value("urls", Json::array())) {
            if (u.is_string()) links.push_back(u.get<std::string>() + "#guest=" + r->first);
          }
          broadcast(kMainZone, make_event("remote_changed", Json{{"invited", r->second.id}}));
          return Json{{"id", r->second.id},
                      {"name", r->second.name},
                      {"scope", r->second.scope},
                      {"expires_at", r->second.expires_at},
                      {"links", links}};
        });
    ex.register_method({"remote.revoke", "A paired device may no longer connect.", {param::string("id", 16)}},
                       [this](const Args& a, const CallContext&) -> Result<Json> {
                         if (!config_.remote)
                           return Error{ErrorCode::kUnavailable, "the phone remote is not set up"};
                         if (auto s = config_.remote->revoke(a.str("id")); !s) return s.error();
                         broadcast(kMainZone, make_event("remote_changed", Json{{"revoked", a.str("id")}}));
                         return Json{{"revoked", a.str("id")}};
                       });
    ex.register_method({"zone.list", "The zones: each a group with its own outputs and source.", {}},
                       [this](const Args&, const CallContext&) -> Result<Json> {
                         Json list = Json::array();
                         for (const auto& z : all_zones()) {
                           Json members = Json::array();
                           for (const auto& o : z->engine().outputs()) members.push_back(o.id.str());
                           const auto st = z->engine().status();
                           list.push_back(Json{{"name", z->name()},
                                               {"members", members},
                                               {"source", st.source_name},
                                               {"playing", st.source_active}});
                         }
                         return Json{{"zones", list}, {"can_create", static_cast<bool>(config_.make_engine)}};
                       });
    ex.register_method(
        {"zone.create", "A new zone with no outputs and no source.", {param::string("name", 32)}},
        [this](const Args& a, const CallContext&) -> Result<Json> {
          if (auto s = create_zone(a.str("name"), true); !s) return s.error();
          broadcast(kMainZone, make_event("zone_changed", Json{{"created", a.str("name")}}));
          return Json{{"created", a.str("name")}};
        });
    ex.register_method({"zone.remove",
                        "Stops a zone and frees its outputs. Ask another zone (main) to do it.",
                        {param::string("name", 32)}},
                       [this, &self](const Args& a, const CallContext&) -> Result<Json> {
                         if (auto s = remove_zone(a.str("name"), self.name()); !s) return s.error();
                         broadcast(kMainZone, make_event("zone_changed", Json{{"removed", a.str("name")}}));
                         return Json{{"removed", a.str("name")}};
                       });
  }

  void opened(ClientId c, Adapter* a) {
    const std::lock_guard lock(mutex_);
    clients_[c] = Client{a, {}};
  }

  void closed(ClientId c) {
    {
      const std::lock_guard lock(mutex_);
      clients_.erase(c);
    }
    for (auto& z : all_zones()) z->forget_client(c);
  }

  void message(ClientId c, std::string m) {
    std::string name = kMainZone;
    Json j = Json::parse(m, nullptr, false);
    if (j.is_object() && is_restricted(c)) {
      const auto method =
          j.contains("method") && j["method"].is_string() ? j["method"].get<std::string>() : std::string();
      if (restricted_method(method)) {
        const Json id = j.contains("id") ? j["id"] : Json();
        reply_later(c, dump(make_error(id, kInvalidRequest,
                                       Error{ErrorCode::kPermission,
                                             "only from the computer itself, not from a paired device"})));
        return;
      }
      const auto g = grant_of(c);
      const Json params = j.contains("params") && j["params"].is_object() ? j["params"] : Json::object();
      if (!g || !grant_allows(*g, method, params)) {
        const Json id = j.contains("id") ? j["id"] : Json();
        reply_later(c, dump(make_error(id, kInvalidRequest,
                                       Error{ErrorCode::kPermission,
                                             g && g->kind == Grant::Kind::kListener
                                                 ? "a listener may only change their own headphones"
                                                 : "a guest may not do that"})));
        return;
      }
    }
    if (j.is_object()) {
      if (const auto it = j.find("zone"); it != j.end()) {
        if (it->is_string()) name = it->get<std::string>();
        j.erase(it);
        m = dump(j);
      }
    }
    const ZonePtr z = zone(name);
    if (!z) {
      const Json id = j.is_object() && j.contains("id") ? j["id"] : Json();
      reply_later(c,
                  dump(make_error(id, kInvalidParams, Error{ErrorCode::kNotFound, "no such zone: " + name})));
      return;
    }
    {
      const std::lock_guard lock(mutex_);
      if (const auto it = clients_.find(c); it != clients_.end()) it->second.zones.insert(name);
    }
    z->submit(c, std::move(m), [this, c](std::string reply) { send(c, std::move(reply)); });
  }

  // A reply made while a transport is delivering the request must not go straight back into it (it may
  // hold its own lock while it delivers): it goes out from the main zone's executor.
  void reply_later(ClientId c, std::string m) {
    zone(kMainZone)->executor().post([this, c, m = std::move(m)]() mutable { send(c, std::move(m)); });
  }

  bool is_restricted(ClientId c) const {
    const std::lock_guard lock(mutex_);
    const auto it = clients_.find(c);
    return it != clients_.end() && it->second.adapter->restricted(c);
  }

  // A restricted client's grant; nothing for a scope this build does not know (refused outright).
  std::optional<Grant> grant_of(ClientId c) const {
    const std::lock_guard lock(mutex_);
    const auto it = clients_.find(c);
    if (it == clients_.end()) return Grant{};
    return parse_scope(it->second.adapter->scope(c));
  }

  void send(ClientId c, std::string m) {
    Adapter* a = nullptr;
    {
      const std::lock_guard lock(mutex_);
      const auto it = clients_.find(c);
      if (it == clients_.end()) return;  // the client went away mid-request: drop the reply
      a = it->second.adapter;
    }
    a->send(c, std::move(m));
  }

  // A zone's event, marked with the zone, to the clients that listen to it.
  void broadcast(const std::string& zone_name, const Json& event) {
    Json j = event;
    if (j.contains("params") && j["params"].is_object()) j["params"]["zone"] = zone_name;
    const std::string text = dump(j);
    std::vector<std::pair<ClientId, Adapter*>> targets;
    {
      const std::lock_guard lock(mutex_);
      for (const auto& [c, client] : clients_) {
        if (client.zones.contains(zone_name)) targets.emplace_back(c, client.adapter);
      }
    }
    for (auto& [c, a] : targets) a->send(c, text);
  }

  struct Client {
    Adapter* adapter = nullptr;
    std::set<std::string> zones;  // whose events it hears
  };

  util::Clock& clock_;
  Services base_;
  ApiServerConfig config_;
  mutable std::mutex zones_mutex_;
  std::map<std::string, ZonePtr> zones_;
  std::vector<std::unique_ptr<Adapter>> adapters_;
  mutable std::mutex mutex_;
  std::map<ClientId, Client> clients_;
  bool stopped_ = true;
};

ApiServer::ApiServer(engine::Engine& engine, util::Clock& clock, Services services, ApiServerConfig config)
    : impl_(std::make_unique<Impl>(engine, clock, std::move(services), std::move(config))) {}
ApiServer::~ApiServer() = default;
void ApiServer::add_transport(Transport& t) { impl_->add_transport(t); }
Status ApiServer::start() { return impl_->start(); }
void ApiServer::stop() { impl_->stop(); }
std::size_t ApiServer::run_pending() { return impl_->run_pending(); }
CommandExecutor& ApiServer::executor() { return impl_->executor(); }
JobManager& ApiServer::jobs() { return impl_->jobs(); }
std::size_t ApiServer::clients() const { return impl_->clients(); }

}  // namespace huysync::api
