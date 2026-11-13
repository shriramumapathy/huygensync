// Daemon: the composition root. The only place that knows which concrete backends exist; it builds the
// engine, stores, services and transports, wires them together, and runs until SIGTERM/SIGINT or an
// engine.shutdown command.
#pragma once

#include <memory>

#include "logger.hpp"
#include "options.hpp"

namespace huysync::daemon {

// Blocks SIGTERM, SIGINT and SIGPIPE in the calling thread. Call first in main(), before any thread starts.
void block_signals();

class Daemon {
 public:
  static Result<std::unique_ptr<Daemon>> create(const Options& options, Logger& log);
  ~Daemon();
  Daemon(const Daemon&) = delete;
  Daemon& operator=(const Daemon&) = delete;

  // Blocks until a shutdown signal or command; returns the process exit code.
  int run();

 private:
  Daemon() = default;
  Status start_owned(const Options& options);
  void release_outputs();
  struct Parts;
  std::unique_ptr<Parts> p_;
};

}  // namespace huysync::daemon
