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
};

}  // namespace huysync::api
