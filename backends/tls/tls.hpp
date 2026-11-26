// HTTPS for the phone remote, with Mbed TLS (Apache-2.0, fetched and linked statically).
//   Certificates  a local certificate authority made once per computer (EC P-256, ten years), and a
//                 server certificate it signs for this computer's LAN addresses and names (397 days, so
//                 iPhones accept it; issued again before it ends or when the addresses change). Phones
//                 trust the authority once (its certificate, or an iOS profile, from the remote's setup
//                 page); everything after that is ordinary HTTPS.
//   LocalAuthority  keeps them as files in the daemon's config directory: the two private keys owner-only
//                 (0600), written whole and renamed into place. They never leave the computer.
//   TlsServer / TlsSession  TLS 1.2 and 1.3 on a non-blocking socket the HTTP transport already owns.
// Thread-safety: a TlsServer may make sessions from one thread at a time; a session belongs to the HTTP
// transport's I/O thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "huysync/util/result.hpp"

#include "net/net.hpp"

namespace huysync::backends::tls {

struct KeyPair {
  std::string cert_pem;
  std::string key_pem;
};

// The authority: a self-signed CA named after this computer.
Result<KeyPair> make_authority(std::string_view computer, std::int64_t now_unix);
// A server certificate the authority signs, for these IPv4 addresses (dotted quads) and DNS names.
Result<KeyPair> issue_server(const KeyPair& authority, std::span<const std::string> ips,
                             std::span<const std::string> names, std::int64_t now_unix);

struct CertInfo {
  std::int64_t not_after = 0;  // unix seconds
  std::vector<std::string> ips;
  std::vector<std::string> names;
  std::string sha256;  // of the certificate, upper-case hex pairs joined by ':' (what phones show)
  bool ca = false;
};
Result<CertInfo> inspect(std::string_view cert_pem);

inline constexpr std::int64_t kRenewBefore = 30LL * 24 * 3600;
// True when a server certificate should be issued again: within 30 days of its end, or not covering
// exactly these addresses and names.
bool needs_reissue(const CertInfo& server, std::span<const std::string> ips,
                   std::span<const std::string> names, std::int64_t now_unix);

// An iOS configuration profile that installs the authority (iOS then asks the user to trust it).
std::string mobileconfig(std::string_view ca_cert_pem, std::string_view computer);

struct Bundle {
  KeyPair authority;  // its key stays here; only the certificate is ever served
  KeyPair server;
  CertInfo authority_info;
};

class LocalAuthority {
 public:
  explicit LocalAuthority(std::filesystem::path dir) : dir_(std::move(dir)) {}
  // Loads what is there, makes the authority the first time, and issues the server certificate again
  // when needed.
  Result<Bundle> ensure(std::span<const std::string> ips, std::span<const std::string> names,
                        std::string_view computer, std::int64_t now_unix);

 private:
  std::filesystem::path dir_;
};

class TlsSession {
 public:
  static constexpr long kWant = -1;  // the socket has nothing more now (or can take nothing)
  static constexpr long kFail = -2;  // the connection is broken: close it
  virtual ~TlsSession() = default;
  // Decrypted bytes (> 0), 0 when the peer closed, or kWant / kFail. Drives the handshake first.
  virtual long read(char* buf, std::size_t n) = 0;
  // How many of `n` bytes were taken (> 0), or kWant / kFail.
  virtual long write(const char* buf, std::size_t n) = 0;
  // The handshake or a write is waiting for the socket to take more: poll for writing.
  [[nodiscard]] virtual bool wants_write() const = 0;
};

class TlsServer {
 public:
  static Result<std::shared_ptr<TlsServer>> create(const KeyPair& server, const std::string& chain_pem);
  virtual ~TlsServer() = default;
  // A session on `fd`, which stays owned by the caller and must outlive the session.
  virtual Result<std::unique_ptr<TlsSession>> accept(net::Handle fd) = 0;
};

// A TLS client for talking to Google Cast receivers on the home network. It does not check the receiver's
// certificate: Cast devices carry certificates from Google's own device authority, which is not available
// here, and nothing secret is sent to them (only the address of the video to show).
class TlsClient {
 public:
  static Result<std::shared_ptr<TlsClient>> create();
  virtual ~TlsClient() = default;
  // A session on `fd` (connected; owned by the caller, outliving the session). This client must outlive
  // the session too.
  virtual Result<std::unique_ptr<TlsSession>> connect(net::Handle fd) = 0;
};

}  // namespace huysync::backends::tls
