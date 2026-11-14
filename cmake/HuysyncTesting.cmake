# Catch2 v3 (BSL-1.0) for the test suite. Test-only; never linked into libhuysync.
FetchContent_Declare(Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.7.1
  GIT_SHALLOW TRUE
  SYSTEM)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)

# huysync_test(<name> LABEL <unit|sim|integration|hardware> SOURCES ... LINKS ...)
# Each Catch2 test case becomes its own ctest entry carrying the label.
function(huysync_test name)
  cmake_parse_arguments(T "SERIAL" "LABEL;TIMEOUT" "SOURCES;LINKS" ${ARGN})
  if(NOT T_TIMEOUT)
    set(T_TIMEOUT 300)
  endif()
  add_executable(${name} ${T_SOURCES})
  target_link_libraries(${name} PRIVATE Catch2::Catch2WithMain huysync_warnings ${T_LINKS})
  target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/tests)
  if(UNIX AND NOT APPLE)
    # Tests run against the libraries they were linked with: an inherited LD_LIBRARY_PATH (for example a
    # Nix profile's alsa-lib built against another glibc) would otherwise be loaded instead and crash.
    set_target_properties(${name} PROPERTIES CROSSCOMPILING_EMULATOR "env;-u;LD_LIBRARY_PATH")
  endif()
  set(serial "")
  if(T_SERIAL)
    set(serial RUN_SERIAL TRUE)
  endif()
  catch_discover_tests(${name}
    DISCOVERY_MODE PRE_TEST
    TEST_PREFIX "${name}:"
    PROPERTIES LABELS ${T_LABEL} TIMEOUT ${T_TIMEOUT} ${serial})
endfunction()
