#include "cast_logic.hpp"

#include <array>
#include <map>

namespace huysync::backends::cast {

namespace {

void varint(std::string& out, std::uint64_t v) {
  while (v >= 0x80) {
    out.push_back(static_cast<char>((v & 0x7F) | 0x80));
    v >>= 7;
  }
  out.push_back(static_cast<char>(v));
}
void field_string(std::string& out, int field, std::string_view s) {
  varint(out, static_cast<std::uint64_t>(field << 3 | 2));
  varint(out, s.size());
  out.append(s);
}
std::optional<std::uint64_t> read_varint(std::string_view& in) {
  std::uint64_t v = 0;
  for (int shift = 0; shift < 64; shift += 7) {
    if (in.empty()) return std::nullopt;
    const auto b = static_cast<unsigned char>(in.front());
    in.remove_prefix(1);
    v |= static_cast<std::uint64_t>(b & 0x7F) << shift;
    if ((b & 0x80) == 0) return v;
  }
  return std::nullopt;
}

// A DNS name at `at`, following compression pointers (at most 16); `next` is where the record goes on.
std::optional<std::string> dns_name(std::string_view p, std::size_t at, std::size_t& next) {
  std::string name;
  bool jumped = false;
  for (int hops = 0; hops < 16; ++hops) {
    if (at >= p.size()) return std::nullopt;
    const auto len = static_cast<unsigned char>(p[at]);
    if (len == 0) {
      if (!jumped) next = at + 1;
      return name;
    }
    if ((len & 0xC0) == 0xC0) {
      if (at + 1 >= p.size()) return std::nullopt;
      if (!jumped) next = at + 2;
      jumped = true;
      at = static_cast<std::size_t>((len & 0x3F) << 8 | static_cast<unsigned char>(p[at + 1]));
      continue;
    }
    if (at + 1 + len > p.size() || name.size() + len > 255) return std::nullopt;
    if (!name.empty()) name.push_back('.');
    name.append(p.substr(at + 1, len));
    at += 1 + len;
    // Plain labels go on without limit of hops (each one moves forward).
    --hops;
  }
  return std::nullopt;
}

std::uint16_t u16(std::string_view p, std::size_t at) {
  return static_cast<std::uint16_t>(static_cast<unsigned char>(p[at]) << 8 |
                                    static_cast<unsigned char>(p[at + 1]));
}

}  // namespace

std::string encode_frame(const CastMessage& m) {
  std::string body;
  varint(body, 1 << 3 | 0);  // protocol_version: CASTV2_1_0
  varint(body, 0);
  field_string(body, 2, m.source);
  field_string(body, 3, m.destination);
  field_string(body, 4, m.ns);
  varint(body, 5 << 3 | 0);  // payload_type: STRING
  varint(body, 0);
  field_string(body, 6, m.payload);
  std::string frame;
  const auto n = static_cast<std::uint32_t>(body.size());
  frame.push_back(static_cast<char>(n >> 24));
  frame.push_back(static_cast<char>(n >> 16));
  frame.push_back(static_cast<char>(n >> 8));
  frame.push_back(static_cast<char>(n));
  return frame + body;
}

std::uint32_t frame_length(std::string_view f) {
  if (f.size() < 4) return 0;
  return static_cast<std::uint32_t>(static_cast<unsigned char>(f[0])) << 24 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(f[1])) << 16 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(f[2])) << 8 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(f[3]));
}

std::optional<CastMessage> decode_message(std::string_view in) {
  if (in.size() > kMaxMessage) return std::nullopt;
  CastMessage m;
  bool text = true;
  while (!in.empty()) {
    const auto key = read_varint(in);
    if (!key) return std::nullopt;
    const auto field = *key >> 3;
    const auto wire = *key & 7;
    if (wire == 0) {
      const auto v = read_varint(in);
      if (!v) return std::nullopt;
      if (field == 5 && *v != 0) text = false;  // a binary payload: not for us
    } else if (wire == 2) {
      const auto len = read_varint(in);
      if (!len || *len > in.size()) return std::nullopt;
      const auto s = std::string(in.substr(0, *len));
      in.remove_prefix(*len);
      if (field == 2)
        m.source = s;
      else if (field == 3)
        m.destination = s;
      else if (field == 4)
        m.ns = s;
      else if (field == 6)
        m.payload = s;
    } else {
      return std::nullopt;  // no other wire types in a CastMessage
    }
  }
  if (!text || m.ns.empty()) return std::nullopt;
  return m;
}

std::string mdns_query() {
  std::string q(12, '\0');
  q[5] = 1;  // one question
  for (std::string_view label : {"_googlecast", "_tcp", "local"}) {
    q.push_back(static_cast<char>(label.size()));
    q.append(label);
  }
  q.push_back(0);
  q.append(std::string("\x00\x0c\x00\x01", 4));  // PTR, IN
  return q;
}

std::vector<Receiver> parse_mdns(std::string_view p) {
  std::vector<Receiver> out;
  if (p.size() < 12 || p.size() > 9000) return out;
  const std::size_t counts = static_cast<std::size_t>(u16(p, 6)) + u16(p, 8) + u16(p, 10);
  std::size_t at = 12;
  for (std::uint16_t q = u16(p, 4); q > 0; --q) {  // skip the questions
    std::size_t next = 0;
    if (!dns_name(p, at, next)) return out;
    at = next + 4;
  }
  std::map<std::string, Receiver> by_instance;
  std::map<std::string, std::string> target_of;  // instance -> SRV target
  std::map<std::string, std::string> ip_of;      // host -> address
  for (std::size_t r = 0; r < counts && r < 64; ++r) {
    std::size_t next = 0;
    const auto name = dns_name(p, at, next);
    if (!name || next + 10 > p.size()) break;
    const std::uint16_t type = u16(p, next);
    const std::uint16_t len = u16(p, next + 8);
    const std::size_t data = next + 10;
    if (data + len > p.size()) break;
    if (type == 12) {  // PTR: an instance of the service
      std::size_t n2 = 0;
      if (const auto inst = dns_name(p, data, n2); inst && name->starts_with("_googlecast._tcp"))
        by_instance[*inst].instance = *inst;
    } else if (type == 33 && len >= 7) {  // SRV: port and host
      std::size_t n2 = 0;
      by_instance[*name].instance = *name;
      by_instance[*name].port = u16(p, data + 4);
      if (const auto host = dns_name(p, data + 6, n2)) target_of[*name] = *host;
    } else if (type == 16) {  // TXT: fn=..., id=...
      by_instance[*name].instance = *name;
      std::size_t i = data;
      while (i < data + len) {
        const auto l = static_cast<unsigned char>(p[i]);
        if (i + 1 + l > data + len) break;
        const auto kv = p.substr(i + 1, l);
        if (kv.starts_with("fn=")) by_instance[*name].name = std::string(kv.substr(3, 64));
        if (kv.starts_with("id=")) by_instance[*name].id = std::string(kv.substr(3, 64));
        i += 1 + l;
      }
    } else if (type == 1 && len == 4) {  // A
      ip_of[*name] = std::to_string(static_cast<unsigned char>(p[data])) + "." +
                     std::to_string(static_cast<unsigned char>(p[data + 1])) + "." +
                     std::to_string(static_cast<unsigned char>(p[data + 2])) + "." +
                     std::to_string(static_cast<unsigned char>(p[data + 3]));
    }
    at = data + len;
  }
  for (auto& [inst, r] : by_instance) {
    const auto t = target_of.find(inst);
    if (t == target_of.end()) continue;
    const auto ip = ip_of.find(t->second);
    if (ip == ip_of.end()) continue;
    r.ip = ip->second;
    if (r.name.empty()) r.name = inst.substr(0, inst.find('.'));
    if (r.id.empty()) r.id = inst;
    out.push_back(r);
  }
  return out;
}

}  // namespace huysync::backends::cast
