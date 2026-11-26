# DLNA / UPnP AV TVs for Watch (sockets through backends/net, on Linux and Windows; no library).
huysync_module(huysync_backend_upnp
  SOURCES upnp_logic.cpp http_client.cpp dlna.cpp
  PUBLIC_LINKS huysync_api
  PRIVATE_LINKS huysync_backend_net)
target_include_directories(huysync_backend_upnp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/backends)
