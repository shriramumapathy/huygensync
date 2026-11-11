huysync_test(unit_util LABEL unit
  SOURCES util/version_test.cpp util/result_test.cpp util/clock_test.cpp util/lockfree_test.cpp
  LINKS huysync_util)
huysync_test(unit_timeline LABEL unit
  SOURCES timeline/audio_format_test.cpp timeline/ring_test.cpp
  LINKS huysync_timeline)
