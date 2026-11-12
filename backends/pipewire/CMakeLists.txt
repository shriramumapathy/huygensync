huysync_module(huysync_backend_pipewire_logic
  SOURCES pipewire_logic.cpp
  PUBLIC_LINKS huysync_device)
target_include_directories(huysync_backend_pipewire_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
huysync_module(huysync_backend_pipewire
  SOURCES pipewire_backend.cpp
  PUBLIC_LINKS huysync_backend_pipewire_logic huysync_util
  PRIVATE_LINKS PkgConfig::PIPEWIRE huysync_backend_posix)
target_include_directories(huysync_backend_pipewire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# PipeWire 1.0's headers (Ubuntu 24.04) implement listener macros with GNU statement expressions, which
# Clang's -Wpedantic rejects. The warning is about their macros, not our code.
target_compile_options(huysync_backend_pipewire PRIVATE
  $<$<CXX_COMPILER_ID:Clang>:-Wno-gnu-statement-expression-from-macro-expansion>)
