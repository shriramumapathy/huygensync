huysync_module(huysync_backend_fake
  SOURCES fake_output.cpp fake_source.cpp fake_provider.cpp
  PUBLIC_LINKS huysync_device huysync_util)
target_include_directories(huysync_backend_fake PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
