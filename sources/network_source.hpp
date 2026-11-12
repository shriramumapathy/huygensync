// NetworkSource: PCM from a sender over TCP, in the framed protocol of network_protocol.hpp.
// Contract:
//   - Binds to 127.0.0.1 unless allow_remote is set (finding 2: v12 accepted PCM from any host).
//   - A client must present the pairing token in its header; a wrong token, a bad header or a format other
//     than the one declared here closes that connection. One client at a time; a second is refused.
//   - Silence is not a disconnect (finding 13): a client stays connected however long it pauses; only a
//     closed or broken connection ends it, after which the source waits for the next client.
//   - Payload bytes are delivered byte-exactly, whatever the block and packet boundaries.
// NetworkSender: the client side, for tests and huysyncctl.
// Thread-safety: read() on the ingest thread; port() and interrupt() from any thread.
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "huysync/source/audio_source.hpp"

#include "network_protocol.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::sources {

struct NetworkSourceConfig {
  std::string bind = "127.0.0.1";
  std::uint16_t port = 0;  // 0: pick a free port
  bool allow_remote = false;
  Token token{};
  timeline::AudioFormat format{};
};

class NetworkSource final : public source::AudioSource {
 public:
  static Result<std::unique_ptr<NetworkSource>> listen(const NetworkSourceConfig& config);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;
  void interrupt() noexcept override;
  [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
  [[nodiscard]] bool client_connected() const noexcept { return client_.valid() && authenticated_; }
  [[nodiscard]] std::uint64_t rejected_clients() const noexcept { return rejected_; }

 private:
  NetworkSource() = default;
  void drop_client() noexcept;
  void accept_pending() noexcept;
  void receive() noexcept;

  NetworkSourceConfig config_;
  source::SourceInfo info_;
  backends::posix::UniqueFd listen_;
  backends::posix::UniqueFd client_;
  backends::posix::UniqueFd wake_;
  FrameParser parser_;
  bool authenticated_ = false;
  std::vector<std::byte> pending_;  // payload received but not yet handed out
  std::size_t pending_off_ = 0;
  std::uint16_t port_ = 0;
  std::uint64_t rejected_ = 0;
};

class NetworkSender {
 public:
  static Result<NetworkSender> connect(const std::string& host, std::uint16_t port);
  // Sends raw bytes exactly as given (tests split headers and blocks arbitrarily).
  Status send_raw(std::span<const std::byte> bytes);
  Status send_header(const timeline::AudioFormat& f, const Token& t);
  Status send_block(std::span<const std::byte> payload);
  // True once the server has closed the connection.
  bool closed_by_peer();
  void close() { fd_.reset(); }

 private:
  explicit NetworkSender(backends::posix::UniqueFd fd) : fd_(std::move(fd)) {}
  backends::posix::UniqueFd fd_;
};

}  // namespace huysync::sources
