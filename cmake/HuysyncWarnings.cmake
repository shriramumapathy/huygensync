# Warning flags for every first-party target. Third-party code fetched with FetchContent does not get them.
if(MSVC)
  # No /WX on MSVC: this code has never been compiled with it, and an unseen warning should not hide the
  # first real build result. GCC and Clang keep -Werror.
  set(HUYSYNC_WARNING_FLAGS /W4 /permissive- /utf-8)
else()
  set(HUYSYNC_WARNING_FLAGS -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
add_library(huysync_warnings INTERFACE)
target_compile_options(huysync_warnings INTERFACE ${HUYSYNC_WARNING_FLAGS})

set(HUYSYNC_CORE_MODULES "" CACHE INTERNAL "core libraries that make up libhuysync")

# huysync_module(<name> SOURCES ... PUBLIC_LINKS ... PRIVATE_LINKS ... [CORE])
# Declares one module library with the public include directory and the warning flags. CORE modules are
# installed and exported as part of libhuysync. Private links are build-only, so they never leak into the
# exported package.
function(huysync_module name)
  cmake_parse_arguments(M "CORE" "" "SOURCES;PUBLIC_LINKS;PRIVATE_LINKS" ${ARGN})
  add_library(${name} STATIC ${M_SOURCES})
  target_include_directories(${name}
    PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_features(${name} PUBLIC cxx_std_20)
  target_compile_options(${name} PRIVATE ${HUYSYNC_WARNING_FLAGS})
  target_link_libraries(${name} PUBLIC ${M_PUBLIC_LINKS})
  foreach(lib IN LISTS M_PRIVATE_LINKS)
    target_link_libraries(${name} PRIVATE $<BUILD_INTERFACE:${lib}>)
  endforeach()
  set_target_properties(${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  if(M_CORE)
    string(REPLACE "huysync_" "" short ${name})
    set_target_properties(${name} PROPERTIES EXPORT_NAME ${short} OUTPUT_NAME ${name})
    set(HUYSYNC_CORE_MODULES ${HUYSYNC_CORE_MODULES} ${name} CACHE INTERNAL "")
  endif()
endfunction()
