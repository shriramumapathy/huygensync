// UNTESTED: written on Linux, never compiled locally.
#include "TrayClient.hpp"

namespace huysync::tray {

Result<TrayClient> TrayClient::connect() {
  auto c = backends::winpipe::NamedPipeClient::connect(backends::winpipe::default_pipe_name());
  if (!c) return c.error();
  return TrayClient(std::move(c).value());
}

Result<api::Json> TrayClient::call(const std::string& method, const api::Json& params) {
  const int id = next_id_++;
  if (auto s = client_.send(
          api::dump(api::Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}));
      !s) {
    return s.error();
  }
  for (;;) {
    auto m = client_.receive(std::chrono::seconds(10));
    if (!m) return m.error();
    auto j = api::Json::parse(*m, nullptr, false);
    if (j.is_discarded()) continue;
    if (j.contains("id") && j["id"] == id) {
      if (j.contains("error")) return Error{ErrorCode::kInternal, j["error"].value("message", "error")};
      return j["result"];
    }
    pending_.push_back(std::move(j));
  }
}

void TrayClient::drain(const std::function<void(const api::Json&)>& on_notification) {
  for (auto& j : pending_) on_notification(j);
  pending_.clear();
}

}  // namespace huysync::tray
