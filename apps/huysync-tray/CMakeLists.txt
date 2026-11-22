# huysync-tray: MPRIS2 and a tray icon on the session bus. The model is pure and unit-tested; the bus part
# needs sd-bus (libsystemd), like the BlueZ backend, and is left out without it.
add_library(huysync_tray_model STATIC tray_model.cpp tray_icon.cpp)
target_link_libraries(huysync_tray_model PUBLIC huysync_api PRIVATE huysync_warnings)
target_include_directories(huysync_tray_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(TARGET PkgConfig::SYSTEMD AND TARGET huysync_backend_posix)
  add_executable(huysync-tray tray_main.cpp tray_bus.cpp)
  target_link_libraries(huysync-tray PRIVATE huysync_tray_model huysync_config huysync_backend_posix PkgConfig::SYSTEMD huysync_warnings)
else()
  message(STATUS "huysync: huysync-tray needs sd-bus (libsystemd-dev); not built")
endif()
