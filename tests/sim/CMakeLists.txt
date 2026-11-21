huysync_test(sim_engine LABEL sim TIMEOUT 1500
  SOURCES engine_sim_test.cpp engine_regression_test.cpp
  LINKS huysync_engine huysync_backend_fake)
huysync_test(sim_threads LABEL sim TIMEOUT 600
  SOURCES engine_threads_test.cpp
  LINKS huysync_engine huysync_backend_fake)
huysync_test(sim_calibration LABEL sim TIMEOUT 1500
  SOURCES calibration_sim_test.cpp
  LINKS huysync_engine huysync_backend_fake)
huysync_test(sim_ownership LABEL sim
  SOURCES ownership_sim_test.cpp
  LINKS huysync_ownership huysync_backend_fake)
huysync_test(sim_state LABEL sim
  SOURCES state_sim_test.cpp
  LINKS huysync_api huysync_ownership huysync_backend_fake)
huysync_test(sim_hotplug LABEL sim TIMEOUT 600
  SOURCES hotplug_sim_test.cpp
  LINKS huysync_api huysync_ownership huysync_backend_fake)
huysync_test(sim_scenes LABEL sim TIMEOUT 600
  SOURCES scenes_sim_test.cpp
  LINKS huysync_api huysync_backend_fake)
huysync_test(sim_room LABEL sim TIMEOUT 600
  SOURCES room_sim_test.cpp
  LINKS huysync_api huysync_backend_fake)
huysync_test(sim_zones LABEL sim TIMEOUT 600
  SOURCES zones_sim_test.cpp
  LINKS huysync_api huysync_backend_fake)
huysync_test(sim_guest_speaker LABEL sim TIMEOUT 600
  SOURCES guest_speaker_sim_test.cpp
  LINKS huysync_backend_webaudio huysync_backend_fake huysync_engine)
huysync_test(sim_seat LABEL sim TIMEOUT 600
  SOURCES seat_sim_test.cpp
  LINKS huysync_api huysync_backend_fake huysync_backend_webaudio)
huysync_test(sim_self_heal LABEL sim TIMEOUT 900
  SOURCES self_heal_sim_test.cpp
  LINKS huysync_api huysync_backend_fake)
