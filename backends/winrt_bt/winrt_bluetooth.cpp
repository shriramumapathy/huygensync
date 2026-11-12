// UNTESTED: written on Linux, never compiled locally.
#include "winrt_bluetooth.hpp"

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "winrt_bt_logic.hpp"

namespace huysync::backends::winrt_bt {
namespace {

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Enumeration;

class WinRtBluetooth final : public device::BluetoothManager {
 public:
  WinRtBluetooth() {
    // Classic Bluetooth devices, paired or not.
    watcher_ = DeviceInformation::CreateWatcher(BluetoothDevice::GetDeviceSelectorFromPairingState(false));
    watcher_.Added([this](const DeviceWatcher&, const DeviceInformation& info) { add(info); });
    watcher_.Removed(
        [this](const DeviceWatcher&, const DeviceInformationUpdate& u) { remove(winrt::to_string(u.Id())); });
  }
  ~WinRtBluetooth() override {
    if (watcher_.Status() == DeviceWatcherStatus::Started) watcher_.Stop();
  }

  std::vector<device::BluetoothDevice> devices() override {
    const std::lock_guard lock(mutex_);
    std::vector<device::BluetoothDevice> v;
    for (const auto& [id, d] : by_id_) v.push_back(d.dev);
    return v;
  }

  Result<std::uint64_t> request(device::BluetoothOp op, const DeviceId& address,
                                device::BluetoothCallback cb) override {
    const bool scan = op == device::BluetoothOp::kScanStart || op == device::BluetoothOp::kScanStop;
    if (!scan && !address_to_u64(address.str()))
      return Error{ErrorCode::kInvalidArgument, "malformed Bluetooth address"};
    if (op == device::BluetoothOp::kConnect || op == device::BluetoothOp::kDisconnect) {
      return Error{ErrorCode::kUnsupported, "Windows connects paired audio devices itself"};
    }
    const std::uint64_t job = next_job_++;
    run(job, op, address, std::move(cb));
    return job;
  }

  device::Subscription on_change(std::function<void()> cb) override {
    const std::lock_guard lock(mutex_);
    callbacks_[next_cb_] = std::move(cb);
    const int key = next_cb_++;
    return device::Subscription([this, key] {
      const std::lock_guard l(mutex_);
      callbacks_.erase(key);
    });
  }

 private:
  struct Known {
    device::BluetoothDevice dev;
    DeviceInformation info{nullptr};
  };

  void add(const DeviceInformation& info) {
    auto bt = BluetoothDevice::FromIdAsync(info.Id()).get();
    if (!bt) return;
    Known k;
    k.dev.address = DeviceId{u64_to_address(bt.BluetoothAddress())};
    k.dev.name = winrt::to_string(info.Name()).substr(0, 248);
    k.dev.paired = info.Pairing().IsPaired();
    k.dev.connected = bt.ConnectionStatus() == BluetoothConnectionStatus::Connected;
    k.info = info;
    {
      const std::lock_guard lock(mutex_);
      by_id_[winrt::to_string(info.Id())] = std::move(k);
    }
    notify();
  }

  void remove(const std::string& id) {
    {
      const std::lock_guard lock(mutex_);
      by_id_.erase(id);
    }
    notify();
  }

  void notify() {
    std::vector<std::function<void()>> cbs;
    {
      const std::lock_guard lock(mutex_);
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    for (auto& cb : cbs) cb();
  }

  DeviceInformation find(const DeviceId& address) {
    const std::lock_guard lock(mutex_);
    for (const auto& [id, k] : by_id_) {
      if (k.dev.address == address) return k.info;
    }
    return nullptr;
  }

  // Runs the operation on a WinRT background thread and reports through `cb`.
  winrt::fire_and_forget run(std::uint64_t job, device::BluetoothOp op, DeviceId address,
                             device::BluetoothCallback cb) {
    co_await winrt::resume_background();
    device::BluetoothEvent ev{job, op, address, device::BluetoothEvent::Phase::kDone, {}};
    try {
      switch (op) {
        case device::BluetoothOp::kScanStart:
          if (watcher_.Status() != DeviceWatcherStatus::Started) watcher_.Start();
          break;
        case device::BluetoothOp::kScanStop:
          if (watcher_.Status() == DeviceWatcherStatus::Started) watcher_.Stop();
          break;
        case device::BluetoothOp::kPair:
        case device::BluetoothOp::kTrust: {
          auto info = find(address);
          if (!info) throw std::runtime_error("device not found; scan first");
          const auto r = co_await info.Pairing().PairAsync();
          if (r.Status() != DevicePairingResultStatus::Paired &&
              r.Status() != DevicePairingResultStatus::AlreadyPaired) {
            throw std::runtime_error("pairing failed");
          }
          break;
        }
        case device::BluetoothOp::kRemove: {
          auto info = find(address);
          if (!info) throw std::runtime_error("device not found");
          co_await info.Pairing().UnpairAsync();
          break;
        }
        default:
          break;
      }
    } catch (const std::exception& e) {
      ev.phase = device::BluetoothEvent::Phase::kFailed;
      ev.message = e.what();
    } catch (const winrt::hresult_error& e) {
      ev.phase = device::BluetoothEvent::Phase::kFailed;
      ev.message = winrt::to_string(e.message());
    }
    if (cb) cb(ev);
  }

  DeviceWatcher watcher_{nullptr};
  std::mutex mutex_;
  std::map<std::string, Known> by_id_;
  std::map<int, std::function<void()>> callbacks_;
  int next_cb_ = 0;
  std::atomic<std::uint64_t> next_job_{1};
};

}  // namespace

Result<std::unique_ptr<device::BluetoothManager>> make_manager() {
  try {
    return std::unique_ptr<device::BluetoothManager>(std::make_unique<WinRtBluetooth>());
  } catch (const winrt::hresult_error&) {
    return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
  }
}

}  // namespace huysync::backends::winrt_bt
