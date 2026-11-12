# Warning flags for every first-party target. Third-party code fetched with FetchContent does not get them.
if(MSVC)
  # Warnings are errors on every compiler. The two MSVC reports that are not defects are disabled:
  # C4324: "structure was padded due to alignment specifier" is the point of our alignas(64) cache-line
  # separation in the lock-free structures, not a mistake.
  set(HUYSYNC_WARNING_FLAGS /W4 /WX /permissive- /utf-8 /wd4324)
  # C4996 for getenv and similar CRT functions: their portable standard forms are used deliberately.
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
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
