add_library(huysyncctl_lib STATIC cli.cpp render.cpp)
target_link_libraries(huysyncctl_lib PUBLIC huysync_api PRIVATE huysync_warnings)
target_include_directories(huysyncctl_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(huysyncctl main.cpp)
if(WIN32)
  target_link_libraries(huysyncctl PRIVATE huysyncctl_lib huysync_config huysync_backend_winpipe)  # UNTESTED
else()
  target_link_libraries(huysyncctl PRIVATE huysyncctl_lib huysync_config huysync_backend_posix huysync_warnings)
endif()
