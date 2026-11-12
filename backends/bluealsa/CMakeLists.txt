huysync_module(huysync_backend_bluealsa
  SOURCES bluealsa.cpp
  PUBLIC_LINKS huysync_device huysync_backend_alsa)
target_include_directories(huysync_backend_bluealsa PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
