# Tests that need real devices. Built, labelled "hardware", never run by the gate.
if(HUYSYNC_HAVE_ALSA)
  huysync_test(hardware_alsa LABEL hardware
    SOURCES alsa_hw_test.cpp
    LINKS huysync_backend_alsa)
endif()
huysync_test(hardware_linux LABEL hardware
  SOURCES linux_backends_hw_test.cpp
  LINKS huysync_util)
if(HUYSYNC_HAVE_BLUEZ)
  target_link_libraries(hardware_linux PRIVATE huysync_backend_bluez)
  target_compile_definitions(hardware_linux PRIVATE HUYSYNC_TEST_BLUEZ)
endif()
if(HUYSYNC_HAVE_PIPEWIRE)
  target_link_libraries(hardware_linux PRIVATE huysync_backend_pipewire)
  target_compile_definitions(hardware_linux PRIVATE HUYSYNC_TEST_PIPEWIRE)
endif()
