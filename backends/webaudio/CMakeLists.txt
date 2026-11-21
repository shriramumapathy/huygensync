huysync_module(huysync_backend_webaudio
  SOURCES webaudio.cpp phone_mic.cpp
  PUBLIC_LINKS huysync_device huysync_api)
target_include_directories(huysync_backend_webaudio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
