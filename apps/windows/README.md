# HuygenSync for Windows

UNTESTED: written on Linux, never compiled or run locally. The Windows CI job compiles it only if the
branch is pushed.

- `huysync-service`: the core as a Windows service (WASAPI outputs, WinRT Bluetooth), controlled over the
  named pipe `\\.\pipe\huysync-<user>`.
- `huysync-app` (`shell/main.cpp`): the desktop app. It shows the web UI (`apps/webui/dist`, copied next to
  it as `webui\`) in a WebView2 window and carries the page's API messages to and from the service over the
  named pipe; the page's end is `apps/webui/src/api/bridge.ts`, unit-tested on Linux. Closing the window
  keeps it in the notification area; the tray menu opens it again or quits. It needs the WebView2 runtime
  (part of Windows 11 and of current Windows 10 updates).

Checks a person must run on Windows: the app starts and shows the page, the page says "connected" while the
service runs and "reconnecting…" when it is stopped, every tab works, the tray icon hides and shows the
window, Quit ends the app. The installer (`packaging/windows/`) is not written; see `PROGRESS.md`.
