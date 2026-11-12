huysync_module(huysync_backend_winrt_bt_logic
  SOURCES winrt_bt_logic.cpp
  PUBLIC_LINKS huysync_device)
target_include_directories(huysync_backend_winrt_bt_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
if(WIN32)
  # UNTESTED: compiled only by the windows-latest CI job. Needs the C++/WinRT headers from the Windows SDK.
  add_library(huysync_backend_winrt_bt STATIC winrt_bluetooth.cpp)
  target_link_libraries(huysync_backend_winrt_bt PUBLIC huysync_backend_winrt_bt_logic PRIVATE windowsapp)
  target_include_directories(huysync_backend_winrt_bt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_compile_options(huysync_backend_winrt_bt PRIVATE /await:strict)
endif()
