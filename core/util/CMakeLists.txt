huysync_module(huysync_util CORE
  SOURCES version.cpp result.cpp system_clock.cpp fake_clock.cpp wall_clock.cpp sha256.cpp
  PUBLIC_LINKS Threads::Threads)
