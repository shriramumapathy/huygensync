# HuygenSync for Windows: tray app (skeleton)

UNTESTED: written on Linux, never compiled locally. `TrayClient.*` compiles in the Windows CI job; the
XAML window is not built by CMake and has never been compiled.

A WinUI 3 desktop app that talks to `huysync-service` over the named pipe `\\.\pipe\huysync-<user>`, using
the same JSON protocol as `huysyncctl` (see `include/huysync/api/protocol.hpp`). It contains no engine
logic.

What is here:

- `TrayClient.hpp/.cpp`: the API client (request/response by id, events, telemetry), shared logic, no UI.
  It builds as part of the Windows CMake configuration.
- `MainWindow.xaml` and `MainWindow.xaml.cpp`: the window skeleton (status line, device list, calibrate
  button, sync graph placeholder).

Building the WinUI 3 project needs the Windows App SDK (NuGet `Microsoft.WindowsAppSDK`) and C++/WinRT
project tooling, which CMake does not provide. Open a new "Blank App, Packaged (WinUI 3 in Desktop)" C++
project in Visual Studio 2022, add these files and `TrayClient.*`, and link the HuygenSync include
directory. The notification-area icon uses `Shell_NotifyIconW` from the window's `HWND`.

Checks a human must run on Windows: the app starts, finds the service, lists devices, starts a calibration,
and shows telemetry updating at 10 Hz.
