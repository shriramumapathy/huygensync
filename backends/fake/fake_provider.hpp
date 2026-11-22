// FakeProvider and FakeBluetooth: simulated device discovery and Bluetooth control.
// FakeProvider creates FakeOutputs from configs; add()/remove() fire change callbacks like hot-plug.
// FakeBluetooth queues requests and completes them when run_pending() is called, so tests decide when
// "asynchronous" work happens. Addresses are validated like a real backend would.
// Thread-safety: all public methods are safe from any thread.
#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/device/output_device.hpp"

#include "fake/fake_output.hpp"

namespace huysync::backends::fake {

class FakeProvider final : public device::DeviceProvider {
 public:
  explicit FakeProvider(util::Clock& clock) : clock_(clock) {}
  [[nodiscard]] std::string_view name() const noexcept override { return "fake"; }
  std::vector<device::DeviceInfo> enumerate() override;
  device::Subscription on_change(device::DeviceCallback cb) override;
  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override;

  void add(FakeOutputConfig config);
  void remove(const DeviceId& id);
  // The FakeOutput most recently created for `id` (owned by whoever holds the unique_ptr); null once that
  // owner let it go.
  [[nodiscard]] FakeOutput* last_created(const DeviceId& id);
  // The same, shared: it lives on while the caller holds it, after the engine let it go. For a simulated
  // room that hears the outputs from another thread (FakeMic, RoomSource::keep).
  [[nodiscard]] std::shared_ptr<const FakeOutput> holding(const DeviceId& id);

 private:
  util::Clock& clock_;
  std::mutex mutex_;
  std::map<DeviceId, FakeOutputConfig> configs_;
  std::map<DeviceId, std::weak_ptr<FakeOutput>> created_;
  std::map<int, device::DeviceCallback> callbacks_;
  int next_cb_ = 0;
};

class FakeBluetooth final : public device::BluetoothManager {
 public:
  std::vector<device::BluetoothDevice> devices() override;
  Result<std::uint64_t> request(device::BluetoothOp op, const DeviceId& address,
                                device::BluetoothCallback cb) override;
  device::Subscription on_change(std::function<void()> cb) override;
  // Succeeds for a connected device that lists `codec` in its codecs (set them with add_known).
  Result<std::uint64_t> select_codec(const DeviceId& address, device::Codec codec,
                                     device::BluetoothCallback cb) override;

  // Test controls.
  void add_nearby(device::BluetoothDevice d);  // becomes visible once a scan runs
  void add_known(device::BluetoothDevice d);  // already paired, or seen before; replaces one with its address
  void fail_next(device::BluetoothOp op, std::string message);
  std::size_t run_pending();  // completes queued jobs; returns how many ran
  // Complete every request as it is made (the simulated daemon, where nobody calls run_pending()).
  void set_immediate(bool on);

 private:
  struct Job {
    std::uint64_t id;
    device::BluetoothOp op;
    DeviceId address;
    device::BluetoothCallback cb;
    device::Codec codec = device::Codec::kSbc;  // kSelectCodec only
  };
  Result<std::uint64_t> enqueue(Job job);
  std::mutex mutex_;
  std::vector<device::BluetoothDevice> nearby_;
  std::map<DeviceId, device::BluetoothDevice> known_;
  std::vector<Job> jobs_;
  std::map<device::BluetoothOp, std::string> failures_;
  std::map<int, std::function<void()>> callbacks_;
  int next_cb_ = 0;
  std::uint64_t next_job_ = 1;
  bool scanning_ = false;
  bool immediate_ = false;
};

}  // namespace huysync::backends::fake
