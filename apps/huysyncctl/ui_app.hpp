// 'huysyncctl ui': the loop that joins the model and the view to a terminal and to the daemon.
// run_ui owns the terminal while it runs and gives it back, as it was, before it returns: on q, when the
// terminal goes away, on SIGINT, SIGTERM, SIGHUP and SIGQUIT, and when the daemon stops answering.
// Thread-safety: call from one thread. Not real-time safe. POSIX only.
#pragma once

#include <string>

#include "huysync/api/protocol.hpp"
#include "huysync/util/clock.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::ctl {

// The daemon, as the interface needs it.
class UiLink {
 public:
  virtual ~UiLink() = default;
  // The whole response to one request.
  virtual Result<api::Json> call(const std::string& method, const api::Json& params) = 0;
  // The next event or telemetry frame; kTimeout when none arrived in time.
  virtual Result<api::Json> next_notification(Duration timeout) = 0;
  // Requests from now on go to this zone ("main": none named).
  virtual void set_zone(const std::string& zone) = 0;
};

// The exit code of 'huysyncctl ui': 0, 1 when the daemon refused, 2 without a terminal, 3 when the daemon
// went away.
int run_ui(UiLink& link, const util::Clock& clock, const std::string& zone = "main",
           const std::string& theme = "auto");

}  // namespace huysync::ctl
