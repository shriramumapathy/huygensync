#include "http/media_server.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "support/temp_dir.hpp"
#include "support/wav_writer.hpp"

using namespace huysync;
using namespace std::chrono_literals;

namespace {

struct Url {
  std::string host;
  int port = 0;
  std::string path;
};
Url parse(const std::string& u) {
  const auto h = u.find("//") + 2;
  const auto c = u.find(':', h);
  const auto p = u.find('/', c);
  return Url{u.substr(h, c - h), std::stoi(u.substr(c + 1, p - c - 1)), u.substr(p)};
}

// One request, the whole answer (the server closes after each).
std::string fetch(const std::string& url, const std::string& method = "GET", const std::string& extra = {},
                  const std::string& path_override = {}) {
  const Url u = parse(url);
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<std::uint16_t>(u.port));
  ::inet_pton(AF_INET, u.host.c_str(), &a.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
    ::close(fd);
    return "";
  }
  const std::string req = method + " " + (path_override.empty() ? u.path : path_override) +
                          " HTTP/1.1\r\nHost: x\r\n" + extra + "\r\n";
  (void)::send(fd, req.data(), req.size(), MSG_NOSIGNAL);
  std::string out;
  const auto end = std::chrono::steady_clock::now() + 3s;
  while (std::chrono::steady_clock::now() < end) {
    pollfd p{fd, POLLIN, 0};
    if (::poll(&p, 1, 200) <= 0) continue;
    char buf[65536];
    const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) break;
    out.append(buf, static_cast<std::size_t>(n));
  }
  ::close(fd);
  return out;
}
std::string body(const std::string& r) {
  const auto at = r.find("\r\n\r\n");
  return at == std::string::npos ? "" : r.substr(at + 4);
}

}  // namespace

TEST_CASE("the media server streams the opened video, by token, in ranges", "[webui][integration][watch]") {
  test::TempDir dir;
  std::string data(700 * 1024, '\0');  // more than one chunk
  for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<char>('a' + i % 26);
  const auto file = dir.path() / "Film.mp4";
  test::write_file(file, data);
  auto server = webui::make_media_server();
  REQUIRE(server.ok());
  auto& s = **server;
  REQUIRE_FALSE(s.publish((dir.path() / "missing.mp4").string()).ok());
  const auto link = s.publish(file.string());
  REQUIRE(link.ok());
  REQUIRE(link->local_url.starts_with("http://127.0.0.1:"));
  REQUIRE(link->lan_url.empty());  // not on the network until a TV needs it

  const auto whole = fetch(link->local_url);
  REQUIRE(whole.starts_with("HTTP/1.1 200 OK"));
  REQUIRE(whole.find("Content-Type: video/mp4") != std::string::npos);
  REQUIRE(body(whole) == data);

  const auto part = fetch(link->local_url, "GET", "Range: bytes=300000-300009\r\n");
  REQUIRE(part.starts_with("HTTP/1.1 206"));
  REQUIRE(body(part) == data.substr(300000, 10));
  REQUIRE(fetch(link->local_url, "GET", "Range: bytes=900000-\r\n").starts_with("HTTP/1.1 416"));
  const auto head = fetch(link->local_url, "HEAD");
  REQUIRE(head.starts_with("HTTP/1.1 200"));
  REQUIRE(body(head).empty());
  REQUIRE(fetch(link->local_url, "POST").starts_with("HTTP/1.1 405"));
  REQUIRE(fetch(link->local_url, "GET", "", "/media/" + std::string(64, '0')).starts_with("HTTP/1.1 404"));
  REQUIRE(fetch(link->local_url, "GET", "", "/etc/passwd").starts_with("HTTP/1.1 404"));

  // Shared with a TV: a second listener, answering that TV only.
  const auto shared = s.share_with("127.0.0.1");
  REQUIRE(shared.ok());
  REQUIRE_FALSE(shared->lan_url.empty());
  REQUIRE(body(fetch(shared->lan_url, "GET", "Range: bytes=0-4\r\n")) == "abcde");
  const auto other = s.share_with("127.0.0.2");  // a TV at another address: this computer is not it
  REQUIRE(other.ok());
  REQUIRE(fetch(other->lan_url).empty());  // closed without a word

  // A new file gets a new token; the old address stops working. Withdrawn: nothing is served.
  const auto again = s.publish(file.string());
  REQUIRE(again.ok());
  REQUIRE(again->local_url != link->local_url);
  REQUIRE(fetch(link->local_url).starts_with("HTTP/1.1 404"));
  s.withdraw();
  REQUIRE(fetch(again->local_url).starts_with("HTTP/1.1 404"));
}
