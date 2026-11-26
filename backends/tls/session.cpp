// TlsServer and TlsSession over Mbed TLS, on a non-blocking socket owned by the HTTP transport.
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include "net/net.hpp"
#include "tls.hpp"

namespace huysync::backends::tls {
namespace {

// Mbed TLS moves its records through these, on the socket the caller owns (net.hpp: Unix or Windows).
int send_cb(void* ctx, const unsigned char* buf, std::size_t len) {
  const auto h = *static_cast<net::Handle*>(ctx);
  const auto r = net::send_some(h, {reinterpret_cast<const char*>(buf), len});
  if (r.state == net::Io::kOk) return static_cast<int>(r.n);
  if (r.state == net::Io::kWouldBlock) return MBEDTLS_ERR_SSL_WANT_WRITE;
  return MBEDTLS_ERR_NET_SEND_FAILED;
}

int recv_cb(void* ctx, unsigned char* buf, std::size_t len) {
  const auto h = *static_cast<net::Handle*>(ctx);
  const auto r = net::recv_some(h, {reinterpret_cast<char*>(buf), len});
  if (r.state == net::Io::kOk) return static_cast<int>(r.n);
  if (r.state == net::Io::kClosed) return 0;  // the peer closed
  if (r.state == net::Io::kWouldBlock) return MBEDTLS_ERR_SSL_WANT_READ;
  return MBEDTLS_ERR_NET_RECV_FAILED;
}

class MbedSession final : public TlsSession {
 public:
  MbedSession(net::Handle fd, const mbedtls_ssl_config& conf) : fd_(fd) {
    mbedtls_ssl_init(&ssl_);
    ok_ = mbedtls_ssl_setup(&ssl_, &conf) == 0;
    mbedtls_ssl_set_bio(&ssl_, &fd_, send_cb, recv_cb, nullptr);
  }
  ~MbedSession() override { mbedtls_ssl_free(&ssl_); }
  MbedSession(const MbedSession&) = delete;
  MbedSession& operator=(const MbedSession&) = delete;
  [[nodiscard]] bool ok() const { return ok_; }

  long read(char* buf, std::size_t n) override {
    if (!handshake()) return failed_ ? kFail : kWant;
    for (;;) {
      const int r = mbedtls_ssl_read(&ssl_, reinterpret_cast<unsigned char*>(buf), n);
      if (r > 0) return r;
      if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
      if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;  // TLS 1.3 bookkeeping
      if (r == MBEDTLS_ERR_SSL_WANT_READ) return kWant;
      if (r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        want_write_ = true;
        return kWant;
      }
      return kFail;
    }
  }

  long write(const char* buf, std::size_t n) override {
    if (!handshake()) return failed_ ? kFail : kWant;
    const int r = mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(buf), n);
    want_write_ = r == MBEDTLS_ERR_SSL_WANT_WRITE;
    if (r > 0) return r;
    if (r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_WANT_READ) return kWant;
    return kFail;
  }

  [[nodiscard]] bool wants_write() const override { return want_write_; }

 private:
  bool handshake() {
    if (done_) return true;
    if (failed_) return false;
    const int r = mbedtls_ssl_handshake(&ssl_);
    want_write_ = r == MBEDTLS_ERR_SSL_WANT_WRITE;
    if (r == 0) {
      done_ = true;
      return true;
    }
    if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) failed_ = true;
    return false;
  }

  net::Handle fd_;
  mbedtls_ssl_context ssl_;
  bool ok_ = false;
  bool done_ = false;
  bool failed_ = false;
  bool want_write_ = false;
};

class MbedServer final : public TlsServer {
 public:
  MbedServer() {
    mbedtls_ssl_config_init(&conf_);
    mbedtls_x509_crt_init(&chain_);
    mbedtls_pk_init(&key_);
    mbedtls_entropy_init(&entropy_);
    mbedtls_ctr_drbg_init(&drbg_);
  }
  ~MbedServer() override {
    mbedtls_ctr_drbg_free(&drbg_);
    mbedtls_entropy_free(&entropy_);
    mbedtls_pk_free(&key_);
    mbedtls_x509_crt_free(&chain_);
    mbedtls_ssl_config_free(&conf_);
  }
  MbedServer(const MbedServer&) = delete;
  MbedServer& operator=(const MbedServer&) = delete;

  Status init(const KeyPair& server, const std::string& chain_pem) {
    if (psa_crypto_init() != PSA_SUCCESS) return Error{ErrorCode::kInternal, "PSA crypto could not start"};
    static constexpr char kPersonal[] = "huysync-tls-server";
    int r = mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_,
                                  reinterpret_cast<const unsigned char*>(kPersonal), sizeof(kPersonal) - 1);
    // The server's certificate first, then the authority: a phone that trusts the authority can check the
    // chain.
    const std::string chain = server.cert_pem + chain_pem;
    if (r == 0)
      r = mbedtls_x509_crt_parse(&chain_, reinterpret_cast<const unsigned char*>(chain.c_str()),
                                 chain.size() + 1);
    if (r == 0)
      r = mbedtls_pk_parse_key(&key_, reinterpret_cast<const unsigned char*>(server.key_pem.c_str()),
                               server.key_pem.size() + 1, nullptr, 0, mbedtls_ctr_drbg_random, &drbg_);
    if (r == 0)
      r = mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (r != 0) return Error{ErrorCode::kInternal, "TLS set-up failed (Mbed TLS " + std::to_string(r) + ")"};
    mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
    mbedtls_ssl_conf_min_tls_version(&conf_, MBEDTLS_SSL_VERSION_TLS1_2);
    r = mbedtls_ssl_conf_own_cert(&conf_, &chain_, &key_);
    if (r != 0)
      return Error{ErrorCode::kInternal, "TLS certificate refused (Mbed TLS " + std::to_string(r) + ")"};
    return ok_status();
  }

  Result<std::unique_ptr<TlsSession>> accept(net::Handle fd) override {
    auto s = std::make_unique<MbedSession>(fd, conf_);
    if (!s->ok()) return Error{ErrorCode::kInternal, "TLS session could not start"};
    return std::unique_ptr<TlsSession>(std::move(s));
  }

 private:
  mbedtls_ssl_config conf_;
  mbedtls_x509_crt chain_;
  mbedtls_pk_context key_;
  mbedtls_entropy_context entropy_;
  mbedtls_ctr_drbg_context drbg_;
};

class MbedClient final : public TlsClient {
 public:
  MbedClient() {
    mbedtls_ssl_config_init(&conf_);
    mbedtls_entropy_init(&entropy_);
    mbedtls_ctr_drbg_init(&drbg_);
  }
  ~MbedClient() override {
    mbedtls_ctr_drbg_free(&drbg_);
    mbedtls_entropy_free(&entropy_);
    mbedtls_ssl_config_free(&conf_);
  }
  MbedClient(const MbedClient&) = delete;
  MbedClient& operator=(const MbedClient&) = delete;

  Status init() {
    if (psa_crypto_init() != PSA_SUCCESS) return Error{ErrorCode::kInternal, "PSA crypto could not start"};
    static constexpr char kPersonal[] = "huysync-tls-client";
    int r = mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_,
                                  reinterpret_cast<const unsigned char*>(kPersonal), sizeof(kPersonal) - 1);
    if (r == 0)
      r = mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (r != 0) return Error{ErrorCode::kInternal, "TLS set-up failed (Mbed TLS " + std::to_string(r) + ")"};
    mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
    mbedtls_ssl_conf_min_tls_version(&conf_, MBEDTLS_SSL_VERSION_TLS1_2);
    // See tls.hpp: a Cast receiver's certificate cannot be checked here, and nothing secret is sent.
    mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_NONE);
    return ok_status();
  }

  Result<std::unique_ptr<TlsSession>> connect(net::Handle fd) override {
    auto s = std::make_unique<MbedSession>(fd, conf_);
    if (!s->ok()) return Error{ErrorCode::kInternal, "TLS session could not start"};
    return std::unique_ptr<TlsSession>(std::move(s));
  }

 private:
  mbedtls_ssl_config conf_;
  mbedtls_entropy_context entropy_;
  mbedtls_ctr_drbg_context drbg_;
};

}  // namespace

Result<std::shared_ptr<TlsClient>> TlsClient::create() {
  auto c = std::make_shared<MbedClient>();
  if (auto st = c->init(); !st) return st.error();
  return std::shared_ptr<TlsClient>(std::move(c));
}

Result<std::shared_ptr<TlsServer>> TlsServer::create(const KeyPair& server, const std::string& chain_pem) {
  auto s = std::make_shared<MbedServer>();
  if (auto st = s->init(server, chain_pem); !st) return st.error();
  return std::shared_ptr<TlsServer>(std::move(s));
}

}  // namespace huysync::backends::tls
