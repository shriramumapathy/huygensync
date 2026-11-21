// huysync-tray on the session bus: MPRIS2 (org.mpris.MediaPlayer2.huysync), so the desktop's own media
// controls and media keys work the group; a StatusNotifierItem with a dbusmenu, so it has a tray icon and a
// menu where the desktop shows them (KDE does; GNOME needs its AppIndicator extension); and opening the web
// UI through the desktop portal (no program is started from here).
// Everything the user does becomes a request on a queue; the tray's loop sends them to the daemon.
// Thread-safety: none; one thread owns it and calls wait() in its loop. Not real-time safe.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

#include "tray_model.hpp"

namespace huysync::tray {

class TrayBus {
 public:
  // Connects to the session bus and puts the objects on it. kUnavailable without a session bus.
  static Result<std::unique_ptr<TrayBus>> open(TrayModel& model);
  virtual ~TrayBus() = default;

  // Handles what the bus has, waiting up to `timeout` for more.
  virtual void wait(Duration timeout) = 0;
  // The model changed: the desktop is told (properties, tooltip, menu).
  virtual void changed() = 0;
  // Asks the desktop to open `uri` (org.freedesktop.portal.OpenURI).
  virtual void open_uri(const std::string& uri) = 0;

  std::deque<Request> requests;  // to send to the daemon, in order
  bool open_requested = false;   // "Open HuygenSync" or the icon was clicked
  bool quit_requested = false;
};

}  // namespace huysync::tray
