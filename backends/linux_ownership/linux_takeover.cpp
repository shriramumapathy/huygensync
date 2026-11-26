#include "linux_takeover.hpp"

#include <array>
#include <mutex>

#include "card_mixer.hpp"
#include "card_reservation.hpp"
#include "hda_logic.hpp"
#include "mixer_logic.hpp"
#include "systemd_units.hpp"
#include "takeover_logic.hpp"

namespace huysync::backends::linux_ownership {
namespace {

using ownership::Action;
using ownership::ActionKind;

constexpr const char* kSessionUnit = "wireplumber.service";
// Upstream's unit name, then the one older Debian packages used.
constexpr std::array<const char*, 2> kBluetoothAudioUnits{"bluealsa.service", "bluez-alsa.service"};
constexpr const char* kBluetoothAudioBusName = "org.bluealsa";
constexpr auto kBluetoothTimeout = std::chrono::seconds(20);
constexpr int kConnectAttempts = 4;

// One Bluetooth request, waited for. The state is shared with the callback because the manager may call
// back after we gave up waiting.
struct Pending {
  std::mutex mutex;
  bool done = false;
  bool failed = false;
  std::string message;
  std::unique_ptr<util::Waiter> waiter;
};

class LinuxTakeover final : public ownership::TakeoverPlatform {
 public:
  explicit LinuxTakeover(LinuxTakeoverConfig c)
      : c_(std::move(c)),
        file_(*c_.fs, c_.session_config_dir),
        user_(Manager::kUser, *c_.clock),
        system_(Manager::kSystem, *c_.clock) {}

  Result<ownership::Survey> survey() override {
    ownership::Survey s;
    if (const auto text = c_.fs->read(c_.card_list)) s.cards = parse_card_list(*text);
    survey_mixers(s);
    survey_headphones(s);
    if (c_.bluetooth == nullptr) {
      s.bluetooth_problem = "Bluetooth is not available, so Bluetooth speakers are not taken over";
      return s;
    }
    if (bluetooth_unit().empty()) {
      s.bluetooth_problem =
          "BlueALSA is not installed, so Bluetooth speakers cannot be used: run "
          "\"sudo apt install bluez-alsa-utils libasound2-plugin-bluez\"";
      return s;
    }
    if (!user_.active(kSessionUnit)) {
      s.bluetooth_problem =
          "wireplumber.service is not running in this session, so Bluetooth speakers "
          "cannot be taken from the desktop";
      return s;
    }
    s.bluetooth_audio_running = system_.name_has_owner(kBluetoothAudioBusName);
    for (const auto& d : c_.bluetooth->devices()) {
      if (d.connected && d.audio_sink) s.speakers.push_back(d.address.str());
    }
    return s;
  }

  Status apply(const Action& a) override {
    switch (a.kind) {
      case ActionKind::kReserveCard: {
        if (auto s = reservations(); !s) return s;
        return cards_->reserve(a.target);
      }
      case ActionKind::kRememberSpeaker:
        return {};
      case ActionKind::kDisableSessionBluetooth:
        if (auto s = file_.install(); !s) return s;
        return user_.restart(kSessionUnit);
      case ActionKind::kStartBluetoothAudio: {
        const std::string unit = bluetooth_unit();
        if (unit.empty()) return Error{ErrorCode::kUnavailable, "BlueALSA is not installed"};
        return system_.start(unit);
      }
      case ActionKind::kAttachSpeaker:
        return reconnect(a.target);
      case ActionKind::kPrepareMixer: {
        // Read again: the desktop changes the mixer (mutes the outputs) as it lets go of the card.
        const auto elements = read_card_mixer(a.target);
        if (!elements) return elements.error();
        return write_card_mixer(a.target, mixer_targets(*elements));
      }
      case ActionKind::kRedirectDefaultOutput:
        return Error{ErrorCode::kUnsupported, "the default output is Windows' to move, not Linux's"};
    }
    return Error{ErrorCode::kInternal, "unknown takeover action"};
  }

  Status undo(const Action& a) override {
    switch (a.kind) {
      case ActionKind::kReserveCard:
        // After a kill there is no connection and nothing held: the names went with the process.
        return cards_ ? cards_->release(a.target) : Status{};
      case ActionKind::kRememberSpeaker:
        return reconnect(a.target);
      case ActionKind::kDisableSessionBluetooth: {
        const bool ours = c_.fs->exists(file_.path());
        if (auto s = file_.remove(); !s) return s;
        // Restart only if our file was there to be read: otherwise the desktop was never changed.
        if (!ours || c_.fs->exists(file_.path())) return {};
        return user_.restart(kSessionUnit);
      }
      case ActionKind::kStartBluetoothAudio: {
        const std::string unit = bluetooth_unit();
        if (unit.empty() || !system_.active(unit)) return {};
        return system_.stop(unit);
      }
      case ActionKind::kAttachSpeaker:
        return {};
      case ActionKind::kPrepareMixer: {
        const auto found = parse_mixer_settings(a.detail);
        if (!found) return found.error();
        return write_card_mixer(a.target, *found);
      }
      case ActionKind::kRedirectDefaultOutput:
        return {};  // never applied here: nothing to put back
    }
    return Error{ErrorCode::kInternal, "unknown takeover action"};
  }

  Status route_jack(const std::string& card, device::JackRoute route) override {
    const auto elements = read_card_mixer(card);
    if (!elements) return elements.error();
    // Headphones that are an output of their own play beside the speakers whatever the route says.
    auto targets = independent_targets(*elements);
    if (targets.empty()) targets = jack_route_targets(*elements, route);
    if (targets.empty()) return {};
    return write_card_mixer(card, targets);
  }

 private:
  // For each card whose mixer the daemon would change: what is there now, for the record. A card whose
  // mixer cannot be read or written down is left alone.
  void survey_mixers(ownership::Survey& s) {
    if (!card_mixer_available()) return;
    for (const auto& card : s.cards) {
      const auto elements = read_card_mixer(card);
      if (!elements) continue;
      const std::string text = format_mixer_settings(current_settings(*elements, mixer_targets(*elements)),
                                                     ownership::kMaxActionDetail);
      if (!text.empty()) s.mixers.emplace_back(card, text);
    }
  }

  // For each card: can its headphone jack be an output of its own? Read from its codec descriptions and
  // its playback PCMs' names under /proc/asound (next to the card list). Only reads.
  void survey_headphones(ownership::Survey& s) {
    for (const auto& [card, split] : scan_cards(*c_.fs, c_.card_list.parent_path()))
      s.headphones.push_back({card, std::string(to_string(split))});
  }

  Status reservations() {
    if (cards_) return {};
    auto r = connect_reservations();
    if (!r) return r.error();
    cards_ = std::move(*r);
    return {};
  }

  std::string bluetooth_unit() {
    for (const char* unit : kBluetoothAudioUnits) {
      if (system_.installed(unit)) return unit;
    }
    return {};
  }

  Status bluetooth_request(device::BluetoothOp op, const std::string& address) {
    auto pending = std::make_shared<Pending>();
    pending->waiter = c_.clock->make_waiter();
    auto job = c_.bluetooth->request(op, DeviceId{address}, [pending](const device::BluetoothEvent& ev) {
      using Phase = device::BluetoothEvent::Phase;
      if (ev.phase != Phase::kDone && ev.phase != Phase::kFailed) return;
      {
        const std::lock_guard lock(pending->mutex);
        pending->done = true;
        pending->failed = ev.phase == Phase::kFailed;
        pending->message = ev.message;
      }
      pending->waiter->notify();
    });
    if (!job) return job.error();
    const auto deadline = c_.clock->now() + kBluetoothTimeout;
    for (;;) {
      {
        const std::lock_guard lock(pending->mutex);
        if (pending->done) {
          if (pending->failed) return Error{ErrorCode::kIo, pending->message};
          return {};
        }
      }
      if (c_.clock->now() >= deadline)
        return Error{ErrorCode::kTimeout, "the speaker did not answer in time"};
      pending->waiter->wait_until(deadline);
    }
  }

  // Disconnects and connects the speaker, so that it attaches to whichever side handles Bluetooth audio
  // now. That side registers its audio endpoints a moment after its service starts and there is no signal
  // for it, so a refused connection is tried again a few times, one second apart.
  Status reconnect(const std::string& address) {
    if (c_.bluetooth == nullptr) return {};
    (void)bluetooth_request(device::BluetoothOp::kDisconnect, address);
    Status last;
    const auto pause = c_.clock->make_waiter();
    for (int attempt = 0; attempt < kConnectAttempts; ++attempt) {
      if (attempt > 0) pause->wait_until(c_.clock->now() + std::chrono::seconds(1));
      last = bluetooth_request(device::BluetoothOp::kConnect, address);
      if (last) return {};
    }
    return last;
  }

  LinuxTakeoverConfig c_;
  SessionConfigFile file_;
  SystemdUnits user_;
  SystemdUnits system_;
  std::unique_ptr<CardReservations> cards_;
};

}  // namespace

std::unique_ptr<ownership::TakeoverPlatform> make_takeover_platform(LinuxTakeoverConfig config) {
  return std::make_unique<LinuxTakeover>(std::move(config));
}

}  // namespace huysync::backends::linux_ownership
