#include "cast/cast_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync::backends::cast;

TEST_CASE("CastMessage frames round-trip and junk is refused", "[cast][watch]") {
  const CastMessage m{"sender-0", "receiver-0", "urn:x-cast:com.google.cast.receiver",
                      R"({"type":"LAUNCH"})"};
  const std::string f = encode_frame(m);
  REQUIRE(frame_length(f) == f.size() - 4);
  // The known bytes: protocol_version 0, then the strings, payload_type 0, payload.
  REQUIRE(f.substr(4, 4) == std::string("\x08\x00\x12\x08", 4));
  const auto back = decode_message(std::string_view(f).substr(4));
  REQUIRE(back.has_value());
  REQUIRE(back->source == "sender-0");
  REQUIRE(back->destination == "receiver-0");
  REQUIRE(back->ns == m.ns);
  REQUIRE(back->payload == m.payload);
  REQUIRE_FALSE(decode_message(std::string_view(f).substr(4, 10)));       // cut short
  REQUIRE_FALSE(decode_message(std::string("\x28\x01\x22\x01x", 5)));     // a binary payload
  REQUIRE_FALSE(decode_message(std::string("\x0d\x00\x00\x00\x00", 5)));  // a wire type it never uses
  REQUIRE_FALSE(decode_message(std::string(kMaxMessage + 1, '\x08')));
}

namespace {
std::string name(std::initializer_list<std::string_view> labels) {
  std::string s;
  for (auto l : labels) {
    s.push_back(static_cast<char>(l.size()));
    s.append(l);
  }
  s.push_back(0);
  return s;
}
std::string rr(const std::string& owner, std::uint16_t type, const std::string& data) {
  std::string s = owner;
  s.push_back(static_cast<char>(type >> 8));
  s.push_back(static_cast<char>(type));
  s.append(std::string("\x00\x01\x00\x00\x00\x78", 6));
  s.push_back(static_cast<char>(data.size() >> 8));
  s.push_back(static_cast<char>(data.size()));
  return s + data;
}
}  // namespace

TEST_CASE("an mDNS answer names the receiver, its address and its port", "[cast][watch]") {
  const std::string q = mdns_query();
  REQUIRE(q.size() == 12 + 24 + 4);  // header, _googlecast._tcp.local, PTR IN
  // An answer: PTR to the instance, SRV to the host on 8009, TXT with fn and id, A with the address. The
  // instance's name after the PTR uses compression (a pointer to where it was first written).
  std::string p(12, '\0');
  p[7] = 4;  // four answers
  const std::string service = name({"_googlecast", "_tcp", "local"});
  const std::string instance = name({"Living-Room-TV-abc", "_googlecast", "_tcp", "local"});
  const std::size_t inst_at = 12 + service.size() + 10;  // where the PTR's data (the instance) begins
  p += rr(service, 12, instance);
  const std::string inst_ptr = std::string("\xC0", 1) + static_cast<char>(inst_at);
  const std::string host = name({"abc", "local"});
  p += rr(inst_ptr, 33, std::string("\x00\x00\x00\x00\x1f\x49", 6) + host);
  p += rr(inst_ptr, 16, std::string("\x0eid=deadbeef001") + "\x10" + "fn=Living Room T");
  p += rr(host, 1, std::string("\xc0\xa8\x01\x2a", 4));
  const auto found = parse_mdns(p);
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].name == "Living Room T");
  REQUIRE(found[0].id == "deadbeef001");
  REQUIRE(found[0].ip == "192.168.1.42");
  REQUIRE(found[0].port == 8009);
  // A pointer loop or a cut packet yields nothing, and nothing loops.
  std::string loop(12, '\0');
  loop[7] = 1;
  loop += std::string("\xC0\x0C", 2) + std::string(10, '\0');
  REQUIRE(parse_mdns(loop).empty());
  REQUIRE(parse_mdns(p.substr(0, p.size() - 3)).size() <= 1);
}
