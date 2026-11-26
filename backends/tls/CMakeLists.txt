huysync_module(huysync_backend_tls
  SOURCES certs.cpp authority.cpp session.cpp
  PUBLIC_LINKS huysync_util huysync_backend_net
  PRIVATE_LINKS mbedtls mbedx509 mbedcrypto huysync_backend_posix)
target_include_directories(huysync_backend_tls PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
