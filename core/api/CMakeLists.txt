huysync_module(huysync_api CORE
  SOURCES protocol.cpp params.cpp command_executor.cpp job_manager.cpp device_opener.cpp telemetry_hub.cpp in_process_transport.cpp
          api_server.cpp server_context.cpp source_words.cpp group_sync.cpp handlers_group.cpp acoustic_calibrator.cpp seat_anchor.cpp self_heal.cpp heal.cpp receivers.cpp handlers_engine.cpp handlers_device.cpp codec_governor.cpp codecs.cpp battery_watch.cpp battery.cpp hearing.cpp shortcuts.cpp handlers_shortcuts.cpp handlers_output.cpp handlers_frequency.cpp handlers_ownership.cpp handlers_state.cpp hotplug.cpp member_settings.cpp health.cpp handlers_dynamics.cpp scenes.cpp room.cpp zone.cpp remote_access.cpp doctor.cpp lipsync.cpp schema.cpp state.cpp spectrum.cpp
  PUBLIC_LINKS huysync_engine nlohmann_json::nlohmann_json)
