set(HUYSYNC_SOURCES_SRC wav.cpp network_protocol.cpp tone_source.cpp click_source.cpp capture_source.cpp loop_source.cpp mix_source.cpp default_source_factory.cpp)
if(UNIX)
  list(APPEND HUYSYNC_SOURCES_SRC pipe_source.cpp network_source.cpp)
endif()
huysync_module(huysync_sources
  SOURCES ${HUYSYNC_SOURCES_SRC}
  PUBLIC_LINKS huysync_api)
target_include_directories(huysync_sources PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_SOURCE_DIR})
if(UNIX)
  target_link_libraries(huysync_sources PUBLIC huysync_backend_posix)
  target_compile_definitions(huysync_sources PRIVATE HUYSYNC_POSIX_SOURCES)
endif()

# FFmpeg (LGPL) decoder: a separate, dynamically linked library, never part of libhuysync.
option(HUYSYNC_WITH_FFMPEG "Build the FFmpeg file decoder" ON)
set(HUYSYNC_HAVE_FFMPEG OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_FFMPEG)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libavutil libswresample)
  endif()
  if(FFMPEG_FOUND)
    huysync_module(huysync_source_ffmpeg
      SOURCES ffmpeg_source.cpp
      PUBLIC_LINKS huysync_device huysync_api
      PRIVATE_LINKS PkgConfig::FFMPEG)
    target_include_directories(huysync_source_ffmpeg PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
    set_target_properties(huysync_source_ffmpeg PROPERTIES POSITION_INDEPENDENT_CODE ON)
    set(HUYSYNC_HAVE_FFMPEG ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: FFmpeg libraries not found (libavformat-dev ...); file sources are WAV-only")
  endif()
endif()
