huysync_module(huysync_backend_mqtt
  SOURCES mqtt_codec.cpp home_assistant.cpp mqtt_bridge.cpp
  PUBLIC_LINKS huysync_api huysync_util
  PRIVATE_LINKS huysync_backend_posix)
target_include_directories(huysync_backend_mqtt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/backends)
