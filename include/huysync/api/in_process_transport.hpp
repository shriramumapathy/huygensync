// InProcessTransport: a Transport whose clients live in the same process. Used by tests and by any
// embedding application. Messages from a client are delivered to the sink on the client's own thread;
// messages to a client queue in its inbox.
// Thread-safety: all methods from any thread.
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "huysync/api/transport.hpp"

namespace huysync::api {

class InProcessTransport final : public Transport {
 public:
  class Client {
   public:
    void send(std::string message);
    std::optional<std::string> pop();
    std::vector<std::string> take_all();
    [[nodiscard]] std::size_t pending() const;
    [[nodiscard]] ClientId id() const noexcept { return id_; }

   private:
    friend class InProcessTransport;
    Client(InProcessTransport& t, ClientId id) : transport_(t), id_(id) {}
    InProcessTransport& transport_;
    ClientId id_;
    mutable std::mutex mutex_;
    std::deque<std::string> inbox_;
  };

  Status start(TransportSink& sink) override;
  void stop() override;
  bool send(ClientId client, std::string message) override;
  void close(ClientId client) override;

  std::shared_ptr<Client> connect();
  void disconnect(const std::shared_ptr<Client>& c);

 private:
  std::mutex mutex_;
  TransportSink* sink_ = nullptr;
  std::map<ClientId, std::shared_ptr<Client>> clients_;
  ClientId next_ = 1;
};

}  // namespace huysync::api
