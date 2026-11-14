#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "huysync/util/system_clock.hpp"

#include "alsa/alsa_output.hpp"
#include "bluealsa/bluealsa.hpp"
#include "bluez/bluez_manager.hpp"

using namespace huysync;
using namespace std::chrono_literals;

// HARDWARE, milestone M0: plays a quiet tone on real outputs that the daemon would own and prints, once a
// second and per output, how fast the device consumes audio against the host clock, how much is queued
// and how many underruns there were. Never run by the gate. It does NOT take the outputs from the
// desktop: BlueALSA must already hold the speakers (see PROGRESS.md, "Needs a human").
//   HUYSYNC_HW_OUTPUTS  ids separated by ';' (ALSA ids contain commas), for example
//                       "bluealsa:41:42:5E:28:AF:E0;bluealsa:F8:BA:98:15:B9:C5;alsa:hw:CARD=PCH,DEV=0" (ids
//                       as printed by `huysyncctl devices`)
//   HUYSYNC_HW_SECONDS  how long to play (default 30)
// It measures each device's clock and queue. It cannot measure the skew between speakers: that needs a
// microphone, which is what `huysyncctl calibrate` is for.
namespace {

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  std::size_t at = 0;
  while (at <= s.size()) {
    const std::size_t end = s.find(';', at);
    const std::string part = s.substr(at, end == std::string::npos ? std::string::npos : end - at);
    if (!part.empty()) out.push_back(part);
    if (end == std::string::npos) break;
    at = end + 1;
  }
  return out;
}

// One output: blocking writes of a 440 Hz tone at -30 dBFS, one report a second.
void play(device::OutputDevice& out, const device::StreamFormat& fmt, const util::Clock& clock,
          std::chrono::seconds length, std::mutex& print, std::atomic<int>& failures) {
  const auto rate = static_cast<double>(fmt.rate.hz());
  const std::size_t chunk = static_cast<std::size_t>(fmt.rate.hz() / 100);
  std::vector<float> buf(chunk * fmt.channels);
  double phase = 0.0;
  const double step = 2.0 * std::numbers::pi * 440.0 / rate;
  const TimePoint start = clock.now();
  TimePoint next_report = start + 1s;
  device::TimingSnapshot first{};
  while (clock.now() - start < length) {
    if (out.wait_writable(500ms) == device::WaitResult::kError) {
      ++failures;
      return;
    }
    for (std::size_t i = 0; i < chunk; ++i) {
      const auto v = static_cast<float>(0.03 * std::sin(phase));
      phase += step;
      for (std::uint32_t c = 0; c < fmt.channels; ++c) buf[i * fmt.channels + c] = v;
    }
    if (!out.write(buf).ok()) {
      ++failures;
      return;
    }
    const auto t = out.timing();
    if (!t.valid) continue;
    if (!first.valid) first = t;
    if (t.timestamp < next_report) continue;
    next_report += 1s;
    const double played = static_cast<double>((t.frames_written - t.frames_queued) -
                                              (first.frames_written - first.frames_queued));
    const double elapsed = to_ms(t.timestamp - first.timestamp) * 1e-3;
    const double ppm = elapsed > 0.5 ? (played / (elapsed * rate) - 1.0) * 1e6 : 0.0;
    const std::lock_guard lock(print);
    std::printf("%-30s t=%5.1fs  rate %+8.1f ppm  queued %6.1f ms  fixed %6.1f ms  underruns %llu\n",
                out.info().id.str().c_str(), elapsed, ppm, static_cast<double>(t.frames_queued) / rate * 1e3,
                static_cast<double>(t.frames_fixed) / rate * 1e3, static_cast<unsigned long long>(t.xruns));
  }
}

}  // namespace

TEST_CASE("M0: device clocks, queues and underruns on owned outputs", "[hardware]") {
  const char* env = std::getenv("HUYSYNC_HW_OUTPUTS");
  if (env == nullptr || *env == '\0') SKIP("set HUYSYNC_HW_OUTPUTS to output ids separated by ';'");
  const char* secs = std::getenv("HUYSYNC_HW_SECONDS");
  const std::chrono::seconds length{secs != nullptr ? std::max(5, std::atoi(secs)) : 30};

  util::SystemClock clock;
  auto bt = backends::bluez::connect_bluez();
  REQUIRE(bt.ok());
  auto wired = backends::alsa::make_provider(clock);
  auto speakers = backends::bluealsa::make_provider(**bt, clock);

  std::vector<std::unique_ptr<device::OutputDevice>> outs;
  std::vector<device::StreamFormat> formats;
  for (const auto& id : split(env)) {
    auto out = speakers->create(DeviceId{id});
    if (out == nullptr) out = wired->create(DeviceId{id});
    INFO("output " << id);
    REQUIRE(out != nullptr);
    auto fmt = out->open(device::StreamRequest{});
    INFO((fmt.ok() ? std::string("opened") : fmt.error().message));
    REQUIRE(fmt.ok());
    std::printf("%-30s %u Hz, %u channels, buffer %lld frames, period %lld frames\n", id.c_str(),
                fmt->rate.hz(), fmt->channels, static_cast<long long>(fmt->buffer_size.count()),
                static_cast<long long>(fmt->period_size.count()));
    formats.push_back(*fmt);
    outs.push_back(std::move(out));
  }
  REQUIRE_FALSE(outs.empty());

  std::mutex print;
  std::atomic<int> failures{0};
  {
    std::vector<std::jthread> threads;
    for (std::size_t i = 0; i < outs.size(); ++i) {
      threads.emplace_back([&, i] { play(*outs[i], formats[i], clock, length, print, failures); });
    }
  }
  for (auto& o : outs) o->close();
  REQUIRE(failures.load() == 0);
}
