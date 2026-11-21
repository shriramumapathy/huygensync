// MQTT 3.1.1, the part HuygenSync needs to talk to Home Assistant through a broker (P27): CONNECT with a
// will, CONNACK, PUBLISH at QoS 0 and 1 both ways, PUBACK, SUBSCRIBE, SUBACK, PINGREQ, PINGRESP and
// DISCONNECT. Encoding builds whole packets; Decoder takes bytes as they arrive and hands out whole packets,
// refusing anything malformed or larger than kMaxPacket (the connection is then dropped).
// Thread-safety: pure functions; a Decoder belongs to one connection.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::backends::mqtt {

inline constexpr std::size_t kMaxPacket = 256 * 1024;

enum class Type : std::uint8_t {
  kConnect = 1,
  kConnack = 2,
  kPublish = 3,
  kPuback = 4,
  kSubscribe = 8,
  kSuback = 9,
  kPingreq = 12,
  kPingresp = 13,
  kDisconnect = 14
};

struct Will {
  std::string topic;
  std::string payload;
  bool retain = true;
};

struct ConnectOptions {
  std::string client_id;
  std::uint16_t keepalive_s = 30;
  std::optional<Will> will;
  std::string user;      // empty: none
  std::string password;  // only with a user
};

std::string connect(const ConnectOptions& o);
std::string publish(std::string_view topic, std::string_view payload, int qos, bool retain,
                    std::uint16_t id = 0);
std::string puback(std::uint16_t id);
std::string subscribe(std::uint16_t id, const std::vector<std::string>& filters);  // each at QoS 1
std::string pingreq();
std::string disconnect();

struct Packet {
  Type type = Type::kPingresp;
  std::uint8_t flags = 0;  // the low nibble of the first byte
  // CONNACK: return code; PUBLISH: topic, payload, qos, retain, id; PUBACK and SUBACK: id.
  std::uint8_t return_code = 0;
  std::string topic;
  std::string payload;
  int qos = 0;
  bool retain = false;
  std::uint16_t id = 0;
};

class Decoder {
 public:
  // Consumes what it can from `bytes` (erasing it) and returns the whole packets; an error means drop the
  // connection.
  Result<std::vector<Packet>> feed(std::string& bytes);
};

// Does `topic` match the subscription `filter` (with + and #)?
bool matches(std::string_view filter, std::string_view topic) noexcept;

}  // namespace huysync::backends::mqtt
