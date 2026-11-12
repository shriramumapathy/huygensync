if(TARGET huysync_backend_posix)
  huysync_test(integration_posix LABEL integration
    SOURCES unix_socket_test.cpp posix_fs_test.cpp
    LINKS huysync_backend_posix)
endif()
if(UNIX)
  huysync_test(integration_sources LABEL integration
    SOURCES sources_test.cpp
    LINKS huysync_sources huysync_engine)
  target_include_directories(integration_sources PRIVATE ${PROJECT_SOURCE_DIR}/core/engine)
  if(HUYSYNC_HAVE_FFMPEG)
    target_link_libraries(integration_sources PRIVATE huysync_source_ffmpeg)
    target_compile_definitions(integration_sources PRIVATE HUYSYNC_TEST_FFMPEG)
  endif()
endif()
if(HUYSYNC_HAVE_ALSA)
  huysync_test(integration_alsa LABEL integration
    SOURCES alsa_null_test.cpp
    LINKS huysync_backend_alsa)
endif()
