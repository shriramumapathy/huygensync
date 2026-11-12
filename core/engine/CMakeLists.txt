huysync_module(huysync_engine
  SOURCES engine.cpp output_worker.cpp ingest_worker.cpp sync_worker.cpp timeline_fetcher.cpp
  PUBLIC_LINKS huysync_device huysync_sync huysync_dsp huysync_timeline)
