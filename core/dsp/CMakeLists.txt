huysync_module(huysync_dsp CORE
  SOURCES polyphase_resampler.cpp processors.cpp mix_matrix.cpp meter.cpp biquad_eq.cpp output_chain.cpp
  PUBLIC_LINKS huysync_util)
