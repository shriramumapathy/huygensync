// UNTESTED: written on Linux, never compiled locally.
// HuygenSync for Windows: the web UI in a WebView2 window, with a notification-area icon. The page is the
// same bundle the Linux daemon serves (apps/webui/dist, installed next to this program as webui\), shown
// from a local virtual host. Its API messages go through WebView2's message channel to this program, which
// carries them to and from huysync-service over the named pipe (src/api/bridge.ts is the page's end).
// Closing the window hides it; the tray menu shows it again or quits. No engine logic is here.
#include <cctype>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <WebView2.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windows.h>
#include <wrl.h>

#include "tray_model.hpp"
#include "winpipe/named_pipe_transport.hpp"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;  // the notification-area icon
constexpr UINT kPipeMessage =
    WM_APP + 2;  // lParam: a std::string* from the pipe thread, owned by the receiver
constexpr wchar_t kHost[] = L"app.huysync";

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

std::string narrow(const wchar_t* w) {
  if (!w || !*w) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  return s;
}

std::filesystem::path program_dir() {
  wchar_t buf[MAX_PATH];
  const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

std::filesystem::path data_dir() {
  PWSTR p = nullptr;
  std::filesystem::path out = program_dir();
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)))
    out = std::filesystem::path(p) / L"HuygenSync";
  CoTaskMemFree(p);
  return out;
}

// The page's messages for the service, and a wake-up for the pipe thread when there are some.
class Outbox {
 public:
  Outbox() : event_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}
  ~Outbox() { CloseHandle(event_); }
  Outbox(const Outbox&) = delete;
  Outbox& operator=(const Outbox&) = delete;
  void push(std::string m) {
    {
      const std::lock_guard lock(mutex_);
      queue_.push_back(std::move(m));
    }
    SetEvent(event_);
  }
  std::deque<std::string> take() {
    const std::lock_guard lock(mutex_);
    return std::exchange(queue_, {});
  }
  // Waits for a message from the page, at most `ms`: the pipe is read between waits.
  void wait(DWORD ms) { WaitForSingleObject(event_, ms); }
  void wake() { SetEvent(event_); }

 private:
  HANDLE event_;
  std::mutex mutex_;
  std::deque<std::string> queue_;
};

// The page's theme, for the title bar: {"huysync_bridge":"theme","scheme":"dark","caption":"#RRGGBB",
// "text":"#RRGGBB"}. Dark mode for the frame, and the caption in the theme's colours (Windows 11; older
// versions ignore the attributes they do not know).
std::optional<COLORREF> hex_colour(const std::string& m, const std::string& key) {
  const auto at = m.find("\"" + key + "\":\"#");
  if (at == std::string::npos || at + key.size() + 11 > m.size()) return std::nullopt;
  const std::string hex = m.substr(at + key.size() + 5, 6);
  for (const char c : hex) {
    if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
  }
  const auto v = std::stoul(hex, nullptr, 16);
  return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

void apply_theme(HWND window, const std::string& m) {
  if (!window) return;
  const BOOL dark = m.find("\"scheme\":\"dark\"") != std::string::npos ? TRUE : FALSE;
  DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  if (const auto c = hex_colour(m, "caption"))
    DwmSetWindowAttribute(window, 35 /* DWMWA_CAPTION_COLOR */, &*c, sizeof(*c));
  if (const auto c = hex_colour(m, "text"))
    DwmSetWindowAttribute(window, 36 /* DWMWA_TEXT_COLOR */, &*c, sizeof(*c));
}

struct App {
  HWND window = nullptr;
  ComPtr<ICoreWebView2Controller> controller;
  ComPtr<ICoreWebView2> webview;
  Outbox outbox;
  NOTIFYICONDATAW tray{};
  bool page_ready = false;
  bool pipe_open = false;
  // The tray menu: what it shows comes from the telemetry the page asked for, as on Linux (huysync-tray).
  huysync::tray::TrayModel tray_model;
  int next_tray_request = 1;
  std::jthread pipe;
};

// The window keeps a pointer to its App in its user data: the window procedure's way back to it.
App* app_of(HWND hwnd) { return reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)); }

void post_to_page(App& app, const std::string& text) {
  if (app.webview) app.webview->PostWebMessageAsString(widen(text).c_str());
}

void post_state(App& app, bool open) {
  post_to_page(app, open ? R"({"huysync_bridge":"open"})" : R"({"huysync_bridge":"closed"})");
}

// Connects to the service, forwards the page's messages, and hands every line back to the window thread.
// Reconnects every two seconds while the service is away.
void pipe_loop(const std::stop_token& stop, App& app) {
  const auto to_window = [&app](std::string s) {
    PostMessageW(app.window, kPipeMessage, 0, reinterpret_cast<LPARAM>(new std::string(std::move(s))));
  };
  while (!stop.stop_requested()) {
    auto client =
        huysync::backends::winpipe::NamedPipeClient::connect(huysync::backends::winpipe::default_pipe_name());
    if (!client) {
      app.outbox.wait(2000);
      continue;
    }
    to_window(R"({"huysync_bridge":"open"})");
    bool alive = true;
    while (alive && !stop.stop_requested()) {
      for (auto& m : app.outbox.take()) {
        if (m.find("\"huysync_bridge\"") != std::string::npos) continue;  // ours, not the service's
        if (!client->send(m)) alive = false;
      }
      for (;;) {
        auto line = client->try_receive();
        if (!line) {
          alive = false;
          break;
        }
        if (!*line) break;
        to_window(std::move(**line));
      }
      app.outbox.wait(10);
    }
    to_window(R"({"huysync_bridge":"closed"})");
  }
}

void add_tray_icon(App& app, HINSTANCE inst) {
  app.tray.cbSize = sizeof(app.tray);
  app.tray.hWnd = app.window;
  app.tray.uID = 1;
  app.tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  app.tray.uCallbackMessage = kTrayMessage;
  app.tray.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  if (!app.tray.hIcon) app.tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(app.tray.szTip, L"HuygenSync");
  Shell_NotifyIconW(NIM_ADD, &app.tray);
}

void show(App& app) {
  ShowWindow(app.window, SW_SHOW);
  ShowWindow(app.window, SW_RESTORE);
  SetForegroundWindow(app.window);
}

void tray_menu(App& app) {
  POINT p;
  GetCursorPos(&p);
  HMENU menu = CreatePopupMenu();
  for (const auto& it : app.tray_model.menu()) {
    if (it.label.empty()) {
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      continue;
    }
    UINT flags = MF_STRING;
    if (it.toggle && it.on) flags |= MF_CHECKED;
    if (!it.enabled) flags |= MF_GRAYED;
    const std::string label = it.id == huysync::tray::TrayModel::kQuit ? std::string("Quit") : it.label;
    AppendMenuW(menu, flags, static_cast<UINT_PTR>(it.id), widen(label).c_str());
  }
  SetForegroundWindow(app.window);
  const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, app.window, nullptr);
  DestroyMenu(menu);
  if (cmd == 0) return;
  const auto [req, local] = app.tray_model.activate(static_cast<int>(cmd));
  if (local == huysync::tray::Local::kOpen) show(app);
  if (local == huysync::tray::Local::kQuit) DestroyWindow(app.window);
  if (req) {
    // Ids the page never uses: their replies are kept from it (kPipeMessage).
    const huysync::api::Json m{{"jsonrpc", "2.0"},
                               {"id", "tray-" + std::to_string(app.next_tray_request++)},
                               {"method", req->method},
                               {"params", req->params}};
    app.outbox.push(huysync::api::dump(m));
  }
}

void create_webview(App& app) {
  const std::wstring user_data = (data_dir() / L"WebView2").wstring();
  CreateCoreWebView2EnvironmentWithOptions(
      nullptr, user_data.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [&app](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(hr) || !env) {
              MessageBoxW(app.window,
                          L"The WebView2 runtime is missing. Install it from "
                          L"https://developer.microsoft.com/microsoft-edge/webview2/",
                          L"HuygenSync", MB_ICONERROR);
              return S_OK;
            }
            return env->CreateCoreWebView2Controller(
                app.window, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                                [&app](HRESULT, ICoreWebView2Controller* controller) -> HRESULT {
                                  if (!controller) return S_OK;
                                  app.controller = controller;
                                  app.controller->get_CoreWebView2(&app.webview);
                                  RECT bounds;
                                  GetClientRect(app.window, &bounds);
                                  app.controller->put_Bounds(bounds);
                                  ComPtr<ICoreWebView2Settings> settings;
                                  if (SUCCEEDED(app.webview->get_Settings(&settings))) {
                                    settings->put_AreDevToolsEnabled(FALSE);
                                    settings->put_IsStatusBarEnabled(FALSE);
                                  }
                                  ComPtr<ICoreWebView2_3> wv3;
                                  if (SUCCEEDED(app.webview.As(&wv3))) {
                                    const std::wstring dir = (program_dir() / L"webui").wstring();
                                    wv3->SetVirtualHostNameToFolderMapping(
                                        kHost, dir.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY);
                                  }
                                  EventRegistrationToken token{};
                                  app.webview->add_WebMessageReceived(
                                      Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                          [&app](ICoreWebView2*,
                                                 ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                            LPWSTR text = nullptr;
                                            if (FAILED(args->TryGetWebMessageAsString(&text)) || !text)
                                              return S_OK;
                                            std::string m = narrow(text);
                                            CoTaskMemFree(text);
                                            if (m.find("\"huysync_bridge\":\"theme\"") != std::string::npos) {
                                              apply_theme(app.window, m);
                                            } else if (m.find("\"huysync_bridge\"") != std::string::npos) {
                                              app.page_ready =
                                                  true;  // a hello: tell this connection where things stand
                                              post_state(app, app.pipe_open);
                                            } else {
                                              app.outbox.push(std::move(m));
                                            }
                                            return S_OK;
                                          })
                                          .Get(),
                                      &token);
                                  app.webview->Navigate(L"https://app.huysync/index.html");
                                  return S_OK;
                                })
                                .Get());
          })
          .Get());
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  App* app = app_of(hwnd);
  switch (msg) {
    case WM_SIZE:
      if (app && app->controller) {
        RECT r;
        GetClientRect(hwnd, &r);
        app->controller->put_Bounds(r);
      }
      return 0;
    case WM_CLOSE:
      ShowWindow(hwnd, SW_HIDE);  // keeps running in the notification area
      return 0;
    case kTrayMessage:
      if (app && (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == NIN_SELECT)) show(*app);
      if (app && (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU)) tray_menu(*app);
      return 0;
    case kPipeMessage: {
      std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(lp));
      if (app) {
        if (*line == R"({"huysync_bridge":"open"})") app->pipe_open = true;
        if (*line == R"({"huysync_bridge":"closed"})") app->pipe_open = false;
        app->tray_model.set_connected(app->pipe_open);
        const auto j = huysync::api::Json::parse(*line, nullptr, false);
        if (j.is_object()) {
          if (j.value("method", "") == "telemetry")
            app->tray_model.update(j.value("params", huysync::api::Json::object()));
          const auto id = j.find("id");
          if (id != j.end() && id->is_string() && id->get<std::string>().rfind("tray-", 0) == 0)
            return 0;  // ours
        }
        post_to_page(*app, *line);
      }
      return 0;
    }
    case WM_DESTROY:
      if (app) {
        Shell_NotifyIconW(NIM_DELETE, &app->tray);
        app->pipe.request_stop();
        app->outbox.wake();
      }
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(hwnd, msg, wp, lp);
  }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show_cmd) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  App app;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = window_proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = CreateSolidBrush(RGB(27, 27, 27));
  wc.lpszClassName = L"HuygenSyncShell";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  RegisterClassExW(&wc);
  app.window = CreateWindowExW(0, wc.lpszClassName, L"HuygenSync", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                               CW_USEDEFAULT, 1280, 860, nullptr, nullptr, inst, nullptr);
  if (!app.window) return 1;
  SetWindowLongPtrW(app.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&app));
  add_tray_icon(app, inst);
  ShowWindow(app.window, show_cmd);
  create_webview(app);
  app.pipe = std::jthread([&app](const std::stop_token& st) { pipe_loop(st, app); });
  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0) > 0) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  app.pipe.request_stop();
  app.outbox.wake();
  app.pipe.join();
  CoUninitialize();
  return 0;
}
