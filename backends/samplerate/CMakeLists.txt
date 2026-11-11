huysync_module(huysync_backend_samplerate
  SOURCES samplerate_resampler.cpp
  PUBLIC_LINKS huysync_dsp
  PRIVATE_LINKS PkgConfig::SAMPLERATE)
target_include_directories(huysync_backend_samplerate PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
