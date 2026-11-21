# Third-party dependencies. Every one is permissively licensed; see PROGRESS.md for the list.
include(FetchContent)
find_package(Threads REQUIRED)

# nlohmann/json (MIT), header-only: the API's JSON parser and serialiser (finding 4: no string-built JSON).
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install ON CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# toml++ (MIT), header-only: config and profile files (TOML).
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE
  SYSTEM)
FetchContent_MakeAvailable(tomlplusplus)

# FTXUI (MIT): layout, colour and mouse for 'huysyncctl ui'. Linked statically into huysyncctl only.
option(HUYSYNC_TUI "Build the full-screen terminal interface (huysyncctl ui)" ON)
if(HUYSYNC_TUI AND UNIX)
  FetchContent_Declare(ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG v6.1.9
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
    SYSTEM)
  set(FTXUI_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(FTXUI_BUILD_DOCS OFF CACHE INTERNAL "")
  set(FTXUI_BUILD_TESTS OFF CACHE INTERNAL "")
  set(FTXUI_ENABLE_INSTALL OFF CACHE INTERNAL "")
  set(FTXUI_QUIET ON CACHE INTERNAL "")
  FetchContent_MakeAvailable(ftxui)
endif()

# Mbed TLS (Apache-2.0): HTTPS for the phone remote, and the local certificate authority that lets phones
# trust it. Fetched and linked statically; only its TLS and X.509 parts are built.
option(HUYSYNC_TLS "HTTPS for the phone remote (Mbed TLS, fetched)" ON)
if(HUYSYNC_TLS AND UNIX)
  FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2
    URL_HASH SHA256=8b54fb9bcf4d5a7078028e0520acddefb7900b3e66fec7f7175bb5b7d85ccdca
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL
    SYSTEM)
  set(ENABLE_PROGRAMS OFF CACHE INTERNAL "")
  set(ENABLE_TESTING OFF CACHE INTERNAL "")
  set(MBEDTLS_FATAL_WARNINGS OFF CACHE INTERNAL "")
  set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE INTERNAL "")
  set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE INTERNAL "")
  set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE INTERNAL "")
  set(LINK_WITH_PTHREAD ON CACHE INTERNAL "")
  # Our settings on top of its defaults (no self tests, its own locking): cmake/mbedtls_user_config.h.
  set(MBEDTLS_USER_CONFIG_FILE "${PROJECT_SOURCE_DIR}/cmake/mbedtls_user_config.h" CACHE FILEPATH "" FORCE)
  FetchContent_MakeAvailable(mbedtls)
endif()
