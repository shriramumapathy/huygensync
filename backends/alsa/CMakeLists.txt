huysync_module(huysync_backend_alsa
  SOURCES alsa_logic.cpp alsa_pcm.cpp alsa_output.cpp
  PUBLIC_LINKS huysync_device huysync_util
  PRIVATE_LINKS PkgConfig::ALSA huysync_backend_posix)
target_include_directories(huysync_backend_alsa PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
