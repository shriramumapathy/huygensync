#include <map>
#include <mutex>

#include "bluealsa.hpp"

namespace huysync::backends::bluealsa {

namespace {

class BlueAlsaProvider final : public device::DeviceProvider {
 public:
  BlueAlsaProvider(device::BluetoothManager& bluetooth, util::Clock& clock)
      : bluetooth_(bluetooth), clock_(clock) {
    known_ = connected();
    subscription_ = bluetooth_.on_change([this] { refresh(); });
  }
  ~BlueAlsaProvider() override { subscription_.reset(); }
  BlueAlsaProvider(const BlueAlsaProvider&) = delete;
  BlueAlsaProvider& operator=(const BlueAlsaProvider&) = delete;

  [[nodiscard]] std::string_view name() const noexcept override { return "bluealsa"; }

  std::vector<device::DeviceInfo> enumerate() override {
    std::vector<device::DeviceInfo> v;
    for (const auto& [address, dev] : connected()) v.push_back(device_info(dev));
    return v;
  }

  device::Subscription on_change(device::DeviceCallback cb) override {
    const std::lock_guard lock(mutex_);
    const int key = next_cb_++;
    callbacks_[key] = std::move(cb);
    return device::Subscription([this, key] {
      const std::lock_guard l(mutex_);
      callbacks_.erase(key);
    });
  }

  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override {
    const auto address = address_from_id(id.str());
    if (!address) return nullptr;
    const auto now = connected();
    const auto it = now.find(*address);
    if (it == now.end()) return nullptr;
    return make_output(it->second, clock_);
  }

 private:
  using Devices = std::map<std::string, device::BluetoothDevice>;

  Devices connected() {
    Devices v;
    for (auto& d : bluetooth_.devices()) {
      if (!d.connected || !d.audio_sink || !device::is_valid_bluetooth_address(d.address.str())) continue;
      auto address = d.address.str();
      v.emplace(std::move(address), std::move(d));
    }
    return v;
  }

  // Compares the manager's devices with the last list and reports what changed.
  void refresh() {
    Devices now = connected();
    std::vector<std::pair<device::DeviceChange, device::DeviceInfo>> changes;
    std::vector<device::DeviceCallback> cbs;
    {
      const std::lock_guard lock(mutex_);
      for (const auto& [address, dev] : now) {
        const auto it = known_.find(address);
        if (it == known_.end()) {
          changes.emplace_back(device::DeviceChange::kAdded, device_info(dev));
        } else if (it->second.name != dev.name || it->second.delay_report != dev.delay_report) {
          changes.emplace_back(device::DeviceChange::kChanged, device_info(dev));
        }
      }
      for (const auto& [address, dev] : known_) {
        if (!now.contains(address)) changes.emplace_back(device::DeviceChange::kRemoved, device_info(dev));
      }
      known_ = std::move(now);
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    for (const auto& [change, info] : changes) {
      for (const auto& cb : cbs) cb(change, info);
    }
  }

  device::BluetoothManager& bluetooth_;
  util::Clock& clock_;
  std::mutex mutex_;
  Devices known_;
  std::map<int, device::DeviceCallback> callbacks_;
  int next_cb_ = 0;
  device::Subscription subscription_;
};

}  // namespace

std::unique_ptr<device::DeviceProvider> make_provider(device::BluetoothManager& bluetooth,
                                                      util::Clock& clock) {
  return std::make_unique<BlueAlsaProvider>(bluetooth, clock);
}

}  // namespace huysync::backends::bluealsa
