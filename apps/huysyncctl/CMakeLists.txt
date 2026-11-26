add_library(huysyncctl_lib STATIC cli.cpp ui_theme.cpp ui_words.cpp cli_frequency.cpp cli_dynamics.cpp cli_hearing.cpp render.cpp tune_model.cpp tune_view.cpp ui_model.cpp
  ui_model_mixer.cpp ui_model_screens.cpp ui_eq_model.cpp ui_devices_model.cpp ui_sound_model.cpp ui_command_model.cpp ui_panels_model.cpp ui_form_model.cpp)
target_link_libraries(huysyncctl_lib PUBLIC huysync_api PRIVATE huysync_warnings)
target_include_directories(huysyncctl_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(huysyncctl main.cpp)
if(UNIX)
  target_sources(huysyncctl PRIVATE terminal.cpp)
endif()
# 'huysyncctl ui': the part drawn with FTXUI. Linked statically, so the installed program needs nothing more.
if(TARGET ftxui::component AND TARGET huysync_backend_posix)
  add_library(huysyncctl_ui STATIC
    ui_app.cpp ui_view.cpp ui_view_dashboard.cpp ui_view_mixer.cpp ui_view_tune.cpp ui_view_eq.cpp ui_view_devices.cpp ui_view_panels.cpp ui_view_watch.cpp ui_view_form.cpp ui_widgets.cpp ui_layout_map.cpp)
  target_link_libraries(huysyncctl_ui
    PUBLIC huysyncctl_lib ftxui::component ftxui::dom ftxui::screen
    PRIVATE huysync_backend_posix huysync_warnings)
  target_compile_definitions(huysyncctl_ui PUBLIC HUYSYNC_HAVE_TUI)
  target_link_libraries(huysyncctl PRIVATE huysyncctl_ui)
endif()
if(WIN32)
  target_link_libraries(huysyncctl PRIVATE huysyncctl_lib huysync_config huysync_backend_winpipe)  # UNTESTED
else()
  target_link_libraries(huysyncctl PRIVATE huysyncctl_lib huysync_config huysync_backend_posix huysync_warnings)
endif()
