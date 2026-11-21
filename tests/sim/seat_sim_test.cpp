// Measuring from the seat with a phone (P22), simulated: the phone sits on the sofa, nearer one speaker
// than another; its capture clock is 37 ms off this computer's, runs 80 ppm fast, and stamps each block
// with up to 0.5 ms of jitter (seat_04: 3 ms, where a result must be right or refused, never wrong). Its
// recording reaches the calibrator through the same MicFeed the web server fills. The speakers' offsets at
// the seat must come out within 1 ms of the truth, and the absolute figure must be anchored to the output
// whose latency was known.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "huysync/api/acoustic_calibrator.hpp"

#include "fake/fake_mic.hpp"
#include "support/api_harness.hpp"
#include "webaudio/phone_mic.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;
namespace wa = huysync::backends::webaudio;

namespace {

struct Seat {
  const char* id;
  double true_latency_ms;  // the harness fakes'
  double distance_m;       // from the sofa
};
constexpr Seat kSofa[] = {{"spk0", 50.0, 1.0}, {"spk1", 90.0, 3.5}, {"spk2", 130.0, 2.0}};

double at_seat_ms(const Seat& s) { return s.true_latency_ms + s.distance_m / 343.0 * 1000.0; }

// The phone: hears the room from the sofa (a FakeMic), stamps what it hears with its own clock, and sends
// it as the browser would; the calibrator reads it back out of the MicFeed.
class PhoneOnTheSofa final : public device::CaptureDevice {
 public:
  PhoneOnTheSofa(ApiHarness& h, wa::PhoneMics& mics, double jitter_ns)
      : h_(h), jitter_ns_(jitter_ns), rng_(5) {
    backends::fake::FakeMicConfig cfg;
    for (const auto& s : kSofa) {
      if (!h.engine().output(DeviceId{s.id})) continue;
      backends::fake::RoomSource src;
      src.output = h.provider().last_created(DeviceId{s.id});
      src.distance_m = s.distance_m;
      src.paths.assign(1, backends::fake::RoomPath{0ms, 0.4F});
      cfg.sources.push_back(src);
    }
    room_ = std::make_unique<backends::fake::FakeMic>(cfg, h.rig().clock());
    feed_ = mics.attach();
    auto opened = mics.open();
    REQUIRE(opened.ok());
    dev_ = std::move(*opened);
  }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return dev_->info(); }
  Result<device::StreamFormat> open(const device::StreamRequest& r) override {
    if (auto f = room_->open(r); !f) return f.error();
    // The phone page listens for a few seconds (matching clocks) before it asks for the measurement.
    for (int i = 0; i < 150; ++i) {
      h_.rig().run_for(20ms);
      pump();
    }
    return dev_->open(r);
  }
  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override {
    pump();
    return dev_->read(out, timeout);
  }
  void close() override { room_->close(); }

 private:
  void pump() {
    std::vector<float> buf(960);
    for (;;) {
      auto c = room_->read(buf, 0ms);
      if (!c || c->frames == 0) break;
      const double t = static_cast<double>(c->first_frame_time.time_since_epoch().count());
      if (t0_ == 0) t0_ = t;
      std::uniform_real_distribution<double> jitter(-jitter_ns_, jitter_ns_);
      const double phone = t + 37e6 + (t - t0_) * 80e-6 + jitter(rng_);
      feed_->on_binary(
          wa::pack_mic(static_cast<std::int64_t>(phone), std::span<const float>(buf.data(), c->frames)));
    }
  }

  ApiHarness& h_;
  double jitter_ns_;
  std::unique_ptr<backends::fake::FakeMic> room_;
  std::shared_ptr<wa::MicFeed> feed_;
  std::unique_ptr<device::CaptureDevice> dev_;
  std::mt19937 rng_;
  double t0_ = 0;
};

struct SeatSetup {
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  std::unique_ptr<wa::PhoneMics> mics;
  double jitter_ns = 0.5e6;
  ApiHarness::Configure configure() {
    return [this](ApiHarness& h, api::Services& s) {
      mics = std::make_unique<wa::PhoneMics>(h.rig().clock());
      auto mic = [&h, this](std::string_view which) -> Result<std::unique_ptr<device::CaptureDevice>> {
        if (which != "phone") return Error{ErrorCode::kUnavailable, "only the phone in this test"};
        return std::unique_ptr<device::CaptureDevice>(std::make_unique<PhoneOnTheSofa>(h, *mics, jitter_ns));
      };
      calibrator = std::make_unique<api::AcousticCalibrator>(h.engine(), h.rig().clock(), mic,
                                                             engine::CalibrationPlan{},
                                                             [&h](Duration d) { h.rig().run_for(d); });
      s.calibration = calibrator.get();
    };
  }
};

double latency_ms(ApiHarness& h, const char* id) {
  return to_ms(h.engine().output(DeviceId{id})->downstream_latency);
}

Json measure_from_the_sofa(ApiHarness& h) {
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "ramp"}})) == "ok");
  h.run(5s);
  const auto start = h.call("calibration.start", {{"mic", "phone"}});
  REQUIRE(ApiHarness::error_kind(start) == "ok");
  h.server().run_pending();
  const auto status = h.call("job.status", {{"job", start["result"]["job"]}});
  INFO(status.dump());
  REQUIRE(status["result"]["state"] == "done");
  return h.call("calibration.report")["result"];
}

}  // namespace

TEST_CASE("seat_01_a_phone_on_the_sofa_measures_the_offsets_there_anchored_to_a_known_output",
          "[sim][seat]") {
  SeatSetup seat;
  ApiHarness h({}, seat.configure());
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 100}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 100}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}})) ==
          "ok");  // its own delay report: 130 ms
  const auto report = measure_from_the_sofa(h);
  INFO(report.dump());
  REQUIRE(report["mic"] == "phone");
  REQUIRE(report["anchored"] == true);
  REQUIRE(report["anchor"] == "spk2");
  const double l0 = latency_ms(h, "spk0");
  const double l1 = latency_ms(h, "spk1");
  const double l2 = latency_ms(h, "spk2");
  INFO(l0 << " " << l1 << " " << l2);
  REQUIRE(std::abs(l2 - 130.0) < 0.01);  // the anchor keeps its figure
  REQUIRE(std::abs((l0 - l2) - (at_seat_ms(kSofa[0]) - at_seat_ms(kSofa[2]))) < 1.0);
  REQUIRE(std::abs((l1 - l2) - (at_seat_ms(kSofa[1]) - at_seat_ms(kSofa[2]))) < 1.0);
}

TEST_CASE("seat_02_with_nothing_known_the_average_is_kept_and_the_report_says_so", "[sim][seat]") {
  SeatSetup seat;
  ApiHarness h({}, seat.configure());
  for (const char* id : {"spk0", "spk1", "spk2"})
    REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", id}, {"latency_ms", 100}})) == "ok");
  const auto report = measure_from_the_sofa(h);
  REQUIRE(report["anchored"] == false);
  const double l0 = latency_ms(h, "spk0");
  const double l1 = latency_ms(h, "spk1");
  const double l2 = latency_ms(h, "spk2");
  INFO(l0 << " " << l1 << " " << l2);
  REQUIRE(std::abs((l0 + l1 + l2) / 3.0 - 100.0) < 0.5);  // lip-sync keeps its figure
  REQUIRE(std::abs((l1 - l0) - (at_seat_ms(kSofa[1]) - at_seat_ms(kSofa[0]))) < 1.0);
  REQUIRE(std::abs((l2 - l0) - (at_seat_ms(kSofa[2]) - at_seat_ms(kSofa[0]))) < 1.0);
}

TEST_CASE("seat_03_without_a_listening_phone_the_measurement_says_how_to_start_one", "[sim][seat]") {
  util::FakeClock clock;
  wa::PhoneMics mics(clock);
  const auto r = mics.open();
  REQUIRE_FALSE(r.ok());
  REQUIRE(r.error().message.find("Measure from here") != std::string::npos);
}

TEST_CASE("seat_04_a_rough_phone_clock_is_refused_never_trusted_wrongly", "[sim][seat]") {
  SeatSetup seat;
  seat.jitter_ns = 3e6;  // every block stamped up to 3 ms off: the line wanders inside a sweep
  ApiHarness h({}, seat.configure());
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 100}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 100}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}})) == "ok");
  const auto report = measure_from_the_sofa(h);
  INFO(report.dump());
  const double l2 = latency_ms(h, "spk2");
  for (const auto& d : report["devices"]) {
    const auto& id = d["id"].get_ref<const std::string&>();
    const Seat& s = id == "spk0" ? kSofa[0] : id == "spk1" ? kSofa[1] : kSofa[2];
    if (d["ok"] == true) {
      REQUIRE(std::abs((latency_ms(h, id.c_str()) - l2) - (at_seat_ms(s) - at_seat_ms(kSofa[2]))) < 1.0);
    } else {
      REQUIRE(latency_ms(h, id.c_str()) == 100.0);  // refused: unchanged
    }
  }
}
