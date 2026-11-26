# Each optional backend switches itself off, with a message, when its library is missing.
find_package(PkgConfig QUIET)

add_subdirectory(fake)
add_subdirectory(net)  # sockets for the network backends, on Unix and Windows
add_subdirectory(wasapi)
add_subdirectory(winrt_bt)
if(WIN32)
  add_subdirectory(winpipe)
endif()
if(UNIX)
  add_subdirectory(posix)
endif()
# The network side (W2): all of it goes through backends/net, so it builds on Linux and Windows alike
# (Windows: UNTESTED, compiled only by the windows-latest CI job).
# HTTPS for the phone remote: Mbed TLS is fetched (cmake/HuysyncDependencies.cmake), so this needs nothing
# installed; HUYSYNC_TLS=OFF leaves it out and the phone remote stays plain HTTP.
set(HUYSYNC_HAVE_TLS OFF CACHE INTERNAL "")
if(TARGET mbedtls AND NOT APPLE)
  add_subdirectory(tls)
  add_subdirectory(cast)  # Google Cast TVs for Watch (needs the TLS client)
  set(HUYSYNC_HAVE_TLS ON CACHE INTERNAL "")
endif()

add_subdirectory(webaudio)  # guest phones as speakers (P21): pure C++, no system library
add_subdirectory(mqtt)  # Home Assistant through an MQTT broker (P27): sockets through backends/net
add_subdirectory(upnp)  # DLNA TVs for Watch: sockets through backends/net

# Where huysyncd finds the web UI files by default: the source tree for a build, overridden at install.
set(HUYSYNC_WEBUI_DIR "${PROJECT_SOURCE_DIR}/apps/webui/dist" CACHE PATH "Web UI static files (the built bundle)")
# A build directory made before the bundle moved to dist/ still has the source folder cached, which serves
# a page no browser can run (a blank page): a folder without the built bundle is put right.
if(NOT EXISTS "${HUYSYNC_WEBUI_DIR}/app.js")
  message(STATUS "huysync: ${HUYSYNC_WEBUI_DIR} has no built web UI; using apps/webui/dist")
  set(HUYSYNC_WEBUI_DIR "${PROJECT_SOURCE_DIR}/apps/webui/dist" CACHE PATH "Web UI static files (the built bundle)" FORCE)
endif()
add_subdirectory(http)

option(HUYSYNC_WITH_LIBSAMPLERATE "Build the optional libsamplerate resampler adapter" ON)
set(HUYSYNC_HAVE_LIBSAMPLERATE OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_LIBSAMPLERATE)
  if(PkgConfig_FOUND)
    pkg_check_modules(SAMPLERATE QUIET IMPORTED_TARGET samplerate)
  endif()
  if(SAMPLERATE_FOUND)
    add_subdirectory(samplerate)
    set(HUYSYNC_HAVE_LIBSAMPLERATE ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: libsamplerate not found (libsamplerate0-dev); adapter disabled")
  endif()
endif()

option(HUYSYNC_WITH_ALSA "Build the ALSA backend" ON)
set(HUYSYNC_HAVE_ALSA OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_ALSA AND UNIX AND NOT APPLE)
  if(PkgConfig_FOUND)
    pkg_check_modules(ALSA QUIET IMPORTED_TARGET alsa)
  endif()
  if(ALSA_FOUND)
    add_subdirectory(alsa)
    set(HUYSYNC_HAVE_ALSA ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: ALSA headers not found (libasound2-dev); ALSA backend disabled")
  endif()
endif()

option(HUYSYNC_WITH_BLUEZ "Build the BlueZ (sd-bus) Bluetooth backend" ON)
set(HUYSYNC_HAVE_BLUEZ OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_BLUEZ AND UNIX AND NOT APPLE)
  if(PkgConfig_FOUND)
    pkg_check_modules(SYSTEMD QUIET IMPORTED_TARGET GLOBAL libsystemd)
  endif()
  if(SYSTEMD_FOUND)
    add_subdirectory(bluez)
    add_subdirectory(mpris)  # AirPlay and Spotify receivers, read from the session bus (P25)
    add_subdirectory(portal)  # the desktop's file chooser, for picking a file to play
    set(HUYSYNC_HAVE_BLUEZ ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: sd-bus headers not found (libsystemd-dev); BlueZ backend disabled")
  endif()
endif()

# Taking the audio devices from the desktop and giving them back (sd-bus, like the BlueZ backend).
set(HUYSYNC_HAVE_OWNERSHIP OFF CACHE INTERNAL "")
if(UNIX AND NOT APPLE)
  add_subdirectory(linux_ownership)  # its pure logic builds without sd-bus
  if(HUYSYNC_HAVE_BLUEZ)
    set(HUYSYNC_HAVE_OWNERSHIP ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: sd-bus headers not found (libsystemd-dev); device takeover disabled")
  endif()
endif()

option(HUYSYNC_WITH_BLUEALSA "Build the BlueALSA Bluetooth output backend (needs the ALSA backend)" ON)
set(HUYSYNC_HAVE_BLUEALSA OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_BLUEALSA AND HUYSYNC_HAVE_ALSA)
  add_subdirectory(bluealsa)
  set(HUYSYNC_HAVE_BLUEALSA ON CACHE INTERNAL "")
endif()

option(HUYSYNC_WITH_PIPEWIRE "Build the PipeWire input (the HuygenSync virtual sink)" ON)
set(HUYSYNC_HAVE_PIPEWIRE OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_PIPEWIRE AND UNIX AND NOT APPLE)
  if(PkgConfig_FOUND)
    pkg_check_modules(PIPEWIRE QUIET IMPORTED_TARGET libpipewire-0.3)
  endif()
  if(PIPEWIRE_FOUND)
    add_subdirectory(pipewire)
    set(HUYSYNC_HAVE_PIPEWIRE ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: PipeWire headers not found (libpipewire-0.3-dev); system-audio input disabled")
  endif()
endif()
