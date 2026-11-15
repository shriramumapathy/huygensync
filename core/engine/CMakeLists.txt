huysync_module(huysync_engine CORE
  SOURCES engine.cpp engine_outputs.cpp output_worker.cpp ingest_worker.cpp sync_worker.cpp timeline_fetcher.cpp calibration_run.cpp
  PUBLIC_LINKS huysync_device huysync_sync huysync_dsp huysync_timeline huysync_calibration)
