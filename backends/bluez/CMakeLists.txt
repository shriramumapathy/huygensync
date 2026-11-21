huysync_module(huysync_backend_bluez
  SOURCES bluez_logic.cpp bluez_manager.cpp auracast_probe.cpp
  PUBLIC_LINKS huysync_device
  PRIVATE_LINKS PkgConfig::SYSTEMD huysync_backend_posix)
target_include_directories(huysync_backend_bluez PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
