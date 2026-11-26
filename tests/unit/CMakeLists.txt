huysync_test(unit_util LABEL unit
  SOURCES util/version_test.cpp util/result_test.cpp util/clock_test.cpp util/lockfree_test.cpp util/sha256_test.cpp
  LINKS huysync_util)
huysync_test(unit_timeline LABEL unit
  SOURCES timeline/audio_format_test.cpp timeline/ring_test.cpp
  LINKS huysync_timeline)
huysync_test(unit_sync LABEL unit
  SOURCES sync/dll_test.cpp sync/schedule_test.cpp sync/controller_test.cpp sync/offset_store_test.cpp sync/latency_estimator_test.cpp
  LINKS huysync_sync)
huysync_test(unit_dsp LABEL unit
  SOURCES dsp/resampler_test.cpp dsp/processors_test.cpp dsp/compressor_test.cpp dsp/loudness_test.cpp dsp/room_correction_test.cpp dsp/mix_matrix_test.cpp dsp/meter_test.cpp
          dsp/crossover_test.cpp dsp/response_test.cpp dsp/voice_test.cpp dsp/upmix_test.cpp
  LINKS huysync_dsp huysync_calibration)
huysync_test(unit_dsp_alloc LABEL unit
  SOURCES dsp/alloc_test.cpp ${PROJECT_SOURCE_DIR}/tests/support/alloc_counter.cpp
  LINKS huysync_dsp)
if(HUYSYNC_HAVE_LIBSAMPLERATE)
  huysync_test(unit_samplerate LABEL unit
    SOURCES dsp/samplerate_test.cpp
    LINKS huysync_backend_samplerate)
endif()
huysync_test(unit_engine LABEL unit
  SOURCES engine/fetcher_test.cpp engine/engine_api_test.cpp engine/fakes_test.cpp engine/ingest_test.cpp
  LINKS huysync_engine huysync_backend_fake)
target_include_directories(unit_engine PRIVATE ${PROJECT_SOURCE_DIR}/core/engine)
if(UNIX)
huysync_test(unit_engine_rt LABEL unit
  SOURCES engine/rt_test.cpp ${PROJECT_SOURCE_DIR}/tests/support/alloc_counter.cpp
          ${PROJECT_SOURCE_DIR}/tests/support/lock_counter.cpp
  LINKS huysync_engine huysync_backend_fake ${CMAKE_DL_LIBS})
target_include_directories(unit_engine_rt PRIVATE ${PROJECT_SOURCE_DIR}/core/engine)
if(CMAKE_CXX_FLAGS MATCHES "sanitize")
  target_compile_definitions(unit_engine_rt PRIVATE HUYSYNC_NO_LOCK_COUNTER)
endif()
endif()
huysync_test(unit_api LABEL unit
  SOURCES api/protocol_test.cpp api/commands_test.cpp api/executor_test.cpp api/deferred_test.cpp api/persistence_test.cpp api/calibration_api_test.cpp api/group_sync_test.cpp api/schema_test.cpp api/mixer_test.cpp api/spectrum_test.cpp api/frequency_test.cpp api/health_test.cpp api/health_api_test.cpp api/doctor_test.cpp api/lipsync_test.cpp api/remote_access_test.cpp api/codec_governor_test.cpp api/battery_watch_test.cpp api/shortcuts_test.cpp api/seat_anchor_test.cpp api/self_heal_test.cpp api/receivers_test.cpp api/source_words_test.cpp api/watch_test.cpp api/tv_follower_test.cpp
  LINKS huysync_api huysync_config huysync_backend_fake huysync_ownership)
target_compile_definitions(unit_api PRIVATE HUYSYNC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_include_directories(unit_api PRIVATE ${PROJECT_SOURCE_DIR}/core/api)  # internal: tv_follower.hpp
huysync_test(unit_config LABEL unit
  SOURCES config/store_test.cpp config/config_test.cpp config/database_test.cpp
  LINKS huysync_config huysync_backend_fake)
target_compile_definitions(unit_config PRIVATE HUYSYNC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
huysync_test(unit_ownership LABEL unit
  SOURCES ownership/coordinator_test.cpp
  LINKS huysync_ownership huysync_backend_fake)
huysync_test(unit_calibration LABEL unit
  SOURCES calibration/analyzer_test.cpp calibration/response_test.cpp calibration/av_sync_test.cpp
          calibration/timebase_test.cpp
  LINKS huysync_calibration huysync_dsp)
huysync_test(unit_sources LABEL unit
  SOURCES sources/wav_test.cpp sources/loop_source_test.cpp sources/click_source_test.cpp sources/network_protocol_test.cpp sources/mix_source_test.cpp sources/desktop_volume_test.cpp
  LINKS huysync_sources huysync_backend_fake)
if(HUYSYNC_HAVE_ALSA)
  huysync_test(unit_backend_alsa LABEL unit
    SOURCES backends/alsa_logic_test.cpp
    LINKS huysync_backend_alsa)
endif()
if(HUYSYNC_HAVE_BLUEZ)
  huysync_test(unit_backend_bluez LABEL unit
    SOURCES backends/bluez_logic_test.cpp
    LINKS huysync_backend_bluez)
endif()
# Sockets on 127.0.0.1 only (the POSIX side; Windows' is compiled by its CI job).
huysync_test(unit_backend_net LABEL unit
  SOURCES backends/net_test.cpp
  LINKS huysync_backend_net)
if(TARGET huysync_backend_upnp)
  huysync_test(unit_backend_upnp LABEL unit
    SOURCES backends/upnp_logic_test.cpp
    LINKS huysync_backend_upnp)
endif()
if(TARGET huysync_backend_cast)
  huysync_test(unit_backend_cast LABEL unit
    SOURCES backends/cast_logic_test.cpp
    LINKS huysync_backend_cast)
endif()
if(TARGET huysync_portal_logic)
  huysync_test(unit_backend_portal LABEL unit
    SOURCES backends/portal_logic_test.cpp
    LINKS huysync_portal_logic)
endif()
if(TARGET huysync_backend_bluealsa)
  huysync_test(unit_backend_bluealsa LABEL unit
    SOURCES backends/bluealsa_test.cpp
    LINKS huysync_backend_bluealsa huysync_backend_fake)
endif()
if(TARGET huysync_backend_linux_ownership_logic)
  huysync_test(unit_backend_takeover_logic LABEL unit
    SOURCES backends/takeover_logic_test.cpp backends/mixer_logic_test.cpp backends/hda_logic_test.cpp
    LINKS huysync_backend_linux_ownership_logic huysync_ownership)
  target_compile_definitions(unit_backend_takeover_logic PRIVATE HUYSYNC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
endif()
if(TARGET huysyncd_lib)
  huysync_test(unit_apps LABEL unit
    SOURCES apps_test.cpp apps_tune_test.cpp
    LINKS huysyncd_lib huysyncctl_lib)
endif()
if(TARGET huysyncctl_ui)
  huysync_test(unit_apps_ui LABEL unit
    SOURCES apps_ui_test.cpp apps_ui_panels_test.cpp
    LINKS huysyncctl_ui)
endif()
if(TARGET huysync_webui)
  huysync_test(unit_webui LABEL unit
    SOURCES backends/http_parse_test.cpp backends/media_logic_test.cpp
    LINKS huysync_webui)
endif()
huysync_test(unit_backend_windows_logic LABEL unit
  SOURCES backends/windows_logic_test.cpp
  LINKS huysync_backend_wasapi_logic huysync_backend_winrt_bt_logic)
if(TARGET huysync_tray_model)
  huysync_test(unit_tray LABEL unit SOURCES tray_model_test.cpp LINKS huysync_tray_model)
endif()
if(HUYSYNC_HAVE_TLS)
  huysync_test(unit_backend_tls LABEL unit SOURCES backends/tls_test.cpp LINKS huysync_backend_tls mbedtls mbedx509 mbedcrypto)
endif()
if(TARGET huysync_backend_webaudio)
  huysync_test(unit_backend_webaudio LABEL unit SOURCES backends/webaudio_test.cpp backends/phone_mic_test.cpp LINKS huysync_backend_webaudio)
endif()
if(TARGET huysync_backend_mqtt)
  huysync_test(unit_backend_mqtt LABEL unit SOURCES backends/mqtt_test.cpp LINKS huysync_backend_mqtt)
endif()
