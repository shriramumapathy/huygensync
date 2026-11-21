// The Auracast spike (P28): can this computer broadcast LE Audio at all, before any of it is built? Read
// only: it opens and closes one ISO socket and reads properties on the system bus; it starts, stops and
// changes nothing.
//   - the kernel offers Bluetooth ISO sockets (what LE Audio streams travel on);
//   - BlueZ runs with its ISO experimental feature on (bluetoothd -E, or Experimental = true);
//   - BlueZ offers a broadcast source (the Broadcast Audio Announcement service, 0x1852) on the adapter;
//   - whether BlueALSA holds the Bluetooth audio too (it would then have to share the adapter).
// verdict() is pure; probe() talks to the system. Thread-safety: either, from one thread.
#pragma once

#include <string>
#include <vector>

namespace huysync::backends::bluez {

struct AuracastFacts {
  bool iso_socket = false;
  bool iso_feature = false;
  bool broadcast_source = false;
  bool bluealsa = false;
  std::string adapter;  // the adapter looked at, e.g. /org/bluez/hci0; empty when none
};

struct AuracastVerdict {
  bool go = false;
  std::vector<std::string> missing;  // what stops it, in the owner's words
  std::string note;                  // anything worth knowing that does not stop it
};

AuracastVerdict verdict(const AuracastFacts& f);
AuracastFacts probe();

}  // namespace huysync::backends::bluez
