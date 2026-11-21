// Transport: moves whole protocol messages between clients and the server. Implementations: in-process
// (tests), Unix domain socket (CLI), HTTP/WebSocket (web UI).
// Contract: on_message() delivers one complete message per call. send() queues a message for one client
// and never blocks on that client; a client that cannot keep up is disconnected rather than stalling
// others (finding 11). Messages larger than kMaxMessageBytes are refused.
// Thread-safety: send()/close() may be called from any thread. Sink callbacks arrive on the transport's
// own I/O thread (or the caller's thread for the in-process transport).
#pragma once

#include <cstdint>
#include <string>

#include "huysync/util/result.hpp"

namespace huysync::api {

using ClientId = std::uint64_t;

class TransportSink {
 public:
  virtual ~TransportSink() = default;
  virtual void on_open(ClientId client) = 0;
  virtual void on_message(ClientId client, std::string message) = 0;
  virtual void on_close(ClientId client) = 0;
};

class Transport {
 public:
  virtual ~Transport() = default;
  virtual Status start(TransportSink& sink) = 0;
  virtual void stop() = 0;
  virtual bool send(ClientId client, std::string message) = 0;
  virtual void close(ClientId client) = 0;
  // A client from another device on the network (the phone remote): it may not do what only the person
  // at this computer should (stop the daemon, take or give back the outputs, change the configuration,
  // pair or revoke devices). Thread-safety: called from the server's threads.
  [[nodiscard]] virtual bool restricted(ClientId /*client*/) const { return false; }
  // A restricted client's scope (RemoteDevice::scope): "" a paired phone, "listener:<output id>" or
  // "speaker" for a guest (P20). Thread-safety: as restricted().
  [[nodiscard]] virtual std::string scope(ClientId /*client*/) const { return {}; }
};

}  // namespace huysync::api
