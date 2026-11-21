// The phone listener over HTTPS (P19): one port, TLS for everything, plain HTTP only for the setup page.
// Everything stays on 127.0.0.1 with a port the system picks; the certificates live in a temp directory.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>

#include <arpa/inet.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "http/http_transport.hpp"
#include "support/temp_dir.hpp"
#include "tls/tls.hpp"

using namespace huysync;
using namespace std::chrono_literals;

namespace {

constexpr std::int64_t kNow = 1'795'000'000;

struct NullSink final : api::TransportSink {
  void on_open(api::ClientId) override {}
  void on_message(api::ClientId, std::string) override {}
  void on_close(api::ClientId) override {}
};

int connect_to(std::uint16_t port) {
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  timeval tv{2, 0};  // a broken server fails the test instead of hanging it
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  REQUIRE(::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
  return fd;
}

std::string plain(std::uint16_t port, const std::string& request) {
  const int fd = connect_to(port);
  REQUIRE(::send(fd, request.data(), request.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(request.size()));
  std::string out;
  char buf[4096];
  for (ssize_t n; (n = ::recv(fd, buf, sizeof(buf), 0)) > 0;) out.append(buf, static_cast<std::size_t>(n));
  ::close(fd);
  return out;
}

// One HTTPS request from a client that trusts only `ca_pem` (dates aside: the real clock is not the test's).
std::string secure(std::uint16_t port, const std::string& ca_pem, const std::string& request) {
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&conf);
  mbedtls_x509_crt_init(&ca);
  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&drbg);
  int fd = connect_to(port);
  REQUIRE(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, nullptr, 0) == 0);
  REQUIRE(mbedtls_x509_crt_parse(&ca, reinterpret_cast<const unsigned char*>(ca_pem.c_str()),
                                 ca_pem.size() + 1) == 0);
  REQUIRE(mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT) == 0);
  mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
  mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf, &ca, nullptr);
  mbedtls_ssl_conf_verify(
      &conf,
      [](void*, mbedtls_x509_crt*, int, std::uint32_t* flags) {
        *flags &= ~static_cast<std::uint32_t>(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
        return 0;
      },
      nullptr);
  REQUIRE(mbedtls_ssl_setup(&ssl, &conf) == 0);
  REQUIRE(mbedtls_ssl_set_hostname(&ssl, "localhost") == 0);
  mbedtls_ssl_set_bio(
      &ssl, &fd,
      [](void* c, const unsigned char* b, std::size_t n) {
        const ssize_t r = ::send(*static_cast<int*>(c), b, n, MSG_NOSIGNAL);
        return r >= 0 ? static_cast<int>(r) : -1;
      },
      [](void* c, unsigned char* b, std::size_t n) {
        const ssize_t r = ::recv(*static_cast<int*>(c), b, n, 0);
        return r >= 0 ? static_cast<int>(r) : -1;
      },
      nullptr);
  const int hs = mbedtls_ssl_handshake(&ssl);
  std::string out;
  if (hs == 0) {
    REQUIRE(mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(request.data()), request.size()) ==
            static_cast<int>(request.size()));
    unsigned char buf[4096];
    for (;;) {
      const int n = mbedtls_ssl_read(&ssl, buf, sizeof(buf));
      if (n == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
      if (n <= 0) break;
      out.append(reinterpret_cast<const char*>(buf), static_cast<std::size_t>(n));
    }
  } else {
    out = "handshake failed " + std::to_string(hs);
  }
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_x509_crt_free(&ca);
  mbedtls_ctr_drbg_free(&drbg);
  mbedtls_entropy_free(&entropy);
  ::close(fd);
  return out;
}

}  // namespace

TEST_CASE("remote_05_the_phone_listener_speaks_https_and_plain_http_gets_only_the_setup_page",
          "[webui][integration][remote][tls]") {
  test::TempDir dir;
  backends::tls::LocalAuthority authority(dir.path() / "tls");
  const std::vector<std::string> ips{"127.0.0.1"};
  const std::vector<std::string> names{"localhost"};
  const auto b = authority.ensure(ips, names, "testbox", kNow);
  REQUIRE(b.ok());
  auto tls = backends::tls::TlsServer::create(b->server, b->authority.cert_pem);
  REQUIRE(tls.ok());

  webui::HttpConfig hc;
  hc.static_dir = std::string(HUYSYNC_TEST_WEBUI_DIR);
  hc.token = std::string(64, 'f');
  hc.remote_port = 0;
  hc.remote_bind = "127.0.0.1";
  hc.pair = [](std::string_view, std::string_view) -> Result<std::string> {
    return Error{ErrorCode::kPermission, "no"};
  };
  hc.authorise_device = [](std::string_view) -> std::optional<webui::DeviceGrant> { return std::nullopt; };
  hc.remote_tls = *tls;
  hc.authority_pem = b->authority.cert_pem;
  hc.authority_profile = backends::tls::mobileconfig(b->authority.cert_pem, "testbox");
  hc.authority_sha256 = b->authority_info.sha256;
  webui::HttpTransport http(hc);
  NullSink sink;
  REQUIRE(http.start(sink).ok());
  const auto rp = http.remote_port();
  const std::string host = "Host: 127.0.0.1:" + std::to_string(rp) + "\r\n";

  // Plain HTTP: the setup page, the certificate and the profile; the page and the API are not there.
  const std::string setup = plain(rp, "GET / HTTP/1.1\r\n" + host + "\r\n");
  REQUIRE(setup.starts_with("HTTP/1.1 200"));
  REQUIRE(setup.find(b->authority_info.sha256) != std::string::npos);
  REQUIRE(setup.find("https://127.0.0.1:" + std::to_string(rp) + "/") != std::string::npos);
  REQUIRE(plain(rp, "GET /authority.crt HTTP/1.1\r\n" + host + "\r\n").find("BEGIN CERTIFICATE") !=
          std::string::npos);
  REQUIRE(
      plain(rp, "GET /huysync.mobileconfig HTTP/1.1\r\n" + host + "\r\n").find("com.apple.security.root") !=
      std::string::npos);
  const std::string api = plain(rp, "POST /api/pair HTTP/1.1\r\n" + host + "Content-Length: 2\r\n\r\n{}");
  REQUIRE(api.find("Set up this phone") != std::string::npos);  // not the pairing endpoint
  REQUIRE(plain(rp, "GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n").starts_with("HTTP/1.1 403"));

  // HTTPS: the web UI itself, its CSP naming the secure WebSocket.
  const std::string page =
      secure(rp, b->authority.cert_pem, "GET / HTTP/1.1\r\n" + host + "Connection: close\r\n\r\n");
  REQUIRE(page.starts_with("HTTP/1.1 200"));
  REQUIRE(page.find("wss://127.0.0.1:" + std::to_string(rp)) != std::string::npos);
  REQUIRE(page.find("<html") != std::string::npos);
  // A client that trusts some other authority refuses the connection.
  const auto other = backends::tls::make_authority("elsewhere", kNow);
  REQUIRE(secure(rp, other->cert_pem, "GET / HTTP/1.1\r\n" + host + "\r\n").starts_with("handshake failed"));
  http.stop();
}
