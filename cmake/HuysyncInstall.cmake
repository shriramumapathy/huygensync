# Install rules and packages (architecture section 14). libhuysync is the set of core module libraries,
# its public headers and an exported CMake package; the programs, the web UI, the systemd user unit and the
# man pages go into the .deb and .rpm.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(huysync INTERFACE)
target_link_libraries(huysync INTERFACE ${HUYSYNC_CORE_MODULES})

install(TARGETS huysync ${HUYSYNC_CORE_MODULES}
  EXPORT huysyncTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/huysync DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT dev)
install(EXPORT huysyncTargets NAMESPACE huysync:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/huysync COMPONENT dev)
configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/huysyncConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/huysyncConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/huysync)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/huysyncConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/huysyncConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/huysyncConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/huysync COMPONENT dev)

if(TARGET huysyncd)
  install(TARGETS huysyncd huysyncctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT runtime)
  install(FILES ${PROJECT_SOURCE_DIR}/apps/webui/dist/index.html ${PROJECT_SOURCE_DIR}/apps/webui/dist/app.js
                ${PROJECT_SOURCE_DIR}/apps/webui/dist/style.css ${PROJECT_SOURCE_DIR}/apps/webui/dist/favicon.svg
                ${PROJECT_SOURCE_DIR}/apps/webui/dist/fonts-LICENSE.txt
                ${PROJECT_SOURCE_DIR}/apps/webui/dist/favicon-ok.svg
                ${PROJECT_SOURCE_DIR}/apps/webui/dist/favicon-drift.svg
                ${PROJECT_SOURCE_DIR}/apps/webui/dist/favicon-out.svg
          DESTINATION ${CMAKE_INSTALL_DATADIR}/huysync/webui COMPONENT runtime)
  install(FILES ${PROJECT_SOURCE_DIR}/packaging/systemd/huysyncd.service
          DESTINATION lib/systemd/user COMPONENT runtime)
  install(FILES ${PROJECT_SOURCE_DIR}/packaging/man/huysyncd.1 ${PROJECT_SOURCE_DIR}/packaging/man/huysyncctl.1
          DESTINATION ${CMAKE_INSTALL_MANDIR}/man1 COMPONENT runtime)
  # The manual (generated from docs/manual by apps/webui/scripts/gen-manual.mjs): man huysync.
  install(FILES ${PROJECT_SOURCE_DIR}/packaging/man/huysync.7 DESTINATION ${CMAKE_INSTALL_MANDIR}/man7 COMPONENT runtime)
endif()
if(TARGET huysync-tray)
  install(TARGETS huysync-tray RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT runtime)
  install(FILES ${PROJECT_SOURCE_DIR}/packaging/autostart/huysync-tray.desktop
          DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/xdg/autostart COMPONENT runtime)
endif()
install(FILES ${PROJECT_SOURCE_DIR}/README.md ${PROJECT_SOURCE_DIR}/CHANGELOG.md
              ${PROJECT_SOURCE_DIR}/packaging/polkit/50-huysync-bluealsa.rules ${PROJECT_SOURCE_DIR}/docs/ARCHITECTURE.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR} COMPONENT runtime)
# Examples for AirPlay and Spotify receivers that play into HuygenSync (P25): documentation, never enabled.
install(DIRECTORY ${PROJECT_SOURCE_DIR}/packaging/receivers DESTINATION ${CMAKE_INSTALL_DOCDIR} COMPONENT runtime)

# --- CPack: .deb and .rpm (built, never installed here) ------------------------------------------------
set(CPACK_PACKAGE_NAME huysync)
set(CPACK_PACKAGE_VENDOR "HuygenSync")
set(CPACK_PACKAGE_CONTACT "Shriram Umapathy")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Play one audio stream on several speakers, in sync")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/shriramumapathy/huysync")
set(CPACK_RESOURCE_FILE_README ${PROJECT_SOURCE_DIR}/README.md)
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_GENERATOR "DEB;RPM")
set(CPACK_DEBIAN_PACKAGE_SECTION sound)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "rtkit, pipewire, bluez, bluez-alsa-utils, libasound2-plugin-bluez")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE "TBD")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_RECOMMENDS "rtkit pipewire bluez bluez-alsa")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/lib/systemd /usr/lib/systemd/user /usr/share/man /usr/share/man/man1 /usr/share/man/man7)
include(CPack)
