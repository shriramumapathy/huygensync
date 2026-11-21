#include "mqtt_codec.hpp"

namespace huysync::backends::mqtt {
namespace {

void u16(std::string& s, std::size_t v) {
  s += static_cast<char>((v >> 8) & 0xFF);
  s += static_cast<char>(v & 0xFF);
}

void str(std::string& s, std::string_view v) {
  u16(s, v.size());
  s.append(v);
}

std::string packet(std::uint8_t first, const std::string& body) {
  std::string out(1, static_cast<char>(first));
  std::size_t n = body.size();
  do {  // remaining length: seven bits a byte, low first
    auto b = static_cast<std::uint8_t>(n % 128);
    n /= 128;
    if (n > 0) b = static_cast<std::uint8_t>(b | 0x80);
    out += static_cast<char>(b);
  } while (n > 0);
  return out + body;
}

std::uint16_t read16(std::string_view b, std::size_t at) {
  return static_cast<std::uint16_t>((static_cast<unsigned char>(b[at]) << 8) |
                                    static_cast<unsigned char>(b[at + 1]));
}

}  // namespace

std::string connect(const ConnectOptions& o) {
  std::string body;
  str(body, "MQTT");
  body += static_cast<char>(4);  // 3.1.1
  std::uint8_t flags = 0x02;     // clean session
  if (o.will)
    flags = static_cast<std::uint8_t>(flags | 0x04 | 0x08 | (o.will->retain ? 0x20 : 0));  // will, QoS 1
  if (!o.user.empty()) flags = static_cast<std::uint8_t>(flags | 0x80 | (o.password.empty() ? 0 : 0x40));
  body += static_cast<char>(flags);
  u16(body, o.keepalive_s);
  str(body, o.client_id);
  if (o.will) {
    str(body, o.will->topic);
    str(body, o.will->payload);
  }
  if (!o.user.empty()) {
    str(body, o.user);
    if (!o.password.empty()) str(body, o.password);
  }
  return packet(0x10, body);
}

std::string publish(std::string_view topic, std::string_view payload, int qos, bool retain,
                    std::uint16_t id) {
  std::string body;
  str(body, topic);
  if (qos > 0) u16(body, id);
  body.append(payload);
  return packet(static_cast<std::uint8_t>(0x30 | (qos > 0 ? 0x02 : 0) | (retain ? 0x01 : 0)), body);
}

std::string puback(std::uint16_t id) {
  std::string body;
  u16(body, id);
  return packet(0x40, body);
}

std::string subscribe(std::uint16_t id, const std::vector<std::string>& filters) {
  std::string body;
  u16(body, id);
  for (const auto& f : filters) {
    str(body, f);
    body += static_cast<char>(1);
  }
  return packet(0x82, body);
}

std::string pingreq() { return std::string("\xC0\x00", 2); }
std::string disconnect() { return std::string("\xE0\x00", 2); }

Result<std::vector<Packet>> Decoder::feed(std::string& b) {
  std::vector<Packet> out;
  for (;;) {
    if (b.size() < 2) break;
    std::size_t len = 0;
    std::size_t at = 1;
    std::size_t mult = 1;
    bool complete = false;
    for (int i = 0; i < 4; ++i, ++at) {
      if (at >= b.size()) break;
      const auto c = static_cast<unsigned char>(b[at]);
      len += (c & 0x7FU) * mult;
      mult *= 128;
      if ((c & 0x80U) == 0) {
        complete = true;
        ++at;
        break;
      }
      if (i == 3) return Error{ErrorCode::kParse, "remaining length too long"};
    }
    if (!complete) break;
    if (len > kMaxPacket) return Error{ErrorCode::kOutOfRange, "packet too large"};
    if (b.size() < at + len) break;
    const std::string_view body(b.data() + at, len);
    const auto first = static_cast<unsigned char>(b[0]);
    Packet p;
    p.type = static_cast<Type>(first >> 4);
    p.flags = static_cast<std::uint8_t>(first & 0x0F);
    switch (p.type) {
      case Type::kConnack:
        if (len != 2) return Error{ErrorCode::kParse, "bad CONNACK"};
        p.return_code = static_cast<std::uint8_t>(body[1]);
        break;
      case Type::kPublish: {
        p.qos = (p.flags >> 1) & 0x03;
        p.retain = (p.flags & 0x01) != 0;
        if (p.qos > 1 || len < 2) return Error{ErrorCode::kParse, "bad PUBLISH"};
        const std::size_t tl = read16(body, 0);
        std::size_t pos = 2 + tl;
        if (pos > len || (p.qos > 0 && pos + 2 > len)) return Error{ErrorCode::kParse, "bad PUBLISH"};
        p.topic = std::string(body.substr(2, tl));
        if (p.qos > 0) {
          p.id = read16(body, pos);
          pos += 2;
        }
        p.payload = std::string(body.substr(pos));
        break;
      }
      case Type::kPuback:
      case Type::kSuback:
        if (len < 2) return Error{ErrorCode::kParse, "bad acknowledgement"};
        p.id = read16(body, 0);
        if (p.type == Type::kSuback && len >= 3) p.return_code = static_cast<std::uint8_t>(body[2]);
        break;
      case Type::kPingresp:
        break;
      default:
        return Error{ErrorCode::kParse, "a broker does not send this"};
    }
    b.erase(0, at + len);
    out.push_back(std::move(p));
  }
  return out;
}

bool matches(std::string_view filter, std::string_view topic) noexcept {
  std::size_t f = 0;
  std::size_t t = 0;
  for (;;) {
    const std::size_t fe = filter.find('/', f);
    const std::size_t te = topic.find('/', t);
    const auto fl = filter.substr(f, fe == std::string_view::npos ? std::string_view::npos : fe - f);
    const auto tl = topic.substr(t, te == std::string_view::npos ? std::string_view::npos : te - t);
    if (fl == "#") return true;
    if (fl != "+" && fl != tl) return false;
    if (fe == std::string_view::npos || te == std::string_view::npos) return fe == te;
    f = fe + 1;
    t = te + 1;
  }
}

}  // namespace huysync::backends::mqtt
