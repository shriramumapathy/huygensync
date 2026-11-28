# Portable logic, built and tested on every platform.
huysync_module(huysync_backend_wasapi_logic
  SOURCES wasapi_logic.cpp vad_logic.cpp
  PUBLIC_LINKS huysync_device)
target_include_directories(huysync_backend_wasapi_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
if(WIN32)
  # UNTESTED: compiled only by the windows-latest CI job.
  add_library(huysync_backend_wasapi STATIC wasapi_backend.cpp vad_backend.cpp)
  target_link_libraries(huysync_backend_wasapi PUBLIC huysync_backend_wasapi_logic huysync_util huysync_ownership
                        PRIVATE ole32 avrt)
  target_include_directories(huysync_backend_wasapi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()
