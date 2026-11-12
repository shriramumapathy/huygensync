// UnixSocketTransport: the CLI's transport. Newline-delimited JSON messages over a SOCK_STREAM Unix
// socket. The socket file is created owner-only (0600) and every connection's peer uid is checked against
// ours, so other local users cannot drive the daemon. One I/O thread polls all clients; a client whose
// unsent replies exceed max_queue_bytes is disconnected instead of stalling everyone.
// UnixSocketClient: the matching blocking client for huysyncctl and tests.
// Thread-safety: Transport methods as documented in the interface; the client is single-threaded.
#pragma once

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "huysync/api/transport.hpp"
#include "huysync/util/types.hpp"

#include "unique_fd.hpp"

namespace huysync::backends::posix {

struct UnixSocketConfig {
  std::string path;
  std::size_t max_queue_bytes = 8 << 20;
};

class UnixSocketTransport final : public api::Transport {
 public:
  explicit UnixSocketTransport(UnixSocketConfig config);
  ~UnixSocketTransport() override;
  UnixSocketTransport(const UnixSocketTransport&) = delete;
  UnixSocketTransport& operator=(const UnixSocketTransport&) = delete;

  Status start(api::TransportSink& sink) override;
  void stop() override;
  bool send(api::ClientId client, std::string message) override;
  void close(api::ClientId client) override;

 private:
  struct Conn {
    UniqueFd fd;
    std::string in;
    std::deque<std::string> out;
    std::size_t out_bytes = 0;
    std::size_t out_offset = 0;
    bool closing = false;
  };
  void loop(const std::stop_token& st);
  void accept_one();
  bool read_from(api::ClientId id, Conn& c);
  bool write_to(Conn& c);
  void wake() const noexcept;

  UnixSocketConfig config_;
  api::TransportSink* sink_ = nullptr;
  UniqueFd listen_fd_;
  UniqueFd wake_fd_;
  std::mutex mutex_;
  std::map<api::ClientId, Conn> conns_;
  api::ClientId next_id_ = 1;
  std::jthread thread_;
};

class UnixSocketClient {
 public:
  static Result<UnixSocketClient> connect(const std::string& path);
  Status send(const std::string& message);
  // Next complete message, waiting up to `timeout` (real time; the CLI talks to a live daemon).
  Result<std::string> receive(Duration timeout);

 private:
  explicit UnixSocketClient(UniqueFd fd) : fd_(std::move(fd)) {}
  UniqueFd fd_;
  std::string buffer_;
};

}  // namespace huysync::backends::posix
