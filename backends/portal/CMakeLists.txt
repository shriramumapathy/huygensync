# The desktop's file chooser through xdg-desktop-portal (sd-bus). The pure logic builds without sd-bus.
add_library(huysync_portal_logic STATIC portal_logic.cpp)
target_include_directories(huysync_portal_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(huysync_portal_logic PRIVATE huysync_warnings)
if(TARGET PkgConfig::SYSTEMD)
  add_library(huysync_backend_portal STATIC file_chooser.cpp)
  target_include_directories(huysync_backend_portal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(huysync_backend_portal PUBLIC huysync_api PRIVATE huysync_portal_logic PkgConfig::SYSTEMD huysync_warnings)
endif()
