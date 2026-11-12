# UNTESTED: compiled only by the windows-latest CI job.
add_library(huysync_backend_winpipe STATIC named_pipe_transport.cpp)
target_link_libraries(huysync_backend_winpipe PUBLIC huysync_api PRIVATE advapi32)
target_include_directories(huysync_backend_winpipe PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
