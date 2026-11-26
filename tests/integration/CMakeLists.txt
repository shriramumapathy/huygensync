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
if(TARGET huysync_backend_linux_ownership)
  huysync_test(integration_ownership LABEL integration
    SOURCES card_reservation_test.cpp
    LINKS huysync_backend_linux_ownership PkgConfig::SYSTEMD)
endif()
if(TARGET huysyncd AND TARGET huysyncctl)
  # SERIAL: these start a real daemon that plays to simulated outputs in real time. Next to three other
  # test processes under TSan, on a machine that was also in use, its calibration recording broke up
  # ("the arrival does not look like the sweep"); alone it passes.
  huysync_test(integration_daemon SERIAL LABEL integration TIMEOUT 600
    SOURCES daemon_test.cpp
    LINKS huysync_backend_posix)
  target_compile_definitions(integration_daemon PRIVATE
    HUYSYNCD="$<TARGET_FILE:huysyncd>" HUYSYNCCTL="$<TARGET_FILE:huysyncctl>")
  add_dependencies(integration_daemon huysyncd huysyncctl)
endif()
if(TARGET huysync_webui)
  huysync_test(integration_webui LABEL integration
    SOURCES http_test.cpp media_server_test.cpp
    LINKS huysync_webui huysync_backend_fake huysync_engine huysync_backend_webaudio)
  target_compile_definitions(integration_webui PRIVATE HUYSYNC_TEST_WEBUI_DIR="${PROJECT_SOURCE_DIR}/apps/webui/dist")
endif()
if(TARGET huysync_webui AND HUYSYNC_HAVE_TLS)
  huysync_test(integration_tls_remote LABEL integration
    SOURCES tls_remote_test.cpp
    LINKS huysync_webui huysync_backend_tls mbedtls mbedx509 mbedcrypto)
  target_compile_definitions(integration_tls_remote PRIVATE HUYSYNC_TEST_WEBUI_DIR="${PROJECT_SOURCE_DIR}/apps/webui/dist")
endif()
if(TARGET huysync_backend_mqtt)
  huysync_test(integration_mqtt LABEL integration TIMEOUT 120
    SOURCES mqtt_test.cpp
    LINKS huysync_backend_mqtt huysync_backend_posix huysync_backend_fake huysync_engine)
endif()
if(TARGET huysync_backend_upnp)
  huysync_test(integration_upnp LABEL integration
    SOURCES dlna_test.cpp
    LINKS huysync_backend_upnp huysync_backend_posix)
endif()
if(TARGET huysync_backend_cast)
  huysync_test(integration_cast LABEL integration
    SOURCES cast_test.cpp
    LINKS huysync_backend_cast huysync_backend_tls huysync_backend_posix)
endif()
