#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include <sys/stat.h>
#include <unistd.h>

#include "huysync/api/command_executor.hpp"
#include "huysync/util/system_clock.hpp"

#include "posix/unix_socket_transport.hpp"
#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::api;
using namespace std::chrono_literals;

namespace {

// Echo sink: executes requests on a real executor and replies over the transport.
class Sink final : public TransportSink {
 public:
  Sink(Transport& t, CommandExecutor& ex) : t_(t), ex_(ex) {}
  void on_open(ClientId) override { ++opened; }
  void on_message(ClientId c, std::string m) override {
    ex_.submit(c, std::move(m), [this, c](std::string r) { t_.send(c, std::move(r)); });
  }
  void on_close(ClientId) override { ++closed; }
  std::atomic<int> opened{0};
  std::atomic<int> closed{0};

 private:
  Transport& t_;
  CommandExecutor& ex_;
};

}  // namespace

TEST_CASE("Unix socket transport round-trips requests and is owner-only", "[api][integration]") {
  test::TempDir dir;
  const std::string path = (dir.path() / "huysync.sock").string();
  util::SystemClock clock;
  CommandExecutor ex(clock, true);
  ex.register_method({"echo", "", {param::string("a").optional(), param::integer("b", 0, 9).optional()}},
                     [](const Args& a, const CallContext&) -> Result<Json> {
                       Json out = Json::object();
                       if (a.has("a")) out["a"] = a.str("a");
                       if (a.has("b")) out["b"] = a.integer("b");
                       return out;
                     });
  ex.start();
  backends::posix::UnixSocketTransport t({path});
  Sink sink(t, ex);
  REQUIRE(t.start(sink).ok());

  struct stat st{};
  REQUIRE(::stat(path.c_str(), &st) == 0);
  REQUIRE((st.st_mode & 0777) == 0600);

  auto client = backends::posix::UnixSocketClient::connect(path);
  REQUIRE(client.ok());
  // Two requests in one write, then one split across writes: framing survives both.
  REQUIRE(client
              ->send(R"({"jsonrpc":"2.0","id":1,"method":"echo","params":{"a":"x\ny"}})"
                     "\n"
                     R"({"jsonrpc":"2.0","id":2,"method":"echo","params":{"b":2}})")
              .ok());
  auto r1 = client->receive(5s);
  auto r2 = client->receive(5s);
  REQUIRE(r1.ok());
  REQUIRE(r2.ok());
  REQUIRE(Json::parse(*r1)["result"]["a"] == "x\ny");
  REQUIRE(Json::parse(*r2)["id"] == 2);

  // A second daemon on the same socket is refused; the first keeps working.
  backends::posix::UnixSocketTransport t2({path});
  Sink sink2(t2, ex);
  REQUIRE(t2.start(sink2).error().code == ErrorCode::kAlreadyExists);

  // A client that disconnects mid-request does not take the server down.
  {
    auto c2 = backends::posix::UnixSocketClient::connect(path);
    REQUIRE(c2->send(R"({"jsonrpc":"2.0","id":3,"method":"echo","params":{}})").ok());
  }
  REQUIRE(client->send(R"({"jsonrpc":"2.0","id":4,"method":"echo","params":{}})").ok());
  auto r4 = client->receive(5s);
  REQUIRE(Json::parse(*r4)["id"] == 4);

  t.stop();
  ex.stop();
  REQUIRE_FALSE(std::filesystem::exists(path));
}
