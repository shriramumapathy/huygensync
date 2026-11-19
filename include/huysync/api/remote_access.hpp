// RemoteAccess: who may use HuygenSync from another device on the local network (the phone remote, P10).
// A phone pairs once with a short one-time code shown on this computer; it receives a device token that
// it keeps, and every request from it carries that token. Only a digest of each token is stored
// (remotes.toml in the state directory), so the file does not let anyone in. A code is 8 characters from
// a 32-letter alphabet without look-alikes, lasts five minutes, works once, and is cancelled after five
// wrong tries; any device can be revoked.
// Thread-safety: every method may be called from any thread (the web server's and the API's). Not
// real-time safe.
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/clock.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/wall_clock.hpp"

namespace huysync::api {

struct RemoteDevice {
  std::string id;              // 8 hex digits, for listing and revoking
  std::string name;            // what the phone called itself, cleaned
  std::string token_hash;      // SHA-256 of the token, hex
  std::int64_t paired_at = 0;  // unix seconds
};

class RemoteStore {
 public:
  virtual ~RemoteStore() = default;
  virtual std::vector<RemoteDevice> load() = 0;
  virtual Status save(const std::vector<RemoteDevice>& devices) = 0;
};

struct PairingCode {
  std::string code;
  Duration expires_in{0};
};

class RemoteAccess {
 public:
  static constexpr std::size_t kCodeLength = 8;
  static constexpr int kMaxTries = 5;
  static constexpr std::size_t kMaxDevices = 32;
  static constexpr Duration kCodeLife = std::chrono::minutes(5);
  // `random(n)` returns n unpredictable bytes (std::random_device in the daemon; seeded in tests).
  using Random = std::function<std::string(std::size_t)>;

  RemoteAccess(const util::Clock& clock, const util::WallClock& wall, RemoteStore* store, Random random);

  // A new code; any open one stops working.
  PairingCode begin_pairing();
  // The code shown on this computer, in exchange for a device token (64 hex digits). Wrong, used,
  // expired or cancelled codes are refused alike.
  Result<std::string> pair(std::string_view code, std::string_view name);
  // The device a token belongs to, or nothing.
  [[nodiscard]] std::optional<RemoteDevice> authorise(std::string_view token) const;
  [[nodiscard]] std::vector<RemoteDevice> devices() const;
  Status revoke(std::string_view id);
  // Seconds the open code has left, 0 when none is open.
  [[nodiscard]] double pairing_left_s() const;

  // Upper-case, without spaces or dashes: what a person may type for a code.
  static std::string normalise_code(std::string_view typed);

 private:
  std::string hex(std::size_t bytes);
  Status save_locked();

  const util::Clock& clock_;
  const util::WallClock& wall_;
  RemoteStore* store_;
  Random random_;
  mutable std::mutex mutex_;
  std::vector<RemoteDevice> devices_;
  std::string code_;
  TimePoint code_until_{};
  int tries_ = 0;
};

}  // namespace huysync::api
