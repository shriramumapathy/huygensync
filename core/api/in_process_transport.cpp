#include "huysync/api/in_process_transport.hpp"

#include "huysync/api/protocol.hpp"

namespace huysync::api {

void InProcessTransport::Client::send(std::string message) {
  TransportSink* sink = nullptr;
  {
    const std::lock_guard lock(transport_.mutex_);
    sink = transport_.sink_;
  }
  if (sink && message.size() <= kMaxMessageBytes) sink->on_message(id_, std::move(message));
}

std::optional<std::string> InProcessTransport::Client::pop() {
  const std::lock_guard lock(mutex_);
  if (inbox_.empty()) return std::nullopt;
  std::string m = std::move(inbox_.front());
  inbox_.pop_front();
  return m;
}

std::vector<std::string> InProcessTransport::Client::take_all() {
  const std::lock_guard lock(mutex_);
  std::vector<std::string> v(std::make_move_iterator(inbox_.begin()), std::make_move_iterator(inbox_.end()));
  inbox_.clear();
  return v;
}

std::size_t InProcessTransport::Client::pending() const {
  const std::lock_guard lock(mutex_);
  return inbox_.size();
}

Status InProcessTransport::start(TransportSink& sink) {
  const std::lock_guard lock(mutex_);
  sink_ = &sink;
  return ok_status();
}

void InProcessTransport::stop() {
  std::map<ClientId, std::shared_ptr<Client>> clients;
  TransportSink* sink = nullptr;
  {
    const std::lock_guard lock(mutex_);
    clients.swap(clients_);
    sink = sink_;
    sink_ = nullptr;
  }
  if (sink) {
    for (auto& [id, c] : clients) sink->on_close(id);
  }
}

bool InProcessTransport::send(ClientId client, std::string message) {
  std::shared_ptr<Client> c;
  {
    const std::lock_guard lock(mutex_);
    const auto it = clients_.find(client);
    if (it == clients_.end()) return false;
    c = it->second;
  }
  const std::lock_guard lock(c->mutex_);
  c->inbox_.push_back(std::move(message));
  return true;
}

void InProcessTransport::close(ClientId client) {
  TransportSink* sink = nullptr;
  {
    const std::lock_guard lock(mutex_);
    if (clients_.erase(client) == 0) return;
    sink = sink_;
  }
  if (sink) sink->on_close(client);
}

std::shared_ptr<InProcessTransport::Client> InProcessTransport::connect() {
  std::shared_ptr<Client> c;
  TransportSink* sink = nullptr;
  {
    const std::lock_guard lock(mutex_);
    c = std::shared_ptr<Client>(new Client(*this, next_++));
    clients_[c->id()] = c;
    sink = sink_;
  }
  if (sink) sink->on_open(c->id());
  return c;
}

void InProcessTransport::disconnect(const std::shared_ptr<Client>& c) { close(c->id()); }

}  // namespace huysync::api
