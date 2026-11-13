# Pure logic (names, the configuration file, the card list): no bus, so it is tested everywhere.
huysync_module(huysync_backend_linux_ownership_logic
  SOURCES takeover_logic.cpp
  PUBLIC_LINKS huysync_config huysync_util)
target_include_directories(huysync_backend_linux_ownership_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

if(HUYSYNC_HAVE_BLUEZ)
  huysync_module(huysync_backend_linux_ownership
    SOURCES card_reservation.cpp systemd_units.cpp linux_takeover.cpp
    PUBLIC_LINKS huysync_ownership huysync_device huysync_config huysync_backend_linux_ownership_logic
    PRIVATE_LINKS PkgConfig::SYSTEMD huysync_backend_posix)
  target_include_directories(huysync_backend_linux_ownership PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()
