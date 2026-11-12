cmake_minimum_required(VERSION 3.22)
project(huysync VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

option(HUYSYNC_BUILD_TESTS "Build the test suite" ON)

include(HuysyncWarnings)
include(HuysyncDependencies)

add_subdirectory(core)
add_subdirectory(backends)
add_subdirectory(sources)
add_subdirectory(apps)

if(HUYSYNC_BUILD_TESTS)
  enable_testing()
  include(HuysyncTesting)
  add_subdirectory(tests)
endif()

include(HuysyncInstall)
