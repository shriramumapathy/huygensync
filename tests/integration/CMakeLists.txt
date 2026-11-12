if(TARGET huysync_backend_posix)
  huysync_test(integration_posix LABEL integration
    SOURCES unix_socket_test.cpp posix_fs_test.cpp
    LINKS huysync_backend_posix)
endif()
