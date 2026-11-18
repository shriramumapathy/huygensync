// UNTESTED: written on Linux, never compiled locally.
// NamedPipeTransport: the Windows counterpart of the Unix socket transport, for huysyncctl and the tray
// app. Newline-delimited JSON over \\.\pipe\huysync-<user>. The pipe's DACL grants access to the current
// user only (the equivalent of the Unix socket's 0600 mode). One I/O thread with overlapped I/O.
// NamedPipeClient: the blocking client side.
#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "huysync/api/transport.hpp"
#include "huysync/util/types.hpp"

namespace huysync::backends::winpipe {

std::string default_pipe_name();  // \\.\pipe\huysync-<user name>

class NamedPipeTransport final : public api::Transport {
 public:
  explicit NamedPipeTransport(std::string name);
  ~NamedPipeTransport() override;
  NamedPipeTransport(const NamedPipeTransport&) = delete;
  NamedPipeTransport& operator=(const NamedPipeTransport&) = delete;
  Status start(api::TransportSink& sink) override;
  void stop() override;
  bool send(api::ClientId client, std::string message) override;
  void close(api::ClientId client) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

class NamedPipeClient {
 public:
  static Result<NamedPipeClient> connect(const std::string& name);
  NamedPipeClient(NamedPipeClient&&) noexcept;
  NamedPipeClient& operator=(NamedPipeClient&&) noexcept;
  ~NamedPipeClient();
  Status send(const std::string& message);
  Result<std::string> receive(Duration timeout);
  // A whole line if one has arrived, nullopt if not; never blocks, so another thread's send() on the
  // same handle is never held up by a read waiting for the service.
  Result<std::optional<std::string>> try_receive();

 private:
  NamedPipeClient() = default;
  void* handle_ = nullptr;
  std::string buffer_;
};

}  // namespace huysync::backends::winpipe
