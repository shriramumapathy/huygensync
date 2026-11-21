// Room correction through the API, against a simulated room whose response is known: the proposal
// flattens each speaker's true response and evens out their levels at the microphone, with boosts capped.
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "huysync/api/acoustic_calibrator.hpp"
#include "huysync/dsp/response.hpp"
#include "huysync/dsp/room_correction.hpp"

#include "fake/fake_mic.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

struct Speaker {
  const char* id;
  double latency_ms;  // the harness fakes' true latencies
  float path_gain;    // how loud it arrives at the microphone
  dsp::EqSettings colour;
};

dsp::EqSettings eq(std::initializer_list<dsp::EqBand> bands) {
  dsp::EqSettings e;
  std::size_t i = 0;
  for (const auto& b : bands) e.bands[i++] = b;
  return e;
}

const Speaker kSpeakers[] = {
    {"spk0", 50.0, 0.5F,
     eq({{true, dsp::BandType::kPeaking, 120.0F, 2.0F, 8.0F},
         {true, dsp::BandType::kHighShelf, 6000.0F, 0.7F, -5.0F}})},
    {"spk1", 90.0, 0.25F,
     eq({{true, dsp::BandType::kPeaking, 400.0F, 3.0F, 6.0F},
         {true, dsp::BandType::kPeaking, 2000.0F, 1.5F, -4.0F}})},
    {"spk2", 130.0, 0.35F, eq({{true, dsp::BandType::kLowShelf, 200.0F, 0.7F, -6.0F}})},
};

struct RoomSetup {
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  ApiHarness::Configure configure() {
    return [this](ApiHarness& h, api::Services& s) {
      auto mic = [&h](std::string_view) -> Result<std::unique_ptr<device::CaptureDevice>> {
        backends::fake::FakeMicConfig cfg;
        cfg.band_limited = true;
        for (const auto& sp : kSpeakers) {
          if (!h.engine().output(DeviceId{sp.id})) continue;
          backends::fake::RoomSource src;
          src.output = h.provider().last_created(DeviceId{sp.id});
          src.distance_m = 2.0;
          src.paths.assign(1, backends::fake::RoomPath{0ms, sp.path_gain});
          src.colour = sp.colour;
          cfg.sources.push_back(src);
        }
        return std::unique_ptr<device::CaptureDevice>(
            std::make_unique<backends::fake::FakeMic>(cfg, h.rig().clock()));
      };
      calibrator = std::make_unique<api::AcousticCalibrator>(h.engine(), h.rig().clock(), mic,
                                                             engine::CalibrationPlan{},
                                                             [&h](Duration d) { h.rig().run_for(d); });
      s.calibration = calibrator.get();
    };
  }
};

// What the speaker really plays at the microphone, in dB, at each frequency: its path and its colour.
std::vector<double> truth(const Speaker& sp, const std::vector<double>& hz) {
  std::vector<double> db;
  for (const double f : hz)
    db.push_back(20.0 * std::log10(sp.path_gain) + dsp::eq_response_db(sp.colour, f, 48000.0));
  return db;
}

double band_level(const std::vector<double>& hz, const std::vector<double>& db) {
  double p = 0.0;
  int n = 0;
  for (std::size_t i = 0; i < hz.size(); ++i) {
    if (hz[i] >= 200.0 && hz[i] <= 4000.0) {
      p += std::pow(10.0, db[i] / 10.0);
      ++n;
    }
  }
  return 10.0 * std::log10(p / n);
}

dsp::EqSettings eq_from(const Json& bands) {
  dsp::EqSettings e;
  std::size_t i = 0;
  for (const auto& b : bands) {
    e.bands[i++] = dsp::EqBand{true, *dsp::band_type_from_string(b["type"].get<std::string>()),
                               b["frequency_hz"].get<float>(), b["q"].get<float>(), b.value("gain_db", 0.0F)};
  }
  return e;
}

std::vector<double> numbers(const Json& j) {
  std::vector<double> v;
  for (const auto& x : j) v.push_back(x.get<double>());
  return v;
}

}  // namespace

TEST_CASE("room correction: within 2 dB of flat from 100 Hz to 10 kHz, levels within 1 dB, boosts capped",
          "[sim][room]") {
  RoomSetup room;
  ApiHarness h({}, room.configure());
  for (const auto& sp : kSpeakers) {
    REQUIRE(ApiHarness::error_kind(h.call(
                "group.add", {{"id", sp.id}, {"latency_ms", sp.latency_ms}, {"calibrate", false}})) == "ok");
  }
  h.run(5s);
  REQUIRE(ApiHarness::error_kind(h.call("room.proposal")) == "not_found");
  const auto start = h.call("room.measure");
  REQUIRE(ApiHarness::error_kind(start) == "ok");
  h.server().run_pending();
  const auto status = h.call("job.status", {{"job", start["result"]["job"]}})["result"];
  INFO(status.dump().substr(0, 400));
  REQUIRE(status["state"] == "done");
  const Json proposal = h.call("room.proposal")["result"];
  REQUIRE(proposal["devices"].size() == 3);

  std::vector<double> levels_after;
  for (const auto& sp : kSpeakers) {
    Json d;
    for (const auto& e : proposal["devices"]) {
      if (e["id"] == sp.id) d = e;
    }
    INFO(sp.id << ": " << d.dump().substr(0, 300));
    REQUIRE(d["ok"] == true);
    const auto hz = numbers(d["hz"]);
    const auto measured = numbers(d["before_db"]);
    const auto real = truth(sp, hz);
    // The measurement follows the true response (up to the microphone's constant gain).
    std::vector<double> diff;
    for (std::size_t i = 0; i < hz.size(); ++i) diff.push_back(measured[i] - real[i]);
    INFO("measurement error " << dsp::deviation_db(hz, diff, 100.0, 10000.0) << " dB");
    REQUIRE(dsp::deviation_db(hz, diff, 100.0, 10000.0) <= 1.0);
    // Corrected for real: the true response through the proposed equaliser and gain.
    const auto bands = eq_from(d["eq"]);
    std::vector<double> after = dsp::corrected_db(hz, real, bands);
    for (double& v : after) v += d["gain_db"].get<double>();
    INFO("true deviation before " << dsp::deviation_db(hz, real, 100.0, 10000.0) << " dB, after "
                                  << dsp::deviation_db(hz, after, 100.0, 10000.0) << " dB");
    REQUIRE(dsp::deviation_db(hz, after, 100.0, 10000.0) <= 2.0);
    double boost = -1e9;
    for (const double f : hz) boost = std::max(boost, dsp::eq_response_db(bands, f, 48000.0));
    REQUIRE(boost <= 6.0 + 0.1);
    REQUIRE(d["gain_db"].get<double>() <= 0.0);
    levels_after.push_back(band_level(hz, after));
  }
  const auto [lo, hi] = std::minmax_element(levels_after.begin(), levels_after.end());
  INFO("levels at the microphone after: " << *lo << " .. " << *hi << " dB");
  REQUIRE(*hi - *lo <= 1.0);

  // Apply, then undo.
  REQUIRE(ApiHarness::error_kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.8}})) == "ok");
  const auto applied = h.call("room.apply")["result"];
  REQUIRE(applied["applied"].size() == 3);
  for (const auto& d : proposal["devices"]) {
    const auto o = h.engine().output(DeviceId{d["id"].get<std::string>()});
    REQUIRE(o->params.eq == eq_from(d["eq"]));
    REQUIRE(std::abs(o->params.gain - std::pow(10.0, d["gain_db"].get<double>() / 20.0)) < 1e-5);
  }
  REQUIRE(h.call("state.get")["result"]["group"]["room"] == Json{{"measured", true}, {"applied", true}});
  REQUIRE(ApiHarness::error_kind(h.call("room.undo")) == "ok");
  REQUIRE(h.engine().output(DeviceId{"spk1"})->params.gain == 0.8F);
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk1"})->params.eq.bands[0].enabled);
  REQUIRE(h.call("state.get")["result"]["group"]["room"]["applied"] == false);
}
