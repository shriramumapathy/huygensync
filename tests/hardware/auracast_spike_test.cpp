// The Auracast spike (P28), for the owner to run: does this computer support LE Audio broadcast? It only
// reads (one ISO socket opened and closed, properties on the system bus). Run with
//   ctest --preset debug -L hardware -R auracast --output-on-failure -V
// and send the "auracast:" lines. It fails when something stops it, saying what.
#include <catch2/catch_test_macros.hpp>

#include "bluez/auracast_probe.hpp"

using namespace huysync::backends::bluez;

TEST_CASE("auracast_spike_this_computer_can_broadcast_le_audio", "[hardware][auracast]") {
  const auto f = probe();
  const auto v = verdict(f);
  WARN("auracast: adapter " << (f.adapter.empty() ? "none" : f.adapter) << ", ISO sockets " << f.iso_socket
                            << ", ISO feature " << f.iso_feature << ", broadcast source "
                            << f.broadcast_source << ", BlueALSA " << f.bluealsa);
  for (const auto& m : v.missing) WARN("auracast: missing: " << m);
  if (!v.note.empty()) WARN("auracast: note: " << v.note);
  REQUIRE(v.go);
}
