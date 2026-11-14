huysync_module(huysync_backend_posix
  SOURCES unix_socket_transport.cpp posix_filesystem.cpp instance_lock.cpp
  PUBLIC_LINKS huysync_api huysync_config)
target_include_directories(huysync_backend_posix PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
