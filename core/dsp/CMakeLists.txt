huysync_module(huysync_dsp CORE
  SOURCES polyphase_resampler.cpp processors.cpp mix_matrix.cpp meter.cpp biquad_cascade.cpp biquad_eq.cpp
          crossover.cpp eq_presets.cpp layout.cpp response.cpp output_chain.cpp compressor.cpp loudness.cpp room_correction.cpp voice.cpp hearing.cpp upmix.cpp
  PUBLIC_LINKS huysync_util)
