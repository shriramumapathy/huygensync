huysync_test(unit_util LABEL unit
  SOURCES util/version_test.cpp util/result_test.cpp util/clock_test.cpp util/lockfree_test.cpp
  LINKS huysync_util)
huysync_test(unit_timeline LABEL unit
  SOURCES timeline/audio_format_test.cpp timeline/ring_test.cpp
  LINKS huysync_timeline)
huysync_test(unit_sync LABEL unit
  SOURCES sync/dll_test.cpp sync/schedule_test.cpp sync/controller_test.cpp sync/offset_store_test.cpp
  LINKS huysync_sync)
huysync_test(unit_dsp LABEL unit
  SOURCES dsp/resampler_test.cpp dsp/processors_test.cpp
  LINKS huysync_dsp)
huysync_test(unit_dsp_alloc LABEL unit
  SOURCES dsp/alloc_test.cpp ${PROJECT_SOURCE_DIR}/tests/support/alloc_counter.cpp
  LINKS huysync_dsp)
if(HUYSYNC_HAVE_LIBSAMPLERATE)
  huysync_test(unit_samplerate LABEL unit
    SOURCES dsp/samplerate_test.cpp
    LINKS huysync_backend_samplerate)
endif()
