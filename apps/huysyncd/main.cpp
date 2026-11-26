// huysyncd: the HuygenSync daemon.
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

#include "huysync/util/version.hpp"

#include "daemon.hpp"
#include "ownership.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
  using namespace huysync::daemon;
  // Block the shutdown signals before any thread exists, so every thread inherits the mask and only the
  // main loop's signalfd ever sees them.
  platform::block_signals();
  std::vector<std::string_view> args(argv + 1, argv + argc);
  auto opts = parse_options(args);
  if (!opts) {
    std::fprintf(stderr, "huysyncd: %s\n%s", opts.error().message.c_str(), usage().c_str());
    return 2;
  }
  if (opts->help) {
    std::fputs(usage().c_str(), stdout);
    return 0;
  }
  if (opts->headphones_report) return headphones_report();
  if (opts->version) {
    std::printf("huysyncd %s\n", std::string(huysync::util::version()).c_str());
    return 0;
  }
  huysync::util::SystemWallClock wall;
  const bool journald =
      std::getenv("JOURNAL_STREAM") != nullptr;  // NOLINT(concurrency-mt-unsafe): before threads
  Logger log(wall, parse_level(opts->log_level), journald);
  if (opts->release_only) return release_only(*opts, log);
  auto daemon = Daemon::create(*opts, log);
  if (!daemon) {
    log.log(Level::kError, "cannot start", {{"error", daemon.error().describe()}});
    return 1;
  }
  return (*daemon)->run();
}
