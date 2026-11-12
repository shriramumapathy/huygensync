huysync_module(huysync_backend_pipewire_logic
  SOURCES pipewire_logic.cpp
  PUBLIC_LINKS huysync_device)
target_include_directories(huysync_backend_pipewire_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
huysync_module(huysync_backend_pipewire
  SOURCES pipewire_backend.cpp
  PUBLIC_LINKS huysync_backend_pipewire_logic huysync_util
  PRIVATE_LINKS PkgConfig::PIPEWIRE huysync_backend_posix)
target_include_directories(huysync_backend_pipewire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
