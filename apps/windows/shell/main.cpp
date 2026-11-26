// UNTESTED: written on Linux, never compiled locally.
// HuygenSync for Windows: the web UI in a WebView2 window, with a notification-area icon. The page is the
// same bundle the Linux daemon serves (apps/webui/dist, installed next to this program as webui\), shown
// from a local virtual host. Its API messages go through WebView2's message channel to this program, which
// carries them to and from huysyncd over the named pipe (src/api/bridge.ts is the page's end).
// Closing the window hides it; the tray menu shows it again or quits. No engine logic is here.
//
// To feel like a Windows program (U21): the window has Windows 11's Mica backdrop where the system offers
// it (the page lets it through), the page can take Windows' accent colour, "Choose a file" opens Windows'
// own file dialog, notifications go through the notification area when the window is hidden, and the app
// starts the engine (huysyncd, no window) when none answers, so a per-user install needs
// no service and no administrator. "--hidden" starts it in the notification area (the login entry).
#include <atomic>
#include <cctype>
#include <cstdio>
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
#include <shobjidl.h>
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

void apply_theme(HWND window, const std::string& m, bool mica) {
  if (!window) return;
  const BOOL dark = m.find("\"scheme\":\"dark\"") != std::string::npos ? TRUE : FALSE;
  DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  if (mica) return;  // the backdrop shows through the caption: no colour of ours over it
  if (const auto c = hex_colour(m, "caption"))
    DwmSetWindowAttribute(window, 35 /* DWMWA_CAPTION_COLOR */, &*c, sizeof(*c));
  if (const auto c = hex_colour(m, "text"))
    DwmSetWindowAttribute(window, 36 /* DWMWA_TEXT_COLOR */, &*c, sizeof(*c));
}

struct App {
  HWND window = nullptr;
  bool mica = false;        // Windows 11's backdrop is on: the page is drawn see-through
  HANDLE engine = nullptr;  // the engine this app started, if it did
  std::atomic<bool> engine_tried{false};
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

// Windows' accent colour, as the Settings app shows it: HKCU\Software\Microsoft\Windows\DWM\AccentColor
// (0xAABBGGRR). Empty when there is none to read.
std::string system_accent() {
  DWORD v = 0;
  DWORD size = sizeof(v);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD,
                   nullptr, &v, &size) != ERROR_SUCCESS)
    return {};
  char hex[8];
  std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF);
  return hex;
}

// What the page should know about this window: Windows' accent, and whether Mica is behind it.
void post_system(App& app) {
  const huysync::api::Json m{{"huysync_bridge", "system"}, {"accent", system_accent()}, {"mica", app.mica}};
  post_to_page(app, huysync::api::dump(m));
}

// Mica (Windows 11 22H2 and later): asked for, and kept only if the system takes it. The frame is extended
// over the whole window so the backdrop is behind the page, which the page then leaves see-through.
bool enable_mica(HWND window) {
  const int mainwindow = 2;  // DWMSBT_MAINWINDOW
  if (FAILED(
          DwmSetWindowAttribute(window, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &mainwindow, sizeof(mainwindow))))
    return false;
  const MARGINS all{-1, -1, -1, -1};
  return SUCCEEDED(DwmExtendFrameIntoClientArea(window, &all));
}

// Windows' own file dialog, for "Choose a file": audio or video files first, any file as well.
std::string pick_file(HWND owner, const std::string& kind) {
  ComPtr<IFileOpenDialog> dialog;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
    return {};
  const bool video = kind == "video";
  const COMDLG_FILTERSPEC types[] = {{video ? L"Videos" : L"Sound files",
                                      video ? L"*.mkv;*.mp4;*.webm;*.mov;*.avi;*.m4v;*.ts;*.mpg"
                                            : L"*.wav;*.flac;*.mp3;*.ogg;*.opus;*.m4a;*.aac;*.aiff;*.wv"},
                                     {L"All files", L"*.*"}};
  dialog->SetFileTypes(2, types);
  dialog->SetTitle(video ? L"Choose a video" : L"Choose a file to play");
  if (FAILED(dialog->Show(owner))) return {};  // cancelled, or no dialog
  ComPtr<IShellItem> item;
  if (FAILED(dialog->GetResult(&item))) return {};
  PWSTR path = nullptr;
  if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
  std::string out = narrow(path);
  CoTaskMemFree(path);
  return out;
}

// A notification from the notification-area icon: Windows shows it as a toast.
void notify(App& app, const std::string& title, const std::string& body) {
  NOTIFYICONDATAW n = app.tray;
  n.uFlags = NIF_INFO;
  n.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
  wcsncpy_s(n.szInfoTitle, widen(title).c_str(), _TRUNCATE);
  wcsncpy_s(n.szInfo, widen(body).c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

// The engine, started by the app when none answers: huysyncd, the same daemon as on Linux (WASAPI, Windows'
// Bluetooth, the named pipe; its web server on 127.0.0.1 for the phone remote, guests and Watch's player),
// with no window. Once per run: if it cannot start, the app keeps trying to connect.
void start_engine(App& app) {
  if (app.engine_tried.exchange(true)) return;
  const std::wstring exe = (program_dir() / L"huysyncd.exe").wstring();
  std::wstring cmd = L"\"" + exe + L"\" --backend wasapi --http";
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                     &si, &pi)) {
    CloseHandle(pi.hThread);
    app.engine = pi.hProcess;
  }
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
      start_engine(app);  // none answered: start ours (once), then keep trying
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
  if (local == huysync::tray::Local::kQuit) {
    // The engine this app started stops with it, giving the outputs back; one started otherwise stays.
    if (app.engine) {
      app.outbox.push(huysync::api::dump(huysync::api::Json{{"jsonrpc", "2.0"},
                                                            {"id", "tray-quit"},
                                                            {"method", "engine.shutdown"},
                                                            {"params", huysync::api::Json::object()}}));
      WaitForSingleObject(app.engine, 5000);
    }
    DestroyWindow(app.window);
  }
  if (req) {
    // Ids the page never uses: their replies are kept from it (kPipeMessage).
    const huysync::api::Json m{{"jsonrpc", "2.0"},
                               {"id", "tray-" + std::to_string(app.next_tray_request++)},
                               {"method", req->method},
                               {"params", req->params}};
    app.outbox.push(huysync::api::dump(m));
  }
}

// The page's messages for this program, not the service: the theme, a hello, a file to choose, a
// notification. {"huysync_bridge":"pick_file","id":N,"kind":"audio"|"video"} is answered with
// {"huysync_bridge":"reply","id":N,"path":"..."} ("" when cancelled).
void on_bridge(App& app, const std::string& m) {
  const auto j = huysync::api::Json::parse(m, nullptr, false);
  if (!j.is_object()) return;
  const std::string kind = j.value("huysync_bridge", "");
  if (kind == "theme") {
    apply_theme(app.window, m, app.mica);
  } else if (kind == "hello") {
    app.page_ready = true;  // a new connection: tell it where things stand
    post_state(app, app.pipe_open);
    post_system(app);
  } else if (kind == "system?") {
    post_system(app);
  } else if (kind == "pick_file") {
    const std::string path = pick_file(app.window, j.value("kind", "audio"));
    post_to_page(app, huysync::api::dump(huysync::api::Json{
                          {"huysync_bridge", "reply"}, {"id", j.value("id", 0)}, {"path", path}}));
  } else if (kind == "notify") {
    // Only when the window is not what the person is looking at: in front, the page's toast says it.
    if (!IsWindowVisible(app.window) || GetForegroundWindow() != app.window)
      notify(app, j.value("title", "HuygenSync"), j.value("body", ""));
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
                                  ComPtr<ICoreWebView2Controller2> c2;
                                  if (app.mica && SUCCEEDED(app.controller.As(&c2))) {
                                    c2->put_DefaultBackgroundColor({0, 0, 0, 0});  // Mica shows through
                                  }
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
                                            if (m.find("\"huysync_bridge\"") != std::string::npos) {
                                              on_bridge(app, m);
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
    case WM_SETTINGCHANGE:
    case 0x0320:  // WM_DWMCOLORIZATIONCOLORCHANGED: the accent changed
      if (app) post_system(*app);
      return DefWindowProcW(hwnd, msg, wp, lp);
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
      if (app && app->engine) {
        CloseHandle(app->engine);
        app->engine = nullptr;
      }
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

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int show_cmd) {
  const bool hidden = args != nullptr && std::wstring(args).find(L"--hidden") != std::wstring::npos;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  App app;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = window_proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));  // black: Mica draws over it
  wc.lpszClassName = L"HuygenSyncShell";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  RegisterClassExW(&wc);
  app.window = CreateWindowExW(0, wc.lpszClassName, L"HuygenSync", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                               CW_USEDEFAULT, 1280, 860, nullptr, nullptr, inst, nullptr);
  if (!app.window) return 1;
  SetWindowLongPtrW(app.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&app));
  app.mica = enable_mica(app.window);
  add_tray_icon(app, inst);
  if (!hidden) ShowWindow(app.window, show_cmd);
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
