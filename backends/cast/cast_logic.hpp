// The bytes of Google Cast, testable without a network: CASTV2's CastMessage (six protobuf fields, encoded
// by hand: varints and length-delimited strings) in its 4-byte big-endian frame, the mDNS question that
// finds receivers (_googlecast._tcp.local) and the reading of their answers (PTR, SRV, TXT, A; name
// compression followed at most 16 times). Everything from the network is size-capped.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace huysync::backends::cast {

inline constexpr std::size_t kMaxMessage = 64 * 1024;

struct CastMessage {
  std::string source;
  std::string destination;
  std::string ns;       // "urn:x-cast:com.google.cast.media", ...
  std::string payload;  // JSON text
};

// The frame on the wire: length, then the message.
std::string encode_frame(const CastMessage& m);
// A message from its bytes (without the length); nullopt when malformed or binary.
std::optional<CastMessage> decode_message(std::string_view bytes);
// The length a frame announces in its first 4 bytes.
std::uint32_t frame_length(std::string_view four);

// The mDNS question for Cast receivers (legacy unicast: answered to the asking port).
std::string mdns_query();

struct Receiver {
  std::string instance;  // the service instance name
  std::string name;      // TXT fn: what the TV calls itself
  std::string id;        // TXT id
  std::string ip;        // dotted IPv4
  int port = 8009;
};
// Receivers announced in one mDNS answer (only those with an address).
std::vector<Receiver> parse_mdns(std::string_view packet);

}  // namespace huysync::backends::cast
