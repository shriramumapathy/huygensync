huysync_module(huysync_ownership CORE
  SOURCES action.cpp journal.cpp ownership_coordinator.cpp
  PUBLIC_LINKS huysync_device huysync_config
  PRIVATE_LINKS nlohmann_json::nlohmann_json)
