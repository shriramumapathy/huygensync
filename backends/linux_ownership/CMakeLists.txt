# Pure logic (names, the configuration file, the card list): no bus, so it is tested everywhere.
huysync_module(huysync_backend_linux_ownership_logic
  SOURCES takeover_logic.cpp mixer_logic.cpp hda_logic.cpp hda_scan.cpp
  PUBLIC_LINKS huysync_config huysync_util)
target_include_directories(huysync_backend_linux_ownership_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

if(HUYSYNC_HAVE_BLUEZ)
  # The mixer step needs ALSA's mixer interface; without it the step is left out and everything else works.
  if(HUYSYNC_HAVE_ALSA)
    set(_huysync_card_mixer card_mixer.cpp)
    set(_huysync_card_mixer_links PkgConfig::ALSA)
  else()
    set(_huysync_card_mixer card_mixer_none.cpp)
    set(_huysync_card_mixer_links "")
  endif()
  huysync_module(huysync_backend_linux_ownership
    SOURCES card_reservation.cpp systemd_units.cpp linux_takeover.cpp ${_huysync_card_mixer}
    PUBLIC_LINKS huysync_ownership huysync_device huysync_config huysync_backend_linux_ownership_logic
    PRIVATE_LINKS PkgConfig::SYSTEMD huysync_backend_posix ${_huysync_card_mixer_links})
  target_include_directories(huysync_backend_linux_ownership PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()
