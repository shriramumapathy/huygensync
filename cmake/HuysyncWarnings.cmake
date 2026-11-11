# Warning flags for every first-party target. Third-party code fetched with FetchContent does not get them.
add_library(huysync_warnings INTERFACE)
if(MSVC)
  target_compile_options(huysync_warnings INTERFACE /W4 /WX /permissive-)
else()
  target_compile_options(huysync_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()

# huysync_module(<name> SOURCES ... PUBLIC_LINKS ... PRIVATE_LINKS ...)
# Declares one module library with the public include directory and the warning flags.
function(huysync_module name)
  cmake_parse_arguments(M "" "" "SOURCES;PUBLIC_LINKS;PRIVATE_LINKS" ${ARGN})
  add_library(${name} STATIC ${M_SOURCES})
  target_include_directories(${name}
    PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_features(${name} PUBLIC cxx_std_20)
  target_link_libraries(${name} PUBLIC ${M_PUBLIC_LINKS} PRIVATE huysync_warnings ${M_PRIVATE_LINKS})
  set_target_properties(${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endfunction()
