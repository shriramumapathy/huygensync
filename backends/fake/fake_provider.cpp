#include "fake/fake_provider.hpp"

#include <algorithm>

namespace huysync::backends::fake {

std::vector<device::DeviceInfo> FakeProvider::enumerate() {
  const std::lock_guard lock(mutex_);
  std::vector<device::DeviceInfo> v;
  for (const auto& [id, c] : configs_) v.push_back(c.info);
  return v;
}

device::Subscription FakeProvider::on_change(device::DeviceCallback cb) {
  const std::lock_guard lock(mutex_);
  const int key = next_cb_++;
  callbacks_[key] = std::move(cb);
  return device::Subscription([this, key] {
    const std::lock_guard l(mutex_);
    callbacks_.erase(key);
  });
}

namespace {

// What the engine owns: a FakeOutput it may share with a simulated room (FakeMic), so the room never hears
// an output the engine has already destroyed.
class SharedOutput final : public device::OutputDevice {
 public:
  explicit SharedOutput(std::shared_ptr<FakeOutput> out) : out_(std::move(out)) {}
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return out_->info(); }
  Result<device::StreamFormat> open(const device::StreamRequest& request) override {
    return out_->open(request);
  }
  device::WaitResult wait_writable(Duration timeout) override {
    return out_->wait_writable(timeout);
  }  // HUYSYNC_RT
  [[nodiscard]] device::TimingSnapshot timing() override { return out_->timing(); }  // HUYSYNC_RT
  Result<std::size_t> write(std::span<const float> frames) override {
    return out_->write(frames);
  }  // HUYSYNC_RT
  void close() override { out_->close(); }
  void interrupt() noexcept override { out_->interrupt(); }

 private:
  std::shared_ptr<FakeOutput> out_;
};

}  // namespace

std::unique_ptr<device::OutputDevice> FakeProvider::create(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  const auto it = configs_.find(id);
  if (it == configs_.end()) return nullptr;
  auto out = std::make_shared<FakeOutput>(it->second, clock_);
  created_[id] = out;
  return std::make_unique<SharedOutput>(std::move(out));
}

FakeOutput* FakeProvider::last_created(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  const auto it = created_.find(id);
  return it == created_.end() ? nullptr : it->second.lock().get();
}

std::shared_ptr<const FakeOutput> FakeProvider::holding(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  const auto it = created_.find(id);
  return it == created_.end() ? nullptr : it->second.lock();
}

void FakeProvider::add(FakeOutputConfig config) {
  std::vector<device::DeviceCallback> cbs;
  const device::DeviceInfo info = config.info;
  {
    const std::lock_guard lock(mutex_);
    configs_[info.id] = std::move(config);
    for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
  }
  for (const auto& cb : cbs) cb(device::DeviceChange::kAdded, info);
}

void FakeProvider::remove(const DeviceId& id) {
  std::vector<device::DeviceCallback> cbs;
  device::DeviceInfo info;
  {
    const std::lock_guard lock(mutex_);
    const auto it = configs_.find(id);
    if (it == configs_.end()) return;
    info = it->second.info;
    configs_.erase(it);
    created_.erase(id);
    for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
  }
  for (const auto& cb : cbs) cb(device::DeviceChange::kRemoved, info);
}

std::vector<device::BluetoothDevice> FakeBluetooth::devices() {
  const std::lock_guard lock(mutex_);
  std::vector<device::BluetoothDevice> v;
  for (const auto& [id, d] : known_) v.push_back(d);
  return v;
}

Result<std::uint64_t> FakeBluetooth::request(device::BluetoothOp op, const DeviceId& address,
                                             device::BluetoothCallback cb) {
  const bool scan = op == device::BluetoothOp::kScanStart || op == device::BluetoothOp::kScanStop;
  if (!scan && !device::is_valid_bluetooth_address(address.str())) {
    return Error{ErrorCode::kInvalidArgument, "malformed Bluetooth address"};
  }
  return enqueue(Job{0, op, address, std::move(cb)});
}

Result<std::uint64_t> FakeBluetooth::select_codec(const DeviceId& address, device::Codec codec,
                                                  device::BluetoothCallback cb) {
  if (!device::is_valid_bluetooth_address(address.str())) {
    return Error{ErrorCode::kInvalidArgument, "malformed Bluetooth address"};
  }
  return enqueue(Job{0, device::BluetoothOp::kSelectCodec, address, std::move(cb), codec});
}

Result<std::uint64_t> FakeBluetooth::enqueue(Job job) {
  std::uint64_t id = 0;
  bool now = false;
  {
    const std::lock_guard lock(mutex_);
    id = next_job_++;
    job.id = id;
    jobs_.push_back(std::move(job));
    now = immediate_;
  }
  if (now) run_pending();
  return id;
}

void FakeBluetooth::set_immediate(bool on) {
  const std::lock_guard lock(mutex_);
  immediate_ = on;
}

device::Subscription FakeBluetooth::on_change(std::function<void()> cb) {
  const std::lock_guard lock(mutex_);
  const int key = next_cb_++;
  callbacks_[key] = std::move(cb);
  return device::Subscription([this, key] {
    const std::lock_guard l(mutex_);
    callbacks_.erase(key);
  });
}

void FakeBluetooth::add_nearby(device::BluetoothDevice d) {
  const std::lock_guard lock(mutex_);
  nearby_.push_back(std::move(d));
}

void FakeBluetooth::add_known(device::BluetoothDevice d) {
  std::vector<std::function<void()>> cbs;
  {
    const std::lock_guard lock(mutex_);
    known_[d.address] = std::move(d);
    for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
  }
  for (const auto& cb : cbs) cb();
}

void FakeBluetooth::fail_next(device::BluetoothOp op, std::string message) {
  const std::lock_guard lock(mutex_);
  failures_[op] = std::move(message);
}

std::size_t FakeBluetooth::run_pending() {
  std::vector<Job> jobs;
  std::vector<std::pair<device::BluetoothCallback, device::BluetoothEvent>> events;
  std::vector<std::function<void()>> changed;
  {
    const std::lock_guard lock(mutex_);
    jobs.swap(jobs_);
    for (auto& j : jobs) {
      device::BluetoothEvent ev{j.id, j.op, j.address, device::BluetoothEvent::Phase::kDone, {}};
      if (auto f = failures_.find(j.op); f != failures_.end()) {
        ev.phase = device::BluetoothEvent::Phase::kFailed;
        ev.message = f->second;
        failures_.erase(f);
      } else {
        using Op = device::BluetoothOp;
        auto it = known_.find(j.address);
        const bool needs_known = j.op != Op::kScanStart && j.op != Op::kScanStop;
        if (needs_known && it == known_.end()) {
          ev.phase = device::BluetoothEvent::Phase::kFailed;
          ev.message = "device not found";
        } else {
          switch (j.op) {
            case Op::kScanStart:
              scanning_ = true;
              for (const auto& d : nearby_) known_.emplace(d.address, d);
              break;
            case Op::kScanStop:
              scanning_ = false;
              break;
            case Op::kPair:
              it->second.paired = true;
              break;
            case Op::kTrust:
              it->second.trusted = true;
              break;
            case Op::kConnect:
              if (!it->second.paired) {
                ev.phase = device::BluetoothEvent::Phase::kFailed;
                ev.message = "not paired";
              } else {
                it->second.connected = true;
              }
              break;
            case Op::kDisconnect:
              it->second.connected = false;
              break;
            case Op::kRemove:
              known_.erase(it);
              break;
            case Op::kSelectCodec: {
              auto& d = it->second;
              if (!d.connected) {
                ev.phase = device::BluetoothEvent::Phase::kFailed;
                ev.message = "not connected";
              } else if (std::find(d.codecs.begin(), d.codecs.end(), j.codec) == d.codecs.end()) {
                ev.phase = device::BluetoothEvent::Phase::kFailed;
                ev.message = "the speaker does not offer that codec";
              } else {
                d.codec = j.codec;
                d.codec_name = std::string(device::to_string(j.codec));
              }
              break;
            }
          }
        }
      }
      if (j.cb) events.emplace_back(j.cb, ev);
    }
    for (const auto& [k, cb] : callbacks_) changed.push_back(cb);
  }
  for (auto& [cb, ev] : events) cb(ev);
  if (!jobs.empty()) {
    for (auto& cb : changed) cb();
  }
  return jobs.size();
}

}  // namespace huysync::backends::fake
