// ApiHarness: a deterministic ApiServer over a simulated engine, fake devices and an in-process client.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "huysync/api/api_server.hpp"
#include "huysync/api/in_process_transport.hpp"
#include "huysync/api/params.hpp"

#include "fake/fake_provider.hpp"
#include "support/sim_rig.hpp"

namespace huysync::test {

class TestSources final : public api::SourceFactory {
 public:
  explicit TestSources(util::Clock& clock) : clock_(clock) {}
  [[nodiscard]] std::vector<api::SourceKind> kinds() const override {
    return {{"tone", "a sine test tone"},
            {"ramp", "a position ramp"},
            {"noise", "white noise, standing in for music"}};
  }
  Result<std::unique_ptr<source::AudioSource>> create(std::string_view kind,
                                                      const api::Json& params) override {
    api::ParamReader r(params);
    const auto freq = r.number("frequency", 20.0, 20000.0, false);
    const auto amplitude = r.number("amplitude", 0.0, 1.0, false);
    if (auto s = r.finish(); !s) return s.error();
    FakeSourceConfig c;
    c.name = std::string(kind);
    c.signal = kind == "ramp"    ? FakeSourceConfig::Signal::kRamp
               : kind == "noise" ? FakeSourceConfig::Signal::kNoise
                                 : FakeSourceConfig::Signal::kSine;
    c.frequency = freq.value_or(440.0);
    if (amplitude) c.amplitude = static_cast<float>(*amplitude);
    return std::unique_ptr<source::AudioSource>(std::make_unique<FakeSource>(c, clock_));
  }

 private:
  util::Clock& clock_;
};

class MemoryProfiles final : public api::ProfileStore {
 public:
  Status save(const std::string& name, const api::Json& p) override {
    profiles[name] = p;
    return ok_status();
  }
  Result<api::Json> load(const std::string& name) override {
    const auto it = profiles.find(name);
    if (it == profiles.end()) return Error{ErrorCode::kNotFound, "no such profile"};
    return it->second;
  }
  std::vector<std::string> list() override {
    std::vector<std::string> v;
    for (const auto& [k, p] : profiles) v.push_back(k);
    return v;
  }
  std::map<std::string, api::Json> profiles;
};

// The member store, in memory; `saves` counts the writes.
class MemoryMembers final : public api::MemberStore {
 public:
  Result<api::Json> load() override { return stored; }
  Status save(const api::Json& members) override {
    stored = members;
    ++saves;
    return ok_status();
  }
  api::Json stored = api::Json::array();
  int saves = 0;
};

class MemoryZones final : public api::ZoneStore {
 public:
  std::vector<std::string> load() override { return names; }
  Status save(const std::vector<std::string>& n) override {
    names = n;
    return ok_status();
  }
  std::vector<std::string> names;
};

class ApiHarness {
 public:
  using Configure = std::function<void(ApiHarness&, api::Services&)>;
  explicit ApiHarness(api::Services extra = {}, const Configure& configure = {})
      : provider_(rig_.clock()), sources_(rig_.clock()) {
    for (int i = 0; i < 3; ++i) {
      auto c = fake_config("spk" + std::to_string(i), i == 1 ? 44100 : 48000, 10.0 * i,
                           std::chrono::milliseconds(50 + 40 * i), static_cast<std::uint32_t>(i + 1));
      c.info.kind = device::DeviceKind::kBluetooth;
      if (i == 2) c.info.reported_latency = std::chrono::milliseconds(130);
      provider_.add(c);
    }
    api::Services s = std::move(extra);
    s.providers.push_back(&provider_);
    if (!s.bluetooth) s.bluetooth = &bluetooth_;
    if (!s.sources) s.sources = &sources_;
    if (!s.profiles) s.profiles = &profiles_;
    if (!s.members) s.members = &members_;
    if (!s.scenes) s.scenes = &scenes_;
    if (!s.wall) s.wall = &wall_;
    if (!s.zones) s.zones = &zones_;
    s.on_shutdown = [this] { shutdown_requested = true; };
    if (configure) configure(*this, s);
    api::ApiServerConfig cfg;
    cfg.threaded = false;
    cfg.make_engine = [this]() -> Result<std::shared_ptr<engine::Engine>> { return rig_.make_engine(); };
    server_ = std::make_unique<api::ApiServer>(rig_.engine(), rig_.clock(), s, cfg);
    server_->add_transport(transport_);
    for (auto* t : more_transports) server_->add_transport(*t);
    (void)server_->start();
    client_ = transport_.connect();
    rig_.start();
  }
  ~ApiHarness() { server_->stop(); }

  // Sends a request and returns its response (events received meanwhile are kept in events()).
  api::Json call(const std::string& method, api::Json params = api::Json::object()) {
    const int id = next_id_++;
    client_->send(
        api::dump(api::Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}));
    server_->run_pending();
    return response(id);
  }
  // The same, to one zone.
  api::Json call_in(const std::string& zone, const std::string& method,
                    api::Json params = api::Json::object()) {
    const int id = next_id_++;
    client_->send(api::dump(api::Json{{"jsonrpc", "2.0"},
                                      {"huysync", 1},
                                      {"zone", zone},
                                      {"id", id},
                                      {"method", method},
                                      {"params", params}}));
    server_->run_pending();
    return response(id);
  }
  // Sends a request without running anything: its response arrives with the next call(), in events().
  int post(const std::string& method, api::Json params = api::Json::object()) {
    const int id = next_id_++;
    client_->send(
        api::dump(api::Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}));
    return id;
  }
  api::Json raw(const std::string& text) {
    client_->send(text);
    server_->run_pending();
    auto msgs = client_->take_all();
    return msgs.empty() ? api::Json() : api::Json::parse(msgs.back());
  }
  api::Json response(int id) {
    for (auto& m : client_->take_all()) {
      auto j = api::Json::parse(m);
      if (j.contains("id") && j["id"] == id) {
        pending_.push_back(j);
      } else {
        events_.push_back(j);
      }
    }
    for (auto it = pending_.begin(); it != pending_.end(); ++it) {
      if ((*it)["id"] == id) {
        auto j = *it;
        pending_.erase(it);
        return j;
      }
    }
    return api::Json();
  }
  static std::string error_kind(const api::Json& r) {
    return r.contains("error") ? r["error"]["data"]["kind"].get<std::string>() : std::string("ok");
  }
  void run(Duration d) {
    rig_.run_for(d, [&] { server_->run_pending(); });
    for (auto& m : client_->take_all()) events_.push_back(api::Json::parse(m));
  }
  std::vector<api::Json>& events() { return events_; }

  SimRig& rig() { return rig_; }
  engine::Engine& engine() { return rig_.engine(); }
  backends::fake::FakeProvider& provider() { return provider_; }
  backends::fake::FakeBluetooth& bluetooth() { return bluetooth_; }
  MemoryProfiles& profiles() { return profiles_; }
  MemoryMembers& members() { return members_; }
  MemoryProfiles& scenes() { return scenes_; }
  util::FakeWallClock& wall() { return wall_; }
  MemoryZones& zones() { return zones_; }
  api::ApiServer& server() { return *server_; }
  // Other transports to serve alongside the test's own (an MQTT bridge, P27); set by `configure`.
  std::vector<api::Transport*> more_transports;
  api::InProcessTransport& transport() { return transport_; }
  bool shutdown_requested = false;

 private:
  SimRig rig_;
  backends::fake::FakeProvider provider_;
  backends::fake::FakeBluetooth bluetooth_;
  TestSources sources_;
  MemoryProfiles profiles_;
  MemoryMembers members_;
  MemoryProfiles scenes_;
  util::FakeWallClock wall_{1'790'000'000};
  MemoryZones zones_;
  api::InProcessTransport transport_;
  std::unique_ptr<api::ApiServer> server_;
  std::shared_ptr<api::InProcessTransport::Client> client_;
  std::vector<api::Json> events_;
  std::vector<api::Json> pending_;
  int next_id_ = 1;
};

}  // namespace huysync::test
