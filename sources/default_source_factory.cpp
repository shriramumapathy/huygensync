#include "default_source_factory.hpp"

#include <cmath>
#include <filesystem>

#include "huysync/api/params.hpp"

#include "capture_source.hpp"
#include "click_source.hpp"
#include "loop_source.hpp"
#include "tone_source.hpp"
#include "wav.hpp"
#if defined(HUYSYNC_POSIX_SOURCES)
#include "network_source.hpp"
#include "pipe_source.hpp"
#endif

namespace huysync::sources {
namespace {

using Made = Result<std::unique_ptr<source::AudioSource>>;

template <typename T>
Made upcast(Result<std::unique_ptr<T>> r) {
  if (!r) return r.error();
  return std::unique_ptr<source::AudioSource>(std::move(r).value());
}

// rate, channels and format, as every raw-PCM source declares them.
std::optional<timeline::AudioFormat> read_format(api::ParamReader& r) {
  const auto rate = r.integer("rate", timeline::kMinRate, timeline::kMaxRate);
  const auto ch = r.integer("channels", 1, timeline::kMaxChannels);
  const auto fmt = r.choice("format", {"s16", "s24", "s24_32", "s32", "f32"});
  if (!rate || !ch || !fmt) return std::nullopt;
  return timeline::AudioFormat{SampleRate{static_cast<std::uint32_t>(*rate)}, static_cast<std::uint32_t>(*ch),
                               *timeline::sample_format_from_string(*fmt)};
}

// WAV is read here; everything else goes to the decoder, when the build has one.
Made open_file(const std::string& path, const Decoder& decoder) {
  const std::filesystem::path p(path);
  auto ext = p.extension().string();
  for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (ext == ".wav") return upcast(WavSource::open(p));
  if (decoder) return decoder(path);
  return Error{ErrorCode::kUnsupported, "only WAV files are supported in this build"};
}

}  // namespace

DefaultSourceFactory::DefaultSourceFactory(Decoder decoder, CaptureFactory capture,
                                           source::LoopbackProvider* loopback)
    : decoder_(std::move(decoder)), capture_(std::move(capture)), loopback_(loopback) {}

std::vector<api::SourceKind> DefaultSourceFactory::kinds() const {
  std::vector<api::SourceKind> k{
      {"tone", "a sine test tone"},
      {"silence", "silence"},
      {"click", "a tick every period_ms (default 1000): for setting an output's lag by ear"},
      {"file", decoder_ ? "an audio file: path=FILE [loop=true] (WAV built in; others through FFmpeg)"
                        : "a WAV file: path=FILE [loop=true]"}};
#if defined(HUYSYNC_POSIX_SOURCES)
  k.push_back({"pipe", "raw PCM from a pipe or standard input"});
  k.push_back({"network", "raw PCM from a paired sender over TCP"});
#endif
  if (capture_) k.push_back({"capture", "a capture device (line-in)"});
  if (loopback_)
    k.push_back({"loopback", "system audio: what other applications play into the HuygenSync output"});
  k.push_back({"mix", "several sources at once with their own volumes; one can duck the others"});
  return k;
}

Made DefaultSourceFactory::create(std::string_view kind, const api::Json& params) {
  api::ParamReader r(params);
  if (kind == "tone" || kind == "silence") {
    const auto f = r.number("frequency", 20.0, 20000.0, false);
    const auto a = r.number("amplitude", 0.0, 1.0, false);
    if (auto s = r.finish(); !s) return s.error();
    const float amp = kind == "silence" ? 0.0F : static_cast<float>(a.value_or(0.25));
    return std::unique_ptr<source::AudioSource>(std::make_unique<ToneSource>(f.value_or(440.0), amp));
  }
  if (kind == "click") {
    const auto period = r.number("period_ms", 100.0, 5000.0, false);
    const auto a = r.number("amplitude", 0.0, 1.0, false);
    if (auto s = r.finish(); !s) return s.error();
    return std::unique_ptr<source::AudioSource>(
        std::make_unique<ClickSource>(from_ms(period.value_or(1000.0)), static_cast<float>(a.value_or(0.5))));
  }
  if (kind == "file") {
    const auto path = r.string("path", 4096);
    const auto loop = r.boolean("loop", false);
    if (auto s = r.finish(); !s) return s.error();
    auto first = open_file(*path, decoder_);
    if (!first || !loop.value_or(false)) return first;
    return std::unique_ptr<source::AudioSource>(std::make_unique<LoopSource>(
        std::move(first).value(), [p = *path, d = decoder_] { return open_file(p, d); }));
  }
#if defined(HUYSYNC_POSIX_SOURCES)
  if (kind == "pipe") {
    const auto path = r.string("path", 4096, false);
    const auto fmt = read_format(r);
    const auto clock = r.choice("clock", {"live", "pulled"}, false);
    if (auto s = r.finish(); !s) return s.error();
    return upcast(PipeSource::open(
        path.value_or("-"), *fmt,
        clock.value_or("live") == "live" ? source::SourceClock::kLive : source::SourceClock::kPulled));
  }
  if (kind == "network") {
    const auto token = r.string("token", 64);
    const auto fmt = read_format(r);
    const auto port = r.integer("port", 0, 65535, false);
    const auto bind = r.string("bind", 64, false);
    const auto remote = r.boolean("allow_remote", false);
    if (auto s = r.finish(); !s) return s.error();
    const auto t = token_from_hex(*token);
    if (!t) return Error{ErrorCode::kInvalidArgument, "token must be 64 hexadecimal characters"};
    NetworkSourceConfig cfg;
    cfg.token = *t;
    cfg.format = *fmt;
    cfg.port = static_cast<std::uint16_t>(port.value_or(0));
    cfg.bind = bind.value_or("127.0.0.1");
    cfg.allow_remote = remote.value_or(false);
    return upcast(NetworkSource::listen(cfg));
  }
#endif
  if (kind == "mix") return create_mix(params);
  if (kind == "capture" && capture_) {
    if (auto s = r.finish(); !s) return s.error();
    auto dev = capture_();
    if (!dev) return dev.error();
    return upcast(CaptureSource::open(std::move(dev).value()));
  }
  if (kind == "loopback" && loopback_) {
    const auto label = r.string("label", 64, false);
    if (auto s = r.finish(); !s) return s.error();
    auto dev = loopback_->open_loopback(label.value_or("HuygenSync"));
    if (!dev) return dev.error();
    return upcast(CaptureSource::open(std::move(dev).value(), "loopback"));
  }
  return Error{ErrorCode::kNotFound, "unknown source kind"};
}

Result<std::unique_ptr<source::AudioSource>> DefaultSourceFactory::create_mix(const api::Json& params) {
  api::ParamReader r(params);
  const auto list = r.array("sources", MixSource::kMaxChildren);
  const auto duck = r.object("duck", false);
  if (auto s = r.finish(); !s) return s.error();
  std::vector<std::unique_ptr<source::AudioSource>> children;
  std::vector<float> gains;
  std::vector<std::string> kinds;
  for (const auto& item : *list) {
    api::ParamReader c(item);
    const auto kind = c.string("kind", 32);
    const auto sub = c.object("params", false);
    const auto gain = c.number("gain", 0.0, Gain::kMaxLinear, false);
    if (auto s = c.finish(); !s) return s.error();
    if (*kind == "mix") return Error{ErrorCode::kInvalidArgument, "a mix cannot hold a mix"};
    auto child = create(*kind, sub.value_or(api::Json::object()));
    if (!child) return child.error();
    children.push_back(std::move(child).value());
    gains.push_back(static_cast<float>(gain.value_or(1.0)));
    kinds.push_back(*kind);
  }
  DuckSettings d;
  if (duck) {
    api::ParamReader k(*duck);
    const auto voice = k.integer("voice", 0, static_cast<std::int64_t>(MixSource::kMaxChildren) - 1);
    const auto threshold = k.number("threshold_db", -80.0, 0.0, false);
    const auto depth = k.number("depth_db", -60.0, 0.0, false);
    const auto attack = k.number("attack_ms", 1.0, 1000.0, false);
    const auto release = k.number("release_ms", 10.0, 5000.0, false);
    if (auto s = k.finish(); !s) return s.error();
    d.enabled = true;
    d.voice = static_cast<std::size_t>(*voice);
    d.threshold_db = static_cast<float>(threshold.value_or(d.threshold_db));
    d.depth_db = static_cast<float>(depth.value_or(d.depth_db));
    d.attack_ms = static_cast<float>(attack.value_or(d.attack_ms));
    d.release_ms = static_cast<float>(release.value_or(d.release_ms));
  }
  auto control = std::make_shared<MixControl>(gains);
  auto mix = MixSource::create(std::move(children), control, d);
  if (!mix) return mix.error();
  mix_ = std::move(control);
  mix_kinds_ = std::move(kinds);
  return std::unique_ptr<source::AudioSource>(std::move(mix).value());
}

Status DefaultSourceFactory::set_mix_gain(std::size_t index, float gain) {
  if (!mix_) return Error{ErrorCode::kNotFound, "no mix has been made"};
  if (index >= mix_->size()) return Error{ErrorCode::kOutOfRange, "no such source in the mix"};
  mix_->set_gain(index, gain);
  return ok_status();
}

api::Json DefaultSourceFactory::mix_state() const {
  api::Json out = api::Json::array();
  if (!mix_) return out;
  for (std::size_t i = 0; i < mix_kinds_.size(); ++i)
    out.push_back(
        api::Json{{"kind", mix_kinds_[i]},
                  {"gain", std::round(static_cast<double>(mix_->gain(i)) * 1e4) / 1e4}});  // as it was set
  return out;
}

}  // namespace huysync::sources
