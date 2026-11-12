huysync_module(huysync_backend_posix
  SOURCES unix_socket_transport.cpp
  PUBLIC_LINKS huysync_api)
target_include_directories(huysync_backend_posix PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
