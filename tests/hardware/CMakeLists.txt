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
# Milestone M0: the outputs the daemon owns, measured one by one (needs BlueALSA holding the speakers).
if(HUYSYNC_HAVE_ALSA AND HUYSYNC_HAVE_BLUEZ)
  huysync_test(hardware_owned_outputs LABEL hardware
    SOURCES owned_outputs_hw_test.cpp
    LINKS huysync_backend_alsa huysync_backend_bluealsa huysync_backend_bluez)
endif()
# P28: the Auracast spike, for the owner to run before anything of it is built.
if(HUYSYNC_HAVE_BLUEZ)
  huysync_test(hardware_auracast_spike LABEL hardware
    SOURCES auracast_spike_test.cpp
    LINKS huysync_backend_bluez)
endif()
