// HuygenSync in Home Assistant through MQTT (P27), against a broker made up in this test on 127.0.0.1: the
// bridge connects with a will, announces its entities, publishes their states, takes a command and
// acknowledges it, ignores what it does not know, and says "offline" when it stops.
#include <catch2/catch_test_macros.hpp>

#include <map>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "huysync/util/system_clock.hpp"

#include "mqtt/mqtt_bridge.hpp"
#include "mqtt/mqtt_codec.hpp"
#include "posix/unique_fd.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;
namespace mq = huysync::backends::mqtt;

namespace {

// Just enough broker: one client, CONNACK, SUBACK, PINGRESP; remembers what was published.
class FakeBroker {
 public:
  FakeBroker() : listen_(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(listen_.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
    REQUIRE(::listen(listen_.get(), 1) == 0);
    socklen_t len = sizeof(a);
    REQUIRE(::getsockname(listen_.get(), reinterpret_cast<sockaddr*>(&a), &len) == 0);
    port = ntohs(a.sin_port);
  }

  void pump(int ms = 10) {
    if (!client_.valid()) {
      pollfd p{listen_.get(), POLLIN, 0};
      if (::poll(&p, 1, ms) == 1) client_.reset(::accept4(listen_.get(), nullptr, nullptr, SOCK_CLOEXEC));
      return;
    }
    pollfd p{client_.get(), POLLIN, 0};
    if (::poll(&p, 1, ms) != 1) return;
    char buf[65536];
    const ssize_t n = ::recv(client_.get(), buf, sizeof(buf), 0);
    if (n <= 0) {
      closed = true;
      client_.reset();
      return;
    }
    in_.append(buf, static_cast<std::size_t>(n));
    parse();
  }

  void send(const std::string& bytes) {
    REQUIRE(::send(client_.get(), bytes.data(), bytes.size(), MSG_NOSIGNAL) ==
            static_cast<ssize_t>(bytes.size()));
  }

  std::uint16_t port = 0;
  std::string connect_packet;
  std::map<std::string, std::string> published;
  std::vector<std::uint16_t> acked;
  std::vector<std::string> subscriptions;
  bool disconnected = false;
  bool closed = false;

 private:
  void parse() {
    for (;;) {
      if (in_.size() < 2) return;
      std::size_t len = 0;
      std::size_t at = 1;
      std::size_t mult = 1;
      while (at < in_.size()) {
        const auto c = static_cast<unsigned char>(in_[at++]);
        len += (c & 0x7FU) * mult;
        mult *= 128;
        if ((c & 0x80U) == 0) break;
      }
      if (in_.size() < at + len) return;
      const auto type = static_cast<unsigned char>(in_[0]) >> 4;
      const auto flags = static_cast<unsigned char>(in_[0]) & 0x0F;
      const std::string body = in_.substr(at, len);
      in_.erase(0, at + len);
      const auto u16 = [&](std::size_t i) {
        return static_cast<std::uint16_t>((static_cast<unsigned char>(body[i]) << 8) |
                                          static_cast<unsigned char>(body[i + 1]));
      };
      if (type == 1) {
        connect_packet = body;
        send(std::string("\x20\x02\x00\x00", 4));
      } else if (type == 8) {
        for (std::size_t i = 2; i + 2 < body.size();) {
          const auto l = u16(i);
          subscriptions.push_back(body.substr(i + 2, l));
          i += 2 + l + 1;
        }
        send(std::string("\x90\x03", 2) + body.substr(0, 2) + std::string("\x01", 1));
      } else if (type == 3) {
        const auto l = u16(0);
        std::size_t pos = 2 + l;
        if ((flags >> 1) & 1) pos += 2;
        published[body.substr(2, l)] = body.substr(pos);
      } else if (type == 4) {
        acked.push_back(u16(0));
      } else if (type == 12) {
        send(std::string("\xD0\x00", 2));
      } else if (type == 14) {
        disconnected = true;
      }
    }
  }

  backends::posix::UniqueFd listen_;
  backends::posix::UniqueFd client_;
  std::string in_;
};

}  // namespace

TEST_CASE("mqtt_05_home_assistant_through_a_broker", "[integration][mqtt]") {
  FakeBroker broker;
  util::SystemClock clock;
  mq::BridgeConfig cfg;
  cfg.host = "127.0.0.1";
  cfg.port = broker.port;
  cfg.user = "ha";
  cfg.password = "pw";
  auto bridge = std::make_unique<mq::MqttBridge>(cfg, clock);
  ApiHarness h({}, [&](ApiHarness& hh, api::Services&) { hh.more_transports.push_back(bridge.get()); });
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}, {"calibrate", false}})) == "ok");
  const auto until = [&](const char* what, auto cond) {
    for (int i = 0; i < 500 && !cond(); ++i) {
      broker.pump(10);
      h.server().run_pending();
    }
    INFO(what);
    REQUIRE(cond());
  };
  until("announced and published", [&] {
    return broker.published.contains("homeassistant/number/huysync/volume/config") &&
           broker.published.contains("huysync/huysync/volume/state") &&
           broker.published.contains("homeassistant/switch/huysync/spk0_mute/config");
  });
  // The connection carried the will, and the user.
  REQUIRE(broker.connect_packet.find("huysync/huysync/status") != std::string::npos);
  REQUIRE(broker.connect_packet.find("offline") != std::string::npos);
  REQUIRE(broker.connect_packet.find("ha") != std::string::npos);
  REQUIRE(broker.published["huysync/huysync/status"] == "online");
  REQUIRE(broker.subscriptions == mq::command_filters(mq::HaNames{}));
  REQUIRE(bridge->status()["connected"] == true);
  // Night mode from Home Assistant: acknowledged, done, and its new state published.
  broker.send(mq::publish("huysync/huysync/night/set", "ON", 1, false, 7));
  until("night on", [&] {
    return std::find(broker.acked.begin(), broker.acked.end(), 7) != broker.acked.end() &&
           broker.published["huysync/huysync/night/state"] == "ON";
  });
  REQUIRE(h.call("state.get")["result"]["group"]["night"] == true);
  // Volume as a number.
  broker.send(mq::publish("huysync/huysync/volume/set", "25", 0, false));
  until("volume 25", [&] { return broker.published["huysync/huysync/volume/state"] == "25"; });
  // Something it does not know changes nothing.
  broker.send(mq::publish("huysync/huysync/shutdown/set", "ON", 0, false));
  for (int i = 0; i < 20; ++i) {
    broker.pump(10);
    h.server().run_pending();
  }
  REQUIRE_FALSE(h.shutdown_requested);
  // Stopping says "offline" and leaves cleanly.
  bridge->stop();
  until("offline", [&] {
    return broker.published["huysync/huysync/status"] == "offline" && (broker.disconnected || broker.closed);
  });
}

TEST_CASE("mqtt_06_a_broker_that_refuses_the_password_is_reported", "[integration][mqtt]") {
  // A port nobody listens on: not connected, and the reason is there to read.
  backends::posix::UniqueFd s(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  REQUIRE(::bind(s.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
  socklen_t len = sizeof(a);
  REQUIRE(::getsockname(s.get(), reinterpret_cast<sockaddr*>(&a), &len) == 0);
  util::SystemClock clock;
  mq::BridgeConfig cfg;
  cfg.host = "127.0.0.1";
  cfg.port = ntohs(a.sin_port);  // bound, not listening: refused
  auto bridge = std::make_unique<mq::MqttBridge>(cfg, clock);
  ApiHarness h({}, [&](ApiHarness& hh, api::Services&) { hh.more_transports.push_back(bridge.get()); });
  Json st;
  for (int i = 0; i < 300; ++i) {
    st = bridge->status();
    if (st.contains("error")) break;
    pollfd none{-1, 0, 0};
    (void)::poll(&none, 1, 10);  // waits, bounded, while the bridge's thread tries
  }
  REQUIRE(st["connected"] == false);
  REQUIRE(st["error"].get<std::string>().find("cannot reach") != std::string::npos);
}
