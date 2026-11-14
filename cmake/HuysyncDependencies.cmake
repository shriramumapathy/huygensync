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
