#include "tls/tls.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::backends::tls;

namespace {

constexpr std::int64_t kNow = 1'795'000'000;  // 2026-11-17
const std::vector<std::string> kIps{"192.168.1.20"};
const std::vector<std::string> kNames{"laptop.local", "localhost"};

std::string slurp(const std::filesystem::path& p) {
  std::ifstream f(p);
  std::ostringstream s;
  s << f.rdbuf();
  return s.str();
}

// A TLS client over one end of a socket pair, trusting only `ca_pem`, expecting `host`.
struct Client {
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  int fd;
  Client(int f, const std::string& ca_pem, const char* host) : fd(f) {
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    REQUIRE(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, nullptr, 0) == 0);
    REQUIRE(mbedtls_x509_crt_parse(&ca, reinterpret_cast<const unsigned char*>(ca_pem.c_str()),
                                   ca_pem.size() + 1) == 0);
    REQUIRE(mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) == 0);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &ca, nullptr);
    // The dates are checked against the real clock, which a test must not depend on; everything else
    // (the chain, the names, the signatures) is checked as a phone would.
    mbedtls_ssl_conf_verify(
        &conf,
        [](void*, mbedtls_x509_crt*, int, std::uint32_t* flags) {
          *flags &= ~static_cast<std::uint32_t>(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
          return 0;
        },
        nullptr);
    REQUIRE(mbedtls_ssl_setup(&ssl, &conf) == 0);
    REQUIRE(mbedtls_ssl_set_hostname(&ssl, host) == 0);
    mbedtls_ssl_set_bio(
        &ssl, &fd,
        [](void* c, const unsigned char* b, std::size_t n) {
          const ssize_t r = ::send(*static_cast<int*>(c), b, n, MSG_NOSIGNAL);
          return r >= 0 ? static_cast<int>(r) : MBEDTLS_ERR_SSL_WANT_WRITE;
        },
        [](void* c, unsigned char* b, std::size_t n) {
          const ssize_t r = ::recv(*static_cast<int*>(c), b, n, 0);
          return r >= 0 ? static_cast<int>(r) : MBEDTLS_ERR_SSL_WANT_READ;
        },
        nullptr);
  }
  ~Client() {
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
  }
};

// Runs both sides of the handshake, a step each, until the client is done or fails.
int handshake(Client& c, TlsSession& s) {
  char buf[64];
  for (int i = 0; i < 200; ++i) {
    const int r = mbedtls_ssl_handshake(&c.ssl);
    if (r == 0) return 0;
    if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) return r;
    if (s.read(buf, sizeof(buf)) == TlsSession::kFail) return -1;
  }
  return -2;
}

}  // namespace

TEST_CASE("the local authority is a CA for ten years; the server certificate names exactly this computer",
          "[tls]") {
  const auto ca = make_authority("laptop", kNow);
  REQUIRE(ca.ok());
  const auto ci = inspect(ca->cert_pem);
  REQUIRE(ci->ca);
  REQUIRE(ci->not_after > kNow + 3649LL * 86400);
  const auto server = issue_server(*ca, kIps, kNames, kNow);
  REQUIRE(server.ok());
  const auto si = inspect(server->cert_pem);
  REQUIRE_FALSE(si->ca);
  REQUIRE(si->ips == kIps);
  REQUIRE(si->names == kNames);
  REQUIRE(si->not_after <= kNow + 397LL * 86400);  // what iPhones accept
  REQUIRE(si->sha256.size() == 32 * 3 - 1);
  REQUIRE_FALSE(needs_reissue(*si, kIps, kNames, kNow + 86400));
  REQUIRE(needs_reissue(*si, std::vector<std::string>{"192.168.1.21"}, kNames, kNow));
  REQUIRE(needs_reissue(*si, kIps, kNames, kNow + 380LL * 86400));  // within 30 days of its end
  REQUIRE_FALSE(inspect("not a certificate").ok());
  REQUIRE_FALSE(issue_server(*ca, {}, {}, kNow).ok());
}

TEST_CASE("the authority's files are kept, keys owner-only, the server certificate issued again when needed",
          "[tls]") {
  test::TempDir dir;
  LocalAuthority la(dir.path() / "tls");
  const auto first = la.ensure(kIps, kNames, "laptop", kNow);
  REQUIRE(first.ok());
  struct stat st{};
  REQUIRE(::stat((dir.path() / "tls" / "authority.key").c_str(), &st) == 0);
  REQUIRE((st.st_mode & 0777) == 0600);
  REQUIRE(::stat((dir.path() / "tls" / "server.key").c_str(), &st) == 0);
  REQUIRE((st.st_mode & 0777) == 0600);
  const auto again = la.ensure(kIps, kNames, "laptop", kNow + 3600);
  REQUIRE(again->server.cert_pem == first->server.cert_pem);  // nothing changed: nothing issued
  const std::vector<std::string> moved{"192.168.1.33"};
  const auto other = la.ensure(moved, kNames, "laptop", kNow + 7200);
  REQUIRE(other->server.cert_pem != first->server.cert_pem);
  REQUIRE(other->authority.cert_pem == first->authority.cert_pem);  // phones keep trusting it
  REQUIRE(slurp(dir.path() / "tls" / "server.crt") == other->server.cert_pem);
}

TEST_CASE("a phone that trusts the authority completes a TLS handshake and exchanges data", "[tls]") {
  test::TempDir dir;
  LocalAuthority la(dir.path());
  const auto b = la.ensure(kIps, kNames, "laptop", kNow);
  REQUIRE(b.ok());
  int sv[2];
  REQUIRE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, sv) == 0);
  auto server = TlsServer::create(b->server, b->authority.cert_pem);
  REQUIRE(server.ok());
  auto session = (*server)->accept(sv[0]);
  REQUIRE(session.ok());
  {
    Client c(sv[1], b->authority.cert_pem, "laptop.local");
    REQUIRE(handshake(c, **session) == 0);
    REQUIRE(mbedtls_ssl_write(&c.ssl, reinterpret_cast<const unsigned char*>("hello"), 5) == 5);
    char buf[16];
    long n = TlsSession::kWant;
    for (int i = 0; i < 20 && n == TlsSession::kWant; ++i) n = (*session)->read(buf, sizeof(buf));
    REQUIRE(n == 5);
    REQUIRE(std::string(buf, 5) == "hello");
    REQUIRE((*session)->write("world", 5) == 5);
    unsigned char got[16];
    int m = MBEDTLS_ERR_SSL_WANT_READ;
    for (int i = 0;
         i < 20 && (m == MBEDTLS_ERR_SSL_WANT_READ || m == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET); ++i)
      m = mbedtls_ssl_read(&c.ssl, got, sizeof(got));
    REQUIRE(m == 5);
  }
  ::close(sv[0]);
  ::close(sv[1]);
}

TEST_CASE("a name the certificate does not carry fails the phone's check", "[tls]") {
  test::TempDir dir;
  LocalAuthority la(dir.path());
  const auto b = la.ensure(kIps, kNames, "laptop", kNow);
  int sv[2];
  REQUIRE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, sv) == 0);
  auto server = TlsServer::create(b->server, b->authority.cert_pem);
  auto session = (*server)->accept(sv[0]);
  {
    Client c(sv[1], b->authority.cert_pem, "someone-else.local");
    REQUIRE(handshake(c, **session) != 0);
  }
  ::close(sv[0]);
  ::close(sv[1]);
}

TEST_CASE("the iOS profile carries the authority as a root certificate", "[tls]") {
  const auto ca = make_authority("laptop", kNow);
  const std::string profile = mobileconfig(ca->cert_pem, "laptop <&>");
  REQUIRE(profile.find("com.apple.security.root") != std::string::npos);
  REQUIRE(profile.find("laptop &lt;&amp;&gt;") != std::string::npos);
  REQUIRE(profile.find("-----BEGIN") == std::string::npos);  // the body only, as base64 data
  REQUIRE(mobileconfig(ca->cert_pem, "laptop") ==
          mobileconfig(ca->cert_pem, "laptop"));  // stable identifiers
}
