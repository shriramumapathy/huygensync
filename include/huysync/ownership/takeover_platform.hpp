// TakeoverPlatform: the handful of operating-system actions that taking over the audio devices consists
// of, each with its undo. The order, the record and the recovery live in OwnershipCoordinator, in core;
// a platform only has to do one action at a time.
// Contract:
//   - apply() does one action or fails leaving nothing half-done that undo() cannot clean up.
//   - undo() is idempotent and safe when apply() never ran or ran only in part: the coordinator calls it
//     for every recorded action after a crash, without knowing how far apply() got.
//   - undo() never touches anything apply() did not create (a file somebody else wrote, a service somebody
//     else started).
//   - route_jack() switches a card whose mixer was prepared between its speakers and its headphone jack.
//     It changes only controls kPrepareMixer recorded, so undoing that action puts them back. A card with
//     no such controls is left alone and succeeds.
// Thread-safety: the coordinator serialises its calls. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "huysync/device/device_ownership.hpp"
#include "huysync/util/result.hpp"

namespace huysync::ownership {

enum class ActionKind : std::uint8_t {
  kReserveCard,              // target: card index. Undo: give the card back.
  kRememberSpeaker,          // target: address. Does nothing; undo reconnects the speaker to the desktop.
  kDisableSessionBluetooth,  // the desktop's session manager lets go of Bluetooth audio. Undo: takes it back.
  kStartBluetoothAudio,      // our Bluetooth audio service starts. Undo: stops it.
  kAttachSpeaker,            // target: address. Reconnects the speaker so it attaches to our service.
  // target: card index; detail: the mixer settings found before the takeover. Makes a card we hold audible
  // and gives its microphone a usable gain (the desktop leaves a card it lets go of muted). Undo: puts the
  // settings in `detail` back.
  kPrepareMixer,
  // Windows: the desktop's default output moves to a spare output HuygenSync does not play on, whose sound
  // it captures (loopback) and plays on the group. target: the spare's endpoint id; detail: the endpoint
  // that was the default. Undo: makes `detail` the default again.
  kRedirectDefaultOutput,
};
std::string_view to_string(ActionKind k) noexcept;
std::optional<ActionKind> action_kind_from_string(std::string_view s) noexcept;

struct Action {
  ActionKind kind = ActionKind::kReserveCard;
  std::string target;
  std::string detail = {};  // what undo needs to know; only kPrepareMixer has one
  friend bool operator==(const Action&, const Action&) = default;
};
inline constexpr std::size_t kMaxActionDetail = 4096;
// True if `a.target` has the only form its kind allows (a card index, a Bluetooth address, an audio
// endpoint id, or nothing) and `a.detail` is empty or, for a mixer, short plain text, or for a redirect an
// endpoint id (the platform reads it strictly itself).
// Checked before an action is recorded and again when a record is read back.
bool is_valid_action(const Action& a) noexcept;
// For people: "sound card 0", "Bluetooth audio", "speaker AA:BB:CC:DD:EE:FF".
std::string describe(const Action& a);

struct Survey {
  std::vector<std::string> cards;     // card indices that can be reserved
  std::vector<std::string> speakers;  // addresses of the Bluetooth speakers connected now
  // Card index and its mixer settings as they are now, for each card whose mixer the platform can set.
  std::vector<std::pair<std::string, std::string>> mixers;
  // Empty when Bluetooth can be taken over; otherwise why not, and what the user should do.
  std::string bluetooth_problem;
  bool bluetooth_audio_running = false;           // already running: not ours to start or stop
  std::vector<device::HeadphoneCard> headphones;  // what each card's headphone jack can do
  // Windows: the default output now and the spare to move it to, when there is a spare.
  std::optional<std::pair<std::string, std::string>> default_output;
  // Windows: why the desktop's sound cannot be routed through HuygenSync (no silent spare), and what to do.
  std::string redirect_problem;
  // Whether taking over includes Bluetooth audio (Linux: BlueALSA). Windows keeps its own Bluetooth stack.
  bool manages_bluetooth = true;
};

class TakeoverPlatform {
 public:
  virtual ~TakeoverPlatform() = default;
  virtual Result<Survey> survey() = 0;
  virtual Status apply(const Action& action) = 0;
  virtual Status undo(const Action& action) = 0;
  virtual Status route_jack(const std::string& card, device::JackRoute route) = 0;
};

}  // namespace huysync::ownership
