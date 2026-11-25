// The desktop's file chooser through xdg-desktop-portal (org.freedesktop.portal.FileChooser) on the
// session bus: the dialog the desktop's own apps use, opened on this computer's screen. One dialog at a
// time; a second pick while one is open is refused.
// Thread-safety: pick() from any thread; the dialog is waited for on this object's own thread, which the
// destructor stops and joins (a pick still open is then dropped without an answer).
#pragma once

#include <memory>

#include "huysync/api/services.hpp"

namespace huysync::backends::portal {

std::unique_ptr<api::FilePicker> make_file_chooser();

}  // namespace huysync::backends::portal
