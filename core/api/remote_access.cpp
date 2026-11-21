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
  devices_.push_back({hex(4), clean_name(name), util::sha256_hex(token), wall_.unix_seconds(), {}, 0});
  if (auto s = save_locked(); !s) {
    devices_.pop_back();
    return s.error();
  }
  return token;
}

std::optional<RemoteDevice> RemoteAccess::authorise(std::string_view token) const {
  if (token.size() != 64) return std::nullopt;
  const std::string digest = util::sha256_hex(token);
  const std::int64_t now = wall_.unix_seconds();
  const std::lock_guard lock(mutex_);
  for (const auto& d : devices_) {
    if (!same(d.token_hash, digest)) continue;
    if (d.expires_at != 0 && now >= d.expires_at) return std::nullopt;  // a guest whose time is up
    if (!parse_scope(d.scope)) return std::nullopt;                     // a scope this build does not know
    return d;
  }
  return std::nullopt;
}

Result<std::pair<std::string, RemoteDevice>> RemoteAccess::invite(std::string_view scope,
                                                                  std::string_view name, Duration lifetime) {
  const auto g = parse_scope(scope);
  if (!g || g->kind == Grant::Kind::kDevice)
    return Error{ErrorCode::kInvalidArgument, "a guest is a listener or a speaker"};
  if (lifetime < Duration::zero() || lifetime > kMaxGuestLife)
    return Error{ErrorCode::kOutOfRange, "a guest link lasts at most 48 hours"};
  const std::lock_guard lock(mutex_);
  // Guests whose time is up make room first.
  const std::int64_t now = wall_.unix_seconds();
  std::erase_if(devices_, [&](const RemoteDevice& d) { return d.expires_at != 0 && now >= d.expires_at; });
  if (devices_.size() >= kMaxDevices)
    return Error{ErrorCode::kOutOfRange, "too many paired devices: revoke one"};
  const std::string token = hex(32);
  const std::int64_t until =
      lifetime == Duration::zero() ? 0 : now + static_cast<std::int64_t>(to_seconds(lifetime));
  RemoteDevice d{hex(4), clean_name(name), util::sha256_hex(token), now, std::string(scope), until};
  devices_.push_back(d);
  if (auto s = save_locked(); !s) {
    devices_.pop_back();
    return s.error();
  }
  return std::pair{token, d};
}

std::optional<Grant> parse_scope(std::string_view scope) {
  if (scope.empty()) return Grant{};
  if (scope == "speaker") return Grant{Grant::Kind::kSpeaker, {}};
  if (scope.starts_with("listener:") && scope.size() > 9 && scope.size() <= 9 + 128) {
    const std::string_view id = scope.substr(9);
    for (const char c : id) {
      if (static_cast<unsigned char>(c) < 0x21 || c == 0x7f) return std::nullopt;
    }
    return Grant{Grant::Kind::kListener, std::string(id)};
  }
  return std::nullopt;
}

bool grant_allows(const Grant& g, std::string_view method, const Json& params) {
  if (g.kind == Grant::Kind::kDevice) return true;
  // Reading is allowed to every guest: what plays, and how it is going.
  for (const char* m :
       {"state.get", "telemetry.subscribe", "telemetry.unsubscribe", "api.schema", "remote.status"}) {
    if (method == m) return true;
  }
  if (g.kind == Grant::Kind::kSpeaker) return false;  // P21: its stream has its own endpoint
  for (const char* m : {"eq.presets", "hearing.list"}) {
    if (method == m) return true;
  }
  // A listener changes their own output only.
  for (const char* m : {"output.set_gain", "output.mute", "output.set_eq", "output.set_eq_preset",
                        "output.bypass_eq", "output.set_hearing", "output.set_balance", "hearing.tone"}) {
    if (method == m) {
      const auto it = params.find("id");
      return it != params.end() && it->is_string() && it->get<std::string>() == g.output;
    }
  }
  return false;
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
  revision_.fetch_add(1, std::memory_order_acq_rel);
  return save_locked();
}

Status RemoteAccess::save_locked() { return store_ ? store_->save(devices_) : ok_status(); }

}  // namespace huysync::api
