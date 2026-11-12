// UNTESTED: written on Linux, never compiled locally.
// TrayClient: the tray app's connection to huysync-service. UI code calls these; nothing here is UI.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "huysync/api/protocol.hpp"

#include "winpipe/named_pipe_transport.hpp"

namespace huysync::tray {

class TrayClient {
 public:
  static Result<TrayClient> connect();
  Result<api::Json> call(const std::string& method, const api::Json& params = api::Json::object());
  // Delivers events and telemetry that arrived while waiting for responses.
  void drain(const std::function<void(const api::Json&)>& on_notification);

 private:
  explicit TrayClient(backends::winpipe::NamedPipeClient c) : client_(std::move(c)) {}
  backends::winpipe::NamedPipeClient client_;
  std::vector<api::Json> pending_;
  int next_id_ = 1;
};

}  // namespace huysync::tray
