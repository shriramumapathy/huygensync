---
title: Diagnosing problems
summary: The doctor, logs, telemetry, and the usual causes.
areas: manual
order: 17
---
## Tools

```sh
huysyncctl doctor               # findings, each with a fix
huysyncctl status               # verdict, spread, slow requests
huysyncctl top                  # live: per-output error, queue, underruns
huysyncctl diagnose --out bug.tar
journalctl --user -u huysyncd   # the daemon's log, when run as a service
```

`engine.status` lists any request that held the control thread for more than 5 ms (`slow_api`) and how long requests answered later took (`answered_later`).

## Usual causes

| Symptom | Cause | Remedy |
|---|---|---|
| An echo | A lag that is assumed or stale | `calibrate ID` or `calibrate verify ID` |
| Underruns on one output | Its buffer too small for its wake-up jitter | `latency-mode safe`; check real-time priority in `doctor` |
| Drift that comes back | A speaker whose clock wanders | `group heal on` |
| Crackle on Bluetooth | Radio over capacity | `group codecs auto`; fewer high-rate codecs |
| Desktop silent | The outputs are held | Play into HuygenSync, or `release` |
| `cancelled` from group.add | The group changed while it opened | Add it again |
