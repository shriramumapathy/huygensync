#include "webaudio.hpp"

#include <algorithm>
#include <cmath>

#include "huysync/api/protocol.hpp"

namespace huysync::backends::webaudio {
namespace {

using api::Json;

constexpr std::size_t kQueueFrames = 2 * kRate;  // two seconds between the output thread and the web server
constexpr double kMaxLatencyS = 1.0;

void put_u16(std::string& s, std::uint16_t v) {
  s += static_cast<char>(v & 0xFF);
  s += static_cast<char>(v >> 8);
}

void put_u64(std::string& s, std::uint64_t v) {
  for (int i = 0; i < 8; ++i) s += static_cast<char>((v >> (8 * i)) & 0xFF);
}

std::int64_t frames_of(Duration d) {
  return static_cast<std::int64_t>(std::llround(to_seconds(d) * static_cast<double>(kRate)));
}

}  // namespace

std::string pack_block(std::uint32_t generation, std::int64_t first_frame, std::span<const float> stereo) {
  std::string out = "HSPK";
  out += static_cast<char>(1);  // version
  out += static_cast<char>(2);  // channels
  put_u16(out, static_cast<std::uint16_t>(generation & 0xFFFF));
  put_u64(out, static_cast<std::uint64_t>(std::max<std::int64_t>(first_frame, 0)));
  out.reserve(kHeaderBytes + stereo.size() * 2);
  for (const float v : stereo) {
    const float c = std::isfinite(v) ? std::clamp(v, -1.0F, 1.0F) : 0.0F;
    const auto s = static_cast<std::int16_t>(std::lrint(c * 32767.0F));
    put_u16(out, static_cast<std::uint16_t>(s));
  }
  return out;
}

std::optional<PlayReport> parse_report(std::string_view text) {
  const Json j = Json::parse(text, nullptr, false);
  if (!j.is_object() || j.value("t", "") != "report") return std::nullopt;
  const auto num = [&](const char* k) -> std::optional<double> {
    const auto it = j.find(k);
    if (it == j.end() || !it->is_number()) return std::nullopt;
    const double v = it->get<double>();
    return std::isfinite(v) ? std::optional(v) : std::nullopt;
  };
  const auto gen = num("gen");
  const auto played = num("played");
  const auto at = num("at");
  const auto lat = num("lat");
  const auto under = num("under");
  if (!gen || !played || !at || !lat || !under) return std::nullopt;
  if (*gen < 0 || *gen > 65535 || *played < 0 || *played > 1e15 || *at < 0 || *at > 9e18 || *lat < 0 ||
      *lat > kMaxLatencyS || *under < 0 || *under > 1e12)
    return std::nullopt;
  PlayReport r;
  r.valid = true;
  r.generation = static_cast<std::uint32_t>(*gen);
  r.played = static_cast<std::int64_t>(*played);
  r.at_ns = static_cast<std::int64_t>(*at);
  r.latency_s = *lat;
  r.underruns = static_cast<std::uint64_t>(*under);
  return r;
}

std::optional<std::string> pong(std::string_view text, std::int64_t now_ns) {
  const Json j = Json::parse(text, nullptr, false);
  if (!j.is_object() || j.value("t", "") != "ping") return std::nullopt;
  const auto c = j.find("c");
  if (c == j.end() || !c->is_number()) return std::nullopt;
  return api::dump(Json{{"t", "pong"}, {"c", *c}, {"d", now_ns}});
}

// ---- StreamPeer ----

StreamPeer::StreamPeer(util::Clock& clock, std::string id, std::string name)
    : clock_(clock),
      id_(std::move(id)),
      name_(std::move(name)),
      queue_(kQueueFrames),
      scratch_(kBlockFrames * 2) {}

std::size_t StreamPeer::push(std::span<const float> stereo) noexcept {
  const std::uint32_t gen = generation_.load(std::memory_order_relaxed);
  std::size_t n = 0;
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    if (!queue_.try_push(Frame{stereo[i], stereo[i + 1], gen})) break;
    ++n;
  }
  return n;
}

void StreamPeer::begin(std::uint32_t generation) noexcept {
  generation_.store(generation, std::memory_order_relaxed);
}

void StreamPeer::on_text(std::string_view message, std::string& reply) {
  reply.clear();
  if (auto p = pong(message, clock_.now().time_since_epoch().count())) {
    reply = std::move(*p);
    return;
  }
  if (auto r = parse_report(message)) report_.store(*r);
}

bool StreamPeer::next_block(std::string& payload) {
  // Up to kBlockFrames frames of one generation; a frame of the next generation starts the next block. The
  // browser places each block by its first frame, so a short block costs nothing.
  std::size_t n = 0;
  const auto take = [&](const Frame& f) {
    if (n == 0 && f.generation != sending_generation_) {
      sending_generation_ = f.generation;
      next_frame_ = 0;
    }
    if (f.generation != sending_generation_) return false;
    scratch_[2 * n] = f.l;
    scratch_[2 * n + 1] = f.r;
    ++n;
    return true;
  };
  if (held_ && take(*held_)) held_.reset();
  while (n < kBlockFrames && !held_) {
    auto f = queue_.try_pop();
    if (!f) break;
    if (!take(*f)) held_ = *f;
  }
  if (n == 0) return false;
  payload = pack_block(sending_generation_, next_frame_, std::span<const float>(scratch_.data(), n * 2));
  next_frame_ += static_cast<std::int64_t>(n);
  return true;
}

void StreamPeer::closed() {
  connected_.store(false, std::memory_order_release);
  if (on_closed) on_closed();
}

// ---- WebAudioOutput ----

WebAudioOutput::WebAudioOutput(device::DeviceInfo info, std::shared_ptr<PeerSlot> slot, util::Clock& clock)
    : info_(std::move(info)),
      slot_(std::move(slot)),
      peer_(slot_->current()),
      clock_(clock),
      waiter_(clock.make_waiter()) {}

Result<device::StreamFormat> WebAudioOutput::open(const device::StreamRequest& request) {
  peer_ = slot_->current();  // a guest who reconnected plays on from here
  if (!peer_ || !peer_->connected()) return Error{ErrorCode::kDisconnected, "the guest phone has gone"};
  if (request.channels != 2) return Error{ErrorCode::kUnsupported, "a guest phone plays stereo"};
  ++generation_;
  peer_->begin(generation_);
  written_ = 0;
  lead_ = frames_of(kLead);
  period_ = std::max<std::int64_t>(1, frames_of(request.period));
  capacity_ = lead_ + std::max<std::int64_t>(1, frames_of(request.buffer_target)) + period_;
  device::StreamFormat f;
  f.rate = SampleRate{kRate};
  f.channels = 2;
  f.sample = timeline::SampleFormat::kF32;
  f.buffer_size = Frames{capacity_};
  f.period_size = Frames{period_};
  return f;
}

std::int64_t WebAudioOutput::played(TimePoint now) const noexcept {
  const PlayReport r = peer_->report();
  if (!r.valid || r.generation != (generation_ & 0xFFFF)) return 0;  // this generation has not started yet
  const double since = static_cast<double>(now.time_since_epoch().count() - r.at_ns) * 1e-9;
  const auto est = r.played + static_cast<std::int64_t>(std::llround(std::max(0.0, since) * kRate));
  return std::clamp<std::int64_t>(est, 0, written_);
}

device::WaitResult WebAudioOutput::wait_writable(Duration timeout) {
  const TimePoint deadline = clock_.now() + timeout;
  for (;;) {
    if (interrupted_.exchange(false, std::memory_order_acq_rel)) return device::WaitResult::kInterrupted;
    if (!peer_->connected()) return device::WaitResult::kError;
    const TimePoint now = clock_.now();
    const std::int64_t queued = written_ - played(now);
    if (capacity_ - queued >= period_) return device::WaitResult::kReady;
    if (now >= deadline) return device::WaitResult::kTimeout;
    // The queue drains at the stream's rate: a period's worth of time is the soonest it can be ready.
    const TimePoint wake =
        std::min(deadline, now + std::chrono::duration_cast<Duration>(
                                     std::chrono::duration<double>(static_cast<double>(period_) / kRate)));
    waiter_->wait_until(wake);
  }
}

device::TimingSnapshot WebAudioOutput::timing() {
  const TimePoint now = clock_.now();
  const PlayReport r = peer_->report();
  device::TimingSnapshot s;
  s.valid = peer_->connected();
  s.frames_written = written_;
  s.frames_queued = written_ - played(now);
  const bool current = r.valid && r.generation == (generation_ & 0xFFFF);
  const auto latency = current ? static_cast<std::int64_t>(std::llround(r.latency_s * kRate)) : 0;
  // The browser's own buffer and its output's latency are delay the engine cannot fill or drain.
  s.frames_fixed = std::min(s.frames_queued, lead_) + latency;
  s.frames_queued += latency;
  s.timestamp = now;
  s.xruns = current ? r.underruns : 0;
  return s;
}

Result<std::size_t> WebAudioOutput::write(std::span<const float> frames) {
  if (!peer_->connected()) return Error{ErrorCode::kDisconnected, "the guest phone has gone"};
  const std::int64_t room = capacity_ - (written_ - played(clock_.now()));
  const std::size_t want =
      std::min<std::size_t>(frames.size() / 2, static_cast<std::size_t>(std::max<std::int64_t>(room, 0)));
  const std::size_t n = peer_->push(frames.first(want * 2));
  written_ += static_cast<std::int64_t>(n);
  return n;
}

void WebAudioOutput::interrupt() noexcept {
  interrupted_.store(true, std::memory_order_release);
  waiter_->notify();
}

// ---- GuestSpeakers ----

device::DeviceInfo GuestSpeakers::info_for(const StreamPeer& p) const {
  device::DeviceInfo info;
  info.id = DeviceId{device_id(p.id())};
  info.kind = device::DeviceKind::kVirtual;
  info.name = p.name().empty() ? "Guest phone" : p.name() + " (phone)";
  info.rates = {kRate};
  return info;
}

std::vector<device::DeviceInfo> GuestSpeakers::enumerate() {
  const std::lock_guard lock(mutex_);
  std::vector<device::DeviceInfo> out;
  for (const auto& [id, slot] : slots_) {
    if (auto p = slot->current(); p && p->connected()) out.push_back(info_for(*p));
  }
  return out;
}

device::Subscription GuestSpeakers::on_change(device::DeviceCallback cb) {
  const std::lock_guard lock(mutex_);
  const int key = next_cb_++;
  callbacks_[key] = std::move(cb);
  return device::Subscription([this, key] {
    const std::lock_guard l(mutex_);
    callbacks_.erase(key);
  });
}

std::unique_ptr<device::OutputDevice> GuestSpeakers::create(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  for (const auto& [gid, slot] : slots_) {
    auto p = slot->current();
    if (device_id(gid) == id.str() && p && p->connected())
      return std::make_unique<WebAudioOutput>(info_for(*p), slot, clock_);
  }
  return nullptr;
}

void GuestSpeakers::notify(device::DeviceChange change, const device::DeviceInfo& info) {
  std::vector<device::DeviceCallback> cbs;
  {
    const std::lock_guard lock(mutex_);
    for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
  }
  for (const auto& cb : cbs) cb(change, info);
}

std::shared_ptr<StreamPeer> GuestSpeakers::attach(const std::string& guest_id, const std::string& name) {
  std::shared_ptr<StreamPeer> old;
  auto peer = std::make_shared<StreamPeer>(clock_, guest_id, name);
  std::weak_ptr<StreamPeer> weak = peer;
  peer->on_closed = [this, weak] {
    if (auto p = weak.lock()) notify(device::DeviceChange::kRemoved, info_for(*p));
  };
  {
    const std::lock_guard lock(mutex_);
    std::size_t live = 0;
    for (const auto& [id, slot] : slots_) {
      if (auto p = slot->current(); p && p->connected()) ++live;
    }
    auto& slot = slots_[guest_id];
    if (!slot) slot = std::make_shared<PeerSlot>();
    old = slot->current();
    if ((!old || !old->connected()) && live >= kMaxGuests) return nullptr;
    const std::lock_guard l(slot->mutex);
    slot->peer = peer;
  }
  if (old && old->connected()) {
    old->on_closed = nullptr;  // replaced, not gone: no "removed" for it
    old->closed();
  }
  notify(device::DeviceChange::kAdded, info_for(*peer));
  return peer;
}

}  // namespace huysync::backends::webaudio
