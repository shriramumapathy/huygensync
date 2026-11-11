# Programs that must FAIL under a sanitizer. They are not ctest tests; scripts/check_sanitizers.sh runs them
# and expects a non-zero exit, which proves the sanitizer is actually live in that preset.
add_executable(selfcheck_leak leak.cpp)
add_executable(selfcheck_race race.cpp)
target_link_libraries(selfcheck_race PRIVATE Threads::Threads)
