# Google Cast TVs for Watch: CASTV2 over TLS (Mbed TLS, through the TLS backend) and mDNS. Linux only, like
# the phone remote's HTTPS.
huysync_module(huysync_backend_cast
  SOURCES cast_logic.cpp cast.cpp
  PUBLIC_LINKS huysync_api
  PRIVATE_LINKS huysync_backend_posix huysync_backend_tls)
target_include_directories(huysync_backend_cast PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/backends)
