# UNTESTED: compiled only by the windows-latest CI job.
add_executable(huysync-service service/service_main.cpp)
target_link_libraries(huysync-service PRIVATE huysync_api huysync_config huysync_sources
  huysync_backend_wasapi huysync_backend_winrt_bt huysync_backend_winpipe ole32 avrt advapi32)
add_library(huysync_tray_client STATIC tray/TrayClient.cpp)
target_link_libraries(huysync_tray_client PUBLIC huysync_api huysync_backend_winpipe)
target_include_directories(huysync_tray_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tray)
