huysync_module(huysync_webui
  SOURCES http_parse.cpp http_transport.cpp media_logic.cpp media_server.cpp
  PUBLIC_LINKS huysync_api huysync_backend_net
  PRIVATE_LINKS huysync_backend_posix)
target_include_directories(huysync_webui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/backends)
target_compile_definitions(huysync_webui PRIVATE HUYSYNC_WEBUI_DIR="${HUYSYNC_WEBUI_DIR}")
