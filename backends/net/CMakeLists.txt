# Sockets for the network backends, the same on Linux and Windows (net.hpp): BSD sockets on Unix, Winsock
# on Windows (UNTESTED there: compiled only by the windows-latest CI job).
if(WIN32)
  huysync_module(huysync_backend_net SOURCES net_win.cpp net_common.cpp PUBLIC_LINKS huysync_util)
  target_link_libraries(huysync_backend_net PUBLIC ws2_32 iphlpapi)
else()
  huysync_module(huysync_backend_net SOURCES net_posix.cpp net_common.cpp PUBLIC_LINKS huysync_util)
endif()
target_include_directories(huysync_backend_net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
