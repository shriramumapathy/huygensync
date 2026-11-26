// Fakes for Watch: a media reader (a "film" whose sound is a ramp counting its own frames), a media server
// that only records what it was asked, and TVs that play by their own clock (a start-up delay, a clock
// that runs a little fast or slow, whole-second or exact position reports). Header-only; for tests.
// Thread-safety: one thread (the tests' deterministic executor). Not real-time safe.
#pragma once

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "huysync/api/watch.hpp"
#include "huysync/util/clock.hpp"

#include "fake/fake_source.hpp"

namespace huysync::backends::fake {

class FakeMediaReader final : public api::MediaReader {
 public:
  explicit FakeMediaReader(util::Clock& clock) : clock_(clock) {}
  Result<api::MediaInfo> probe(const std::string& path) override {
    if (path.find("missing") != std::string::npos) return Error{ErrorCode::kNotFound, "no such file"};
    api::MediaInfo m;
    m.title = "Film";
    m.container = "matroska,webm";
    m.video_codec = "h264";
    m.audio_codec = "ac3";
    m.width = 1920;
    m.height = 1080;
    m.duration_s = duration_s;
    return m;
  }
  Result<std::unique_ptr<source::AudioSource>> open_audio(const std::string& path, double start_s) override {
    opened_at.push_back(start_s);
    FakeSourceConfig c;
    c.name = path;
    c.signal = FakeSourceConfig::Signal::kRamp;
    const auto left = static_cast<std::int64_t>(std::max(0.0, duration_s - start_s) * 48000.0);
    c.total_frames = left;
    return std::unique_ptr<source::AudioSource>(std::make_unique<FakeSource>(c, clock_));
  }
  double duration_s = 600.0;
  std::vector<double> opened_at;  // the start of every sound opened

 private:
  util::Clock& clock_;
};

class FakeMediaServer final : public api::MediaServer {
 public:
  Result<Link> publish(const std::string& path) override {
    published = path;
    shared.clear();
    return Link{"http://127.0.0.1:9/media/token", ""};
  }
  Result<Link> share_with(const std::string& peer) override {
    if (published.empty()) return Error{ErrorCode::kNotFound, "nothing published"};
    shared = peer;
    return Link{"http://127.0.0.1:9/media/token", "http://192.0.2.1:9/media/token"};
  }
  void withdraw() override {
    published.clear();
    shared.clear();
  }
  [[nodiscard]] std::string local_origin() const override { return "http://127.0.0.1:9"; }
  std::string published;
  std::string shared;
};

// A TV: it starts `startup` after being told to play, then runs at (1 + ppm/1e6) of real time.
class FakeTv final : public api::VideoTarget {
 public:
  struct Config {
    Duration startup = std::chrono::milliseconds(1200);
    double ppm = 0.0;
    bool whole_seconds = false;  // DLNA reports whole seconds; Cast exact times
    bool refuse = false;         // answers every command with an error
    bool ignores_start = false;  // starts at 0 whatever it was asked (DLNA TVs seek only once playing)
  };
  FakeTv(util::Clock& clock, Config c) : clock_(clock), config_(c) {}

  void load(const std::string& url, const api::MediaInfo&, double start_s, api::Done done) override {
    if (config_.refuse) return done(Error{ErrorCode::kUnavailable, "the TV refused"});
    loaded_url = url;
    muted = true;
    start_at(config_.ignores_start ? 0.0 : start_s);
    done(ok_status());
  }
  void play(api::Done done) override {
    if (config_.refuse) return done(Error{ErrorCode::kUnavailable, "the TV refused"});
    start_at(media_now());
    done(ok_status());
  }
  void pause(api::Done done) override {
    base_ = media_now();
    playing_ = false;
    done(ok_status());
  }
  void seek(double s, api::Done done) override {
    if (playing_)
      start_at(s);
    else
      base_ = s;
    done(ok_status());
  }
  void stop(api::Done done) override {
    playing_ = false;
    stopped = true;
    done(ok_status());
  }
  void position(std::function<void(Result<api::TvPosition>)> done) override {
    api::TvPosition p;
    p.at = clock_.now();
    p.playing = playing_ && p.at >= since_;
    const double m = media_now();
    p.media_s = config_.whole_seconds ? std::floor(m) : m;
    p.resolution_s = config_.whole_seconds ? 1.0 : 0.0;
    ++asked;
    done(p);
  }
  // Where the TV's picture really is (what a camera would see).
  [[nodiscard]] double media_now() const {
    const TimePoint now = clock_.now();
    if (!playing_ || now < since_) return base_;
    return base_ + to_seconds(now - since_) * (1.0 + config_.ppm * 1e-6);
  }

  std::string loaded_url;
  bool muted = false;
  bool stopped = false;
  int asked = 0;

 private:
  void start_at(double s) {
    base_ = s;
    playing_ = true;
    since_ = clock_.now() + config_.startup;
  }
  util::Clock& clock_;
  Config config_;
  double base_ = 0.0;
  bool playing_ = false;
  TimePoint since_{};
};

class FakeTvFinder final : public api::TvFinder {
 public:
  FakeTvFinder(util::Clock& clock, FakeTv::Config c, std::string kind = "cast") : clock_(clock), config_(c) {
    tv_ = api::FoundTv{kind + ":living-room", "Living-room TV", std::move(kind), "192.0.2.50"};
  }
  void search() override { ++searches; }
  [[nodiscard]] std::vector<api::FoundTv> found() const override { return {tv_}; }
  Result<std::unique_ptr<api::VideoTarget>> connect(const api::FoundTv& tv) override {
    if (tv.id != tv_.id) return Error{ErrorCode::kNotFound, "no such TV"};
    auto t = std::make_unique<FakeTv>(clock_, config_);
    last = t.get();
    return std::unique_ptr<api::VideoTarget>(std::move(t));
  }
  FakeTv* last = nullptr;  // the TV connected last (owned by the session)
  int searches = 0;

 private:
  util::Clock& clock_;
  FakeTv::Config config_;
  api::FoundTv tv_;
};

}  // namespace huysync::backends::fake
