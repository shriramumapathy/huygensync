huysync_module(huysync_backend_tls
  SOURCES certs.cpp authority.cpp session.cpp
  PUBLIC_LINKS huysync_util huysync_backend_net
  PRIVATE_LINKS mbedtls mbedx509 mbedcrypto)
if(UNIX)
  target_link_libraries(huysync_backend_tls PRIVATE huysync_backend_posix)  # the key file's mode (0600)
endif()
target_include_directories(huysync_backend_tls PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
