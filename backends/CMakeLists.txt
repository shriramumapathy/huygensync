# Each optional backend switches itself off, with a message, when its library is missing.
find_package(PkgConfig QUIET)

add_subdirectory(fake)

option(HUYSYNC_WITH_LIBSAMPLERATE "Build the optional libsamplerate resampler adapter" ON)
set(HUYSYNC_HAVE_LIBSAMPLERATE OFF CACHE INTERNAL "")
if(HUYSYNC_WITH_LIBSAMPLERATE)
  if(PkgConfig_FOUND)
    pkg_check_modules(SAMPLERATE QUIET IMPORTED_TARGET samplerate)
  endif()
  if(SAMPLERATE_FOUND)
    add_subdirectory(samplerate)
    set(HUYSYNC_HAVE_LIBSAMPLERATE ON CACHE INTERNAL "")
  else()
    message(STATUS "huysync: libsamplerate not found (libsamplerate0-dev); adapter disabled")
  endif()
endif()
