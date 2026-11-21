huysync_module(huysync_backend_mpris
  SOURCES receiver_monitor.cpp
  PUBLIC_LINKS huysync_api
  PRIVATE_LINKS PkgConfig::SYSTEMD)
target_include_directories(huysync_backend_mpris PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
