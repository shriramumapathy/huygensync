huysync_module(huysync_config CORE
  SOURCES filesystem.cpp store.cpp config.cpp profile_store.cpp lipsync_file.cpp zone_store.cpp remote_store.cpp device_database.cpp paths.cpp legacy_import.cpp
          config_service.cpp
  PUBLIC_LINKS huysync_api
  PRIVATE_LINKS tomlplusplus::tomlplusplus)
# toml++ reports parse errors through return values here, never exceptions.
target_compile_definitions(huysync_config PRIVATE TOML_EXCEPTIONS=0)
