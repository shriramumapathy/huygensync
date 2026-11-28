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
  set(_huysync_ffmpeg_link PkgConfig::FFMPEG)
  if(NOT FFMPEG_FOUND AND WIN32)
    # Windows (UNTESTED): FFmpeg's LGPL shared build, fetched as a build dependency (headers, import
    # libraries, DLLs); linked dynamically and installed beside the program, never vendored. The URL can
    # be pinned to a dated release for a reproducible build.
    set(HUYSYNC_FFMPEG_WIN_URL
      "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip"
      CACHE STRING "FFmpeg LGPL shared build for Windows (zip with include/, lib/, bin/)")
    include(FetchContent)
    FetchContent_Declare(ffmpeg_win URL ${HUYSYNC_FFMPEG_WIN_URL})
    FetchContent_GetProperties(ffmpeg_win)
    if(NOT ffmpeg_win_POPULATED)
      FetchContent_Populate(ffmpeg_win)  # binaries only: nothing to add_subdirectory
    endif()
    if(EXISTS "${ffmpeg_win_SOURCE_DIR}/include/libavformat/avformat.h")
      add_library(huysync_ffmpeg_win INTERFACE)
      target_include_directories(huysync_ffmpeg_win SYSTEM INTERFACE "${ffmpeg_win_SOURCE_DIR}/include")
      foreach(_lib avformat avcodec avutil swresample)
        target_link_libraries(huysync_ffmpeg_win INTERFACE "${ffmpeg_win_SOURCE_DIR}/lib/${_lib}.lib")
      endforeach()
      file(GLOB _ffmpeg_dlls "${ffmpeg_win_SOURCE_DIR}/bin/*.dll")
      install(FILES ${_ffmpeg_dlls} DESTINATION bin)
      install(FILES "${ffmpeg_win_SOURCE_DIR}/LICENSE.txt" DESTINATION bin RENAME FFmpeg-LICENSE.txt OPTIONAL)
      set(_huysync_ffmpeg_link huysync_ffmpeg_win)
      set(FFMPEG_FOUND ON)
    endif()
  endif()
  if(FFMPEG_FOUND)
    huysync_module(huysync_source_ffmpeg
      SOURCES ffmpeg_source.cpp
      PUBLIC_LINKS huysync_device huysync_api
      PRIVATE_LINKS ${_huysync_ffmpeg_link})
    target_include_directories(huysync_source_ffmpeg PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
    set_target_properties(huysync_source_ffmpeg PROPERTIES POSITION_INDEPENDENT_CODE ON)
    set(HUYSYNC_HAVE_FFMPEG ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: FFmpeg libraries not found (libavformat-dev ...); file sources are WAV-only")
  endif()
endif()
