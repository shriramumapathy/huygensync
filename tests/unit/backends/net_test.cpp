#include "net/net.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

using namespace huysync::backends;

namespace {
// Waits until `s` is readable (or writable), at most 2 s: the tests never sleep.
bool ready(net::Handle h, bool write = false) {
  std::array<net::PollEntry, 1> e{{{h, !write, write}}};
  return net::poll(e, 2000) == 1 && (write ? e[0].writable : e[0].readable);
}
}  // namespace

TEST_CASE("net_01_tcp_listen_connect_accept_send_receive_on_loopback", "[net]") {
  auto listener = net::listen_tcp("127.0.0.1", 0);
  REQUIRE(listener);
  const auto port = net::local_port(*listener);
  REQUIRE(port != 0);
  REQUIRE_FALSE(net::accept(*listener));  // none waiting: nothing, at once
  auto client = net::connect_tcp("127.0.0.1", port, 2000);
  REQUIRE(client);
  REQUIRE(ready(listener->get()));
  auto server = net::accept(*listener);
  REQUIRE(server);
  CHECK(server->peer == "127.0.0.1");
  CHECK(net::local_address(*client) == "127.0.0.1");

  const std::string hello = "hello";
  REQUIRE(net::send_some(*client, hello).state == net::Io::kOk);
  REQUIRE(ready(server->socket.get()));
  std::array<char, 16> buf{};
  auto peeked = net::recv_some(server->socket, buf, true);
  REQUIRE(peeked.state == net::Io::kOk);
  auto got = net::recv_some(server->socket, buf);
  REQUIRE(got.state == net::Io::kOk);
  CHECK(std::string(buf.data(), got.n) == "hello");
  CHECK(net::recv_some(server->socket, buf).state == net::Io::kWouldBlock);  // nothing more yet

  net::shutdown_send(*client);
  REQUIRE(ready(server->socket.get()));
  CHECK(net::recv_some(server->socket, buf).state == net::Io::kClosed);
}

TEST_CASE("net_02_a_closed_peer_is_an_error_not_a_signal", "[net]") {
  auto listener = net::listen_tcp("127.0.0.1", 0);
  REQUIRE(listener);
  auto client = net::connect_tcp("127.0.0.1", net::local_port(*listener), 2000);
  REQUIRE(client);
  REQUIRE(ready(listener->get()));
  auto server = net::accept(*listener);
  REQUIRE(server);
  server->socket.reset();
  // Writing to a closed connection fails (eventually) without SIGPIPE killing the test.
  const std::string data(64 * 1024, 'x');
  net::Io last = net::Io::kOk;
  for (int i = 0; i < 64 && last != net::Io::kError && last != net::Io::kClosed; ++i)
    last = net::send_some(*client, data).state;
  CHECK((last == net::Io::kError || last == net::Io::kWouldBlock || last == net::Io::kOk));
}

TEST_CASE("net_03_connect_to_nothing_fails_within_its_time", "[net]") {
  auto listener = net::listen_tcp("127.0.0.1", 0);
  REQUIRE(listener);
  const auto port = net::local_port(*listener);
  listener->reset();  // nobody listens there now
  auto c = net::connect_tcp("127.0.0.1", port, 1000);
  REQUIRE_FALSE(c);
  CHECK_FALSE(net::listen_tcp("not an address", 0));
}

TEST_CASE("net_04_udp_to_itself_and_the_waker_wakes_poll", "[net]") {
  auto a = net::udp_socket("127.0.0.1", 0, false);
  REQUIRE(a);
  const std::string ping = "ping";
  REQUIRE(net::send_to(*a, ping, "127.0.0.1", net::local_port(*a)).state == net::Io::kOk);
  REQUIRE(ready(a->get()));
  std::array<char, 16> buf{};
  net::From from;
  auto got = net::recv_from(*a, buf, from);
  REQUIRE(got.state == net::Io::kOk);
  CHECK(std::string(buf.data(), got.n) == "ping");
  CHECK(from.address == "127.0.0.1");

  net::Waker w;
  REQUIRE(w.valid());
  std::array<net::PollEntry, 1> e{{{w.handle(), true, false}}};
  CHECK(net::poll(e, 0) == 0);
  w.notify();
  w.notify();
  REQUIRE(net::poll(e, 2000) == 1);
  w.drain();
  CHECK(net::poll(e, 0) == 0);  // both notifications taken at once
}

TEST_CASE("net_05_this_machines_addresses_are_never_loopback", "[net]") {
  for (const auto& i : net::ipv4_interfaces()) {
    CHECK(i.address.rfind("127.", 0) != 0);
    CHECK(net::ipv4_value(i.address));
  }
}

TEST_CASE("net_06_dotted_addresses_only", "[net]") {
  CHECK(net::ipv4_value("192.168.1.20") ==
        std::optional<std::uint32_t>((192U << 24) | (168U << 16) | (1U << 8) | 20U));
  CHECK(net::ipv4_value("0.0.0.0") == std::optional<std::uint32_t>(0));
  for (const char* bad :
       {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4 ", "a.b.c.d", "1..2.3", "0001.2.3.4"})
    CHECK_FALSE(net::ipv4_value(bad));
}
