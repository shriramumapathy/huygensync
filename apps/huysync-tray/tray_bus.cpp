#include "tray_bus.hpp"

#include <cmath>

#include <systemd/sd-bus.h>
#include <unistd.h>

#include "tray_icon.hpp"

namespace huysync::tray {
namespace {

constexpr const char* kMprisName = "org.mpris.MediaPlayer2.huysync";
constexpr const char* kMprisPath = "/org/mpris/MediaPlayer2";
constexpr const char* kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr const char* kItemPath = "/StatusNotifierItem";
constexpr const char* kItemIface = "org.kde.StatusNotifierItem";
constexpr const char* kMenuPath = "/MenuBar";
constexpr const char* kMenuIface = "com.canonical.dbusmenu";
constexpr const char* kWatcher = "org.kde.StatusNotifierWatcher";

struct BusUnref {
  void operator()(sd_bus* b) const noexcept { sd_bus_flush_close_unref(b); }
};
struct SlotUnref {
  void operator()(sd_bus_slot* s) const noexcept { sd_bus_slot_unref(s); }
};

class SdTrayBus final : public TrayBus {
 public:
  SdTrayBus(sd_bus* bus, TrayModel& model) : bus_(bus), model_(model) {}

  Status start() {
    sd_bus_slot* s = nullptr;
    const auto add = [&](const char* path, const char* iface, const sd_bus_vtable* vt) {
      if (sd_bus_add_object_vtable(bus_.get(), &s, path, iface, vt, this) < 0) return false;
      slots_.emplace_back(s);
      return true;
    };
    if (!add(kMprisPath, "org.mpris.MediaPlayer2", kRootVtable) || !add(kMprisPath, kPlayer, kPlayerVtable) ||
        !add(kItemPath, kItemIface, kItemVtable) || !add(kMenuPath, kMenuIface, kMenuVtable))
      return Error{ErrorCode::kUnavailable, "cannot put the tray's objects on the session bus"};
    if (sd_bus_request_name(bus_.get(), kMprisName, 0) < 0)
      return Error{ErrorCode::kAlreadyExists, "another huysync-tray is running"};
    item_name_ = "org.kde.StatusNotifierItem-" + std::to_string(::getpid()) + "-1";
    (void)sd_bus_request_name(bus_.get(), item_name_.c_str(), 0);
    // The tray host may start after us, or restart: register again whenever its watcher appears.
    if (sd_bus_match_signal(bus_.get(), &s, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                            "org.freedesktop.DBus", "NameOwnerChanged", &SdTrayBus::on_owner, this) >= 0)
      slots_.emplace_back(s);
    register_item();
    return ok_status();
  }

  void wait(Duration timeout) override {
    while (sd_bus_process(bus_.get(), nullptr) > 0) {
    }
    (void)sd_bus_wait(
        bus_.get(),
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(timeout).count()));
    while (sd_bus_process(bus_.get(), nullptr) > 0) {
    }
  }

  void changed() override {
    (void)sd_bus_emit_properties_changed(bus_.get(), kMprisPath, kPlayer, "PlaybackStatus", "Metadata",
                                         "Volume", "CanPlay", "CanPause", "CanGoNext", "CanGoPrevious",
                                         nullptr);
    (void)sd_bus_emit_signal(bus_.get(), kItemPath, kItemIface, "NewToolTip", "");
    if (const SyncLevel level = sync_level(model_.sync(), model_.connected()); level != shown_level_) {
      shown_level_ = level;
      (void)sd_bus_emit_signal(bus_.get(), kItemPath, kItemIface, "NewIcon", "");
    }
    (void)sd_bus_emit_signal(bus_.get(), kItemPath, kItemIface, "NewStatus", "s",
                             model_.connected() ? "Active" : "Passive");
    ++revision_;
    (void)sd_bus_emit_signal(bus_.get(), kMenuPath, kMenuIface, "LayoutUpdated", "ui", revision_, 0);
  }

  void open_uri(const std::string& uri) override {
    (void)sd_bus_call_method_async(bus_.get(), nullptr, "org.freedesktop.portal.Desktop",
                                   "/org/freedesktop/portal/desktop", "org.freedesktop.portal.OpenURI",
                                   "OpenURI", nullptr, nullptr, "ssa{sv}", "", uri.c_str(), 0);
  }

 private:
  static SdTrayBus& self(void* u) { return *static_cast<SdTrayBus*>(u); }

  void push(const std::optional<Request>& r) {
    if (r) requests.push_back(*r);
  }

  void register_item() {
    (void)sd_bus_call_method_async(bus_.get(), nullptr, kWatcher, "/StatusNotifierWatcher", kWatcher,
                                   "RegisterStatusNotifierItem", nullptr, nullptr, "s", item_name_.c_str());
  }

  static int on_owner(sd_bus_message* m, void* u, sd_bus_error*) {
    const char* name = nullptr;
    const char* from = nullptr;
    const char* to = nullptr;
    if (sd_bus_message_read(m, "sss", &name, &from, &to) >= 0 && name && to &&
        std::string_view(name) == kWatcher && *to != '\0')
      self(u).register_item();
    return 0;
  }

  // ---- org.mpris.MediaPlayer2 ----
  static int raise(sd_bus_message* m, void* u, sd_bus_error*) {
    self(u).open_requested = true;
    return sd_bus_reply_method_return(m, "");
  }
  static int quit(sd_bus_message* m, void* u, sd_bus_error*) {
    self(u).quit_requested = true;
    return sd_bus_reply_method_return(m, "");
  }
  static int prop_bool(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply,
                       void* u, sd_bus_error*) {
    const std::string_view p(property);
    const auto& m = self(u).model_;
    int v = 0;
    if (p == "CanRaise" || p == "CanQuit" || p == "CanControl") v = 1;
    if (p == "CanPlay" || p == "CanPause") v = m.connected() ? 1 : 0;
    if (p == "CanGoNext" || p == "CanGoPrevious") v = m.connected() ? 1 : 0;
    return sd_bus_message_append(reply, "b", v);
  }
  static int prop_string(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply,
                         void* u, sd_bus_error*) {
    const std::string_view p(property);
    auto& b = self(u);
    if (p == "Identity") return sd_bus_message_append(reply, "s", "HuygenSync");
    if (p == "DesktopEntry") return sd_bus_message_append(reply, "s", "huysync");
    if (p == "PlaybackStatus") return sd_bus_message_append(reply, "s", b.model_.playback_status().c_str());
    if (p == "LoopStatus") return sd_bus_message_append(reply, "s", "None");
    return sd_bus_message_append(reply, "s", "");
  }
  static int prop_empty_strings(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*,
                                sd_bus_error*) {
    return sd_bus_message_append(reply, "as", 0);
  }
  static int prop_double(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply,
                         void* u, sd_bus_error*) {
    const double v = std::string_view(property) == "Volume" ? self(u).model_.volume() : 1.0;
    return sd_bus_message_append(reply, "d", v);
  }
  static int prop_position(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*,
                           sd_bus_error*) {
    return sd_bus_message_append(reply, "x", static_cast<std::int64_t>(0));
  }
  static int set_volume(sd_bus*, const char*, const char*, const char*, sd_bus_message* value, void* u,
                        sd_bus_error*) {
    double v = 0.0;
    const int r = sd_bus_message_read(value, "d", &v);
    if (r < 0) return r;
    self(u).push(self(u).model_.set_volume(v));
    return 1;
  }
  static int prop_metadata(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* u,
                           sd_bus_error*) {
    const std::string title = self(u).model_.title();
    int r = sd_bus_message_open_container(reply, 'a', "{sv}");
    if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "mpris:trackid", "o", "/org/huysync/group");
    if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "xesam:title", "s", title.c_str());
    if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "xesam:artist", "as", 1, "HuygenSync");
    if (r >= 0) r = sd_bus_message_close_container(reply);
    return r;
  }
  static int player(sd_bus_message* m, void* u, sd_bus_error*) {
    auto& b = self(u);
    const std::string_view what(sd_bus_message_get_member(m));
    if (what == "PlayPause") b.push(b.model_.play_pause());
    if (what == "Play") b.push(b.model_.play());
    if (what == "Pause" || what == "Stop") b.push(b.model_.pause());
    if (what == "Next") b.push(b.model_.next_scene(1));
    if (what == "Previous") b.push(b.model_.next_scene(-1));
    return sd_bus_reply_method_return(m, "");
  }
  static int ignore(sd_bus_message* m, void*, sd_bus_error*) { return sd_bus_reply_method_return(m, ""); }

  // ---- org.kde.StatusNotifierItem ----
  static int item_string(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply,
                         void* u, sd_bus_error*) {
    const std::string_view p(property);
    auto& m = self(u).model_;
    if (p == "Category") return sd_bus_message_append(reply, "s", "Hardware");
    if (p == "Id") return sd_bus_message_append(reply, "s", "huysync");
    if (p == "Title") return sd_bus_message_append(reply, "s", "HuygenSync");
    if (p == "Status") return sd_bus_message_append(reply, "s", m.connected() ? "Active" : "Passive");
    // No theme icon: hosts then draw IconPixmap, the mark in the colour of the sync level.
    if (p == "IconName") return sd_bus_message_append(reply, "s", "");
    return sd_bus_message_append(reply, "s", "");
  }
  static int item_tooltip(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* u,
                          sd_bus_error*) {
    const std::string tip = self(u).model_.tooltip();
    return sd_bus_message_append(reply, "(sa(iiay)ss)", "", 0, "HuygenSync", tip.c_str());
  }
  static int item_pixmap(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* u,
                         sd_bus_error*) {
    const auto& m = self(u).model_;
    const SyncLevel level = sync_level(m.sync(), m.connected());
    int r = sd_bus_message_open_container(reply, 'a', "(iiay)");
    for (const int size : {22, 32, 48}) {
      if (r < 0) return r;
      const auto argb = icon_argb(size, level);
      r = sd_bus_message_open_container(reply, 'r', "iiay");
      if (r >= 0) r = sd_bus_message_append(reply, "ii", size, size);
      if (r >= 0) r = sd_bus_message_append_array(reply, 'y', argb.data(), argb.size());
      if (r >= 0) r = sd_bus_message_close_container(reply);
    }
    if (r < 0) return r;
    return sd_bus_message_close_container(reply);
  }
  static int item_menu(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*,
                       sd_bus_error*) {
    return sd_bus_message_append(reply, "o", kMenuPath);
  }
  static int item_false(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*,
                        sd_bus_error*) {
    return sd_bus_message_append(reply, "b", 0);
  }
  static int item_activate(sd_bus_message* m, void* u, sd_bus_error*) {
    self(u).open_requested = true;
    return sd_bus_reply_method_return(m, "");
  }
  static int item_scroll(sd_bus_message* m, void* u, sd_bus_error*) {
    int delta = 0;
    const char* orientation = nullptr;
    if (sd_bus_message_read(m, "is", &delta, &orientation) >= 0 && orientation &&
        std::string_view(orientation) == "vertical")
      self(u).push(self(u).model_.scroll(delta > 0 ? 1 : delta < 0 ? -1 : 0));
    return sd_bus_reply_method_return(m, "");
  }

  // ---- com.canonical.dbusmenu: a flat menu under the root (id 0) ----
  static int append_item_props(sd_bus_message* reply, const MenuItem& it) {
    int r = sd_bus_message_open_container(reply, 'a', "{sv}");
    if (it.label.empty()) {
      if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "type", "s", "separator");
    } else {
      if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "label", "s", it.label.c_str());
      if (r >= 0) r = sd_bus_message_append(reply, "{sv}", "enabled", "b", it.enabled ? 1 : 0);
      if (it.toggle && r >= 0) r = sd_bus_message_append(reply, "{sv}", "toggle-type", "s", "checkmark");
      if (it.toggle && r >= 0) r = sd_bus_message_append(reply, "{sv}", "toggle-state", "i", it.on ? 1 : 0);
    }
    if (r >= 0) r = sd_bus_message_close_container(reply);
    return r;
  }
  static int get_layout(sd_bus_message* m, void* u, sd_bus_error*) {
    auto& b = self(u);
    sd_bus_message* reply = nullptr;
    int r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) return r;
    r = sd_bus_message_append(reply, "u", b.revision_);
    if (r >= 0) r = sd_bus_message_open_container(reply, 'r', "ia{sv}av");
    if (r >= 0) r = sd_bus_message_append(reply, "i", 0);
    if (r >= 0) r = sd_bus_message_append(reply, "a{sv}", 1, "children-display", "s", "submenu");
    if (r >= 0) r = sd_bus_message_open_container(reply, 'a', "v");
    for (const auto& it : b.model_.menu()) {
      if (r >= 0) r = sd_bus_message_open_container(reply, 'v', "(ia{sv}av)");
      if (r >= 0) r = sd_bus_message_open_container(reply, 'r', "ia{sv}av");
      if (r >= 0) r = sd_bus_message_append(reply, "i", it.id);
      if (r >= 0) r = append_item_props(reply, it);
      if (r >= 0) r = sd_bus_message_append(reply, "av", 0);
      if (r >= 0) r = sd_bus_message_close_container(reply);
      if (r >= 0) r = sd_bus_message_close_container(reply);
    }
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_send(nullptr, reply, nullptr);
    sd_bus_message_unref(reply);
    return r;
  }
  static int get_group_properties(sd_bus_message* m, void* u, sd_bus_error*) {
    auto& b = self(u);
    sd_bus_message* reply = nullptr;
    int r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) return r;
    r = sd_bus_message_open_container(reply, 'a', "(ia{sv})");
    for (const auto& it : b.model_.menu()) {
      if (r >= 0) r = sd_bus_message_open_container(reply, 'r', "ia{sv}");
      if (r >= 0) r = sd_bus_message_append(reply, "i", it.id);
      if (r >= 0) r = append_item_props(reply, it);
      if (r >= 0) r = sd_bus_message_close_container(reply);
    }
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_send(nullptr, reply, nullptr);
    sd_bus_message_unref(reply);
    return r;
  }
  static int menu_event(sd_bus_message* m, void* u, sd_bus_error*) {
    int id = 0;
    const char* event = nullptr;
    if (sd_bus_message_read(m, "is", &id, &event) >= 0 && event && std::string_view(event) == "clicked") {
      auto& b = self(u);
      const auto [req, local] = b.model_.activate(id);
      b.push(req);
      if (local == Local::kOpen) b.open_requested = true;
      if (local == Local::kQuit) b.quit_requested = true;
    }
    return sd_bus_reply_method_return(m, "");
  }
  static int about_to_show(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m, "b", 0);
  }
  static int menu_u(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*,
                    sd_bus_error*) {
    return sd_bus_message_append(reply, "u", 3U);
  }
  static int menu_s(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply, void*,
                    sd_bus_error*) {
    return sd_bus_message_append(reply, "s",
                                 std::string_view(property) == "TextDirection" ? "ltr" : "normal");
  }

  static constexpr auto kRo = SD_BUS_VTABLE_PROPERTY_CONST;
  static constexpr auto kChange = SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE;
  static constexpr auto kUnpriv = SD_BUS_VTABLE_UNPRIVILEGED;

  static constexpr sd_bus_vtable kRootVtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD("Raise", "", "", raise, kUnpriv),
      SD_BUS_METHOD("Quit", "", "", quit, kUnpriv),
      SD_BUS_PROPERTY("CanQuit", "b", prop_bool, 0, kRo),
      SD_BUS_PROPERTY("CanRaise", "b", prop_bool, 0, kRo),
      SD_BUS_PROPERTY("HasTrackList", "b", prop_bool, 0, kRo),
      SD_BUS_PROPERTY("Identity", "s", prop_string, 0, kRo),
      SD_BUS_PROPERTY("DesktopEntry", "s", prop_string, 0, kRo),
      SD_BUS_PROPERTY("SupportedUriSchemes", "as", prop_empty_strings, 0, kRo),
      SD_BUS_PROPERTY("SupportedMimeTypes", "as", prop_empty_strings, 0, kRo),
      SD_BUS_VTABLE_END};

  static constexpr sd_bus_vtable kPlayerVtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD("Next", "", "", player, kUnpriv),
      SD_BUS_METHOD("Previous", "", "", player, kUnpriv),
      SD_BUS_METHOD("Pause", "", "", player, kUnpriv),
      SD_BUS_METHOD("PlayPause", "", "", player, kUnpriv),
      SD_BUS_METHOD("Stop", "", "", player, kUnpriv),
      SD_BUS_METHOD("Play", "", "", player, kUnpriv),
      SD_BUS_METHOD("Seek", "x", "", ignore, kUnpriv),
      SD_BUS_METHOD("SetPosition", "ox", "", ignore, kUnpriv),
      SD_BUS_METHOD("OpenUri", "s", "", ignore, kUnpriv),
      SD_BUS_PROPERTY("PlaybackStatus", "s", prop_string, 0, kChange),
      SD_BUS_PROPERTY("Rate", "d", prop_double, 0, kRo),
      SD_BUS_PROPERTY("MinimumRate", "d", prop_double, 0, kRo),
      SD_BUS_PROPERTY("MaximumRate", "d", prop_double, 0, kRo),
      SD_BUS_PROPERTY("Metadata", "a{sv}", prop_metadata, 0, kChange),
      SD_BUS_WRITABLE_PROPERTY("Volume", "d", prop_double, set_volume, 0, kChange),
      SD_BUS_PROPERTY("Position", "x", prop_position, 0, 0),
      SD_BUS_PROPERTY("CanGoNext", "b", prop_bool, 0, kChange),
      SD_BUS_PROPERTY("CanGoPrevious", "b", prop_bool, 0, kChange),
      SD_BUS_PROPERTY("CanPlay", "b", prop_bool, 0, kChange),
      SD_BUS_PROPERTY("CanPause", "b", prop_bool, 0, kChange),
      SD_BUS_PROPERTY("CanSeek", "b", item_false, 0, kRo),
      SD_BUS_PROPERTY("CanControl", "b", prop_bool, 0, kRo),
      SD_BUS_VTABLE_END};

  static constexpr sd_bus_vtable kItemVtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD("Activate", "ii", "", item_activate, kUnpriv),
      SD_BUS_METHOD("SecondaryActivate", "ii", "", ignore, kUnpriv),
      SD_BUS_METHOD("ContextMenu", "ii", "", ignore, kUnpriv),
      SD_BUS_METHOD("Scroll", "is", "", item_scroll, kUnpriv),
      SD_BUS_PROPERTY("Category", "s", item_string, 0, kRo),
      SD_BUS_PROPERTY("Id", "s", item_string, 0, kRo),
      SD_BUS_PROPERTY("Title", "s", item_string, 0, kRo),
      SD_BUS_PROPERTY("Status", "s", item_string, 0, 0),
      SD_BUS_PROPERTY("IconName", "s", item_string, 0, kRo),
      SD_BUS_PROPERTY("IconPixmap", "a(iiay)", item_pixmap, 0, 0),
      SD_BUS_PROPERTY("ToolTip", "(sa(iiay)ss)", item_tooltip, 0, 0),
      SD_BUS_PROPERTY("Menu", "o", item_menu, 0, kRo),
      SD_BUS_PROPERTY("ItemIsMenu", "b", item_false, 0, kRo),
      SD_BUS_SIGNAL("NewToolTip", "", 0),
      SD_BUS_SIGNAL("NewIcon", "", 0),
      SD_BUS_SIGNAL("NewStatus", "s", 0),
      SD_BUS_VTABLE_END};

  static constexpr sd_bus_vtable kMenuVtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", get_layout, kUnpriv),
      SD_BUS_METHOD("GetGroupProperties", "aias", "a(ia{sv})", get_group_properties, kUnpriv),
      SD_BUS_METHOD("Event", "isvu", "", menu_event, kUnpriv),
      SD_BUS_METHOD("AboutToShow", "i", "b", about_to_show, kUnpriv),
      SD_BUS_PROPERTY("Version", "u", menu_u, 0, kRo),
      SD_BUS_PROPERTY("TextDirection", "s", menu_s, 0, kRo),
      SD_BUS_PROPERTY("Status", "s", menu_s, 0, kRo),
      SD_BUS_SIGNAL("LayoutUpdated", "ui", 0),
      SD_BUS_VTABLE_END};

  std::unique_ptr<sd_bus, BusUnref> bus_;
  TrayModel& model_;
  std::vector<std::unique_ptr<sd_bus_slot, SlotUnref>> slots_;
  std::string item_name_;
  std::uint32_t revision_ = 1;
  SyncLevel shown_level_ = SyncLevel::kIdle;  // what the last NewIcon announced
};

}  // namespace

Result<std::unique_ptr<TrayBus>> TrayBus::open(TrayModel& model) {
  sd_bus* bus = nullptr;
  if (sd_bus_open_user(&bus) < 0) return Error{ErrorCode::kUnavailable, "no session bus"};
  auto t = std::make_unique<SdTrayBus>(bus, model);
  if (auto s = t->start(); !s) return s.error();
  return std::unique_ptr<TrayBus>(std::move(t));
}

}  // namespace huysync::tray
