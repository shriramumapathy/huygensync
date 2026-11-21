#include "auracast_probe.hpp"

#include <algorithm>
#include <cstdlib>

#include <sys/socket.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

namespace huysync::backends::bluez {
namespace {

constexpr int kAfBluetooth = 31;  // AF_BLUETOOTH
constexpr int kBtProtoIso = 8;    // BTPROTO_ISO
constexpr const char* kIsoFeature = "6fbaf188-05e0-496a-9885-d6ddfdb4e03e";
constexpr const char* kBroadcastAnnouncement = "00001852-0000-1000-8000-00805f9b34fb";

std::vector<std::string> strv(sd_bus* bus, const std::string& path, const char* iface, const char* prop) {
  std::vector<std::string> out;
  sd_bus_error err = {};
  char** list = nullptr;
  if (sd_bus_get_property_strv(bus, "org.bluez", path.c_str(), iface, prop, &err, &list) >= 0 && list) {
    for (char** p = list; *p; ++p) {
      out.emplace_back(*p);
      std::free(*p);  // NOLINT: sd-bus hands over malloc'd strings
    }
    std::free(static_cast<void*>(list));  // NOLINT
  }
  sd_bus_error_free(&err);
  return out;
}

bool has(const std::vector<std::string>& v, const char* s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}

}  // namespace

AuracastVerdict verdict(const AuracastFacts& f) {
  AuracastVerdict v;
  if (f.adapter.empty()) v.missing.emplace_back("no Bluetooth adapter found through BlueZ");
  if (!f.iso_socket)
    v.missing.emplace_back(
        "the kernel offers no Bluetooth ISO sockets (LE Audio needs Linux 6.0 or later with ISO)");
  if (!f.iso_feature)
    v.missing.emplace_back("BlueZ runs without its ISO experimental feature (start bluetoothd with -E)");
  if (!f.broadcast_source)
    v.missing.emplace_back(
        "BlueZ offers no broadcast source on this adapter (needs BlueZ 5.66 or later, and an LE Audio "
        "adapter)");
  v.go = v.missing.empty();
  if (f.bluealsa) v.note = "BlueALSA also holds Bluetooth audio: broadcasting next to it is untried";
  return v;
}

AuracastFacts probe() {
  AuracastFacts f;
  if (const int s = ::socket(kAfBluetooth, SOCK_SEQPACKET | SOCK_CLOEXEC, kBtProtoIso); s >= 0) {
    f.iso_socket = true;
    ::close(s);
  }
  sd_bus* bus = nullptr;
  if (sd_bus_open_system(&bus) < 0) return f;
  (void)sd_bus_set_method_call_timeout(bus, 500'000);
  for (int i = 0; i < 4 && f.adapter.empty(); ++i) {
    const std::string path = "/org/bluez/hci" + std::to_string(i);
    sd_bus_error err = {};
    char* address = nullptr;
    const bool there = sd_bus_get_property_string(bus, "org.bluez", path.c_str(), "org.bluez.Adapter1",
                                                  "Address", &err, &address) >= 0;
    std::free(address);  // NOLINT
    sd_bus_error_free(&err);
    if (!there) continue;
    f.adapter = path;
    f.iso_feature = has(strv(bus, path, "org.bluez.Adapter1", "ExperimentalFeatures"), kIsoFeature);
    f.broadcast_source = has(strv(bus, path, "org.bluez.Media1", "SupportedUUIDs"), kBroadcastAnnouncement);
  }
  int owned = 0;
  sd_bus_error err = {};
  sd_bus_message* reply = nullptr;
  if (sd_bus_call_method(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                         "NameHasOwner", &err, &reply, "s", "org.bluealsa") >= 0 &&
      sd_bus_message_read(reply, "b", &owned) >= 0)
    f.bluealsa = owned != 0;
  sd_bus_message_unref(reply);
  sd_bus_error_free(&err);
  sd_bus_flush_close_unref(bus);
  return f;
}

}  // namespace huysync::backends::bluez
