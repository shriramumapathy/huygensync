# UNTESTED: compiled only by the windows-latest CI job.
add_executable(huysync-service service/service_main.cpp)
target_link_libraries(huysync-service PRIVATE huysync_api huysync_config huysync_sources
  huysync_backend_wasapi huysync_backend_winrt_bt huysync_backend_winpipe ole32 avrt advapi32)

# The desktop app: the web UI in WebView2 with a notification-area icon (shell/main.cpp). The WebView2 SDK
# (Microsoft, BSD-style licence) is fetched on Windows only; Linux builds never see it.
include(FetchContent)
set(HUYSYNC_WEBVIEW2_VERSION "1.0.2903.40" CACHE STRING "Microsoft.Web.WebView2 NuGet package version")
FetchContent_Declare(webview2
  URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${HUYSYNC_WEBVIEW2_VERSION}
  DOWNLOAD_NAME webview2.zip)
FetchContent_MakeAvailable(webview2)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(_wv2_arch x64)
else()
  set(_wv2_arch x86)
endif()
add_executable(huysync-app WIN32 shell/main.cpp shell/huysync.rc)
target_include_directories(huysync-app PRIVATE ${webview2_SOURCE_DIR}/build/native/include)
target_link_libraries(huysync-app PRIVATE dwmapi huysync_backend_winpipe huysync_tray_model
  ${webview2_SOURCE_DIR}/build/native/${_wv2_arch}/WebView2LoaderStatic.lib
  shell32 ole32 user32 version advapi32 uuid)
# The page it shows: the same bundle the Linux daemon serves.
add_custom_command(TARGET huysync-app POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/apps/webui/dist $<TARGET_FILE_DIR:huysync-app>/webui)
# Installs HuygenSync's own audio output (W5) once the driver is signed; the driver itself is built by
# driver/windows/huysync_vad/huysync_vad.vcxproj (Visual Studio and the WDK).
add_executable(huysync-vad-setup vad_setup/vad_setup.cpp)
target_link_libraries(huysync-vad-setup PRIVATE setupapi newdev)
install(TARGETS huysync-service huysync-app huysync-vad-setup RUNTIME DESTINATION bin)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/apps/webui/dist/ DESTINATION bin/webui)
install(FILES ${PROJECT_SOURCE_DIR}/packaging/windows/huysync.ico DESTINATION bin)
# The command line, over the named pipe; the installer also uses it to stop a running copy.
if(TARGET huysyncctl)
  install(TARGETS huysyncctl RUNTIME DESTINATION bin)
endif()
