huysync_module(huysync_backend_fake
  SOURCES fake_output.cpp fake_source.cpp fake_provider.cpp fake_mic.cpp fake_takeover.cpp
  PUBLIC_LINKS huysync_device huysync_util huysync_dsp huysync_ownership huysync_config)
target_include_directories(huysync_backend_fake PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
