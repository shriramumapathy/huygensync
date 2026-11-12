huysync_module(huysync_sync CORE
  SOURCES delay_locked_loop.cpp schedule.cpp timing_model.cpp sync_controller.cpp
          ingest_rate_controller.cpp offset_store.cpp latency_estimator.cpp
  PUBLIC_LINKS huysync_util)
