#include "huysync/api/remote_access.hpp"

#include <algorithm>

#include "huysync/util/sha256.hpp"

namespace huysync::api {
namespace {

constexpr std::string_view kAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";  // no 0/O, 1/I

// Equal strings, in a time that does not depend on where they differ.
bool same(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  unsigned diff = 0;
  for (std::size_t i = 0; i < a.size(); ++i)
    diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
  return diff == 0;
}

std::string clean_name(std::string_view name) {
  std::string out;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u >= 0x20 && u != 0x7F) out += c;
    if (out.size() >= 48) break;
  }
  return out.empty() ? std::string("phone") : out;
}

}  // namespace

RemoteAccess::RemoteAccess(const util::Clock& clock, const util::WallClock& wall, RemoteStore* store,
                           Random random)
    : clock_(clock), wall_(wall), store_(store), random_(std::move(random)) {
  if (store_) {
    for (auto& d : store_->load()) {
      if (d.id.size() == 8 && d.token_hash.size() == 64 && devices_.size() < kMaxDevices)
        devices_.push_back(std::move(d));
    }
  }
}

std::string RemoteAccess::hex(std::size_t bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  const std::string raw = random_(bytes);
  std::string out;
  for (const char c : raw) {
    const auto u = static_cast<unsigned char>(c);
    out += kHex[u >> 4];
    out += kHex[u & 0x0F];
  }
  return out;
}

std::string RemoteAccess::normalise_code(std::string_view typed) {
  std::string out;
  for (const char c : typed) {
    if (c == ' ' || c == '-') continue;
    out += static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
  }
  return out;
}

PairingCode RemoteAccess::begin_pairing() {
  const std::lock_guard lock(mutex_);
  const std::string raw = random_(kCodeLength);
  code_.clear();
  for (const char c : raw) code_ += kAlphabet[static_cast<unsigned char>(c) % kAlphabet.size()];
  code_until_ = clock_.now() + kCodeLife;
  tries_ = 0;
  return {code_, kCodeLife};
}

double RemoteAccess::pairing_left_s() const {
  const std::lock_guard lock(mutex_);
  if (code_.empty()) return 0.0;
  const auto left = code_until_ - clock_.now();
  return left > Duration::zero() ? to_seconds(left) : 0.0;
}

Result<std::string> RemoteAccess::pair(std::string_view typed, std::string_view name) {
  const std::lock_guard lock(mutex_);
  const std::string code = normalise_code(typed);
  if (code_.empty() || clock_.now() >= code_until_) {
    code_.clear();
    return Error{ErrorCode::kPermission, "no pairing is open: start one on the computer"};
  }
  if (!same(code, code_)) {
    if (++tries_ >= kMaxTries) code_.clear();  // guessing ends the pairing
    return Error{ErrorCode::kPermission, "that code is not the one shown"};
  }
  code_.clear();  // once only
  if (devices_.size() >= kMaxDevices)
    return Error{ErrorCode::kOutOfRange, "too many paired devices: revoke one"};
  const std::string token = hex(32);
  devices_.push_back({hex(4), clean_name(name), util::sha256_hex(token), wall_.unix_seconds()});
  if (auto s = save_locked(); !s) {
    devices_.pop_back();
    return s.error();
  }
  return token;
}

std::optional<RemoteDevice> RemoteAccess::authorise(std::string_view token) const {
  if (token.size() != 64) return std::nullopt;
  const std::string digest = util::sha256_hex(token);
  const std::lock_guard lock(mutex_);
  for (const auto& d : devices_) {
    if (same(d.token_hash, digest)) return d;
  }
  return std::nullopt;
}

std::vector<RemoteDevice> RemoteAccess::devices() const {
  const std::lock_guard lock(mutex_);
  return devices_;
}

Status RemoteAccess::revoke(std::string_view id) {
  const std::lock_guard lock(mutex_);
  const auto it =
      std::find_if(devices_.begin(), devices_.end(), [&](const RemoteDevice& d) { return d.id == id; });
  if (it == devices_.end()) return Error{ErrorCode::kNotFound, "no paired device with that id"};
  devices_.erase(it);
  return save_locked();
}

Status RemoteAccess::save_locked() { return store_ ? store_->save(devices_) : ok_status(); }

}  // namespace huysync::api
