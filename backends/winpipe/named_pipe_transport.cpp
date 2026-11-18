// UNTESTED: written on Linux, never compiled locally.
#include "named_pipe_transport.hpp"

// Windows headers depend on each other's order; keep the formatter from sorting them.
// clang-format off
#include <windows.h>
#include <lmcons.h>
#include <sddl.h>
// clang-format on

#include <atomic>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "huysync/api/protocol.hpp"

namespace huysync::backends::winpipe {

std::string default_pipe_name() {
  char user[UNLEN + 1] = {};
  DWORD n = sizeof(user);
  GetUserNameA(user, &n);
  return std::string("\\\\.\\pipe\\huysync-") + user;
}

namespace {
// A security descriptor allowing only the current user (and SYSTEM, for the service host).
struct Security {
  SECURITY_ATTRIBUTES attrs{};
  PSECURITY_DESCRIPTOR sd = nullptr;
  bool init() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    std::vector<BYTE> buf(256);
    DWORD len = 0;
    const bool ok =
        GetTokenInformation(token, TokenUser, buf.data(), static_cast<DWORD>(buf.size()), &len) != 0;
    CloseHandle(token);
    if (!ok) return false;
    LPSTR sid = nullptr;
    if (!ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &sid)) return false;
    const std::string sddl = std::string("D:P(A;;GA;;;") + sid + ")(A;;GA;;;SY)";
    LocalFree(sid);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr))
      return false;
    attrs.nLength = sizeof(attrs);
    attrs.lpSecurityDescriptor = sd;
    return true;
  }
  ~Security() {
    if (sd != nullptr) LocalFree(sd);
  }
};
}  // namespace

struct NamedPipeTransport::Impl {
  struct Conn {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    OVERLAPPED read_ov{};
    char buf[4096];
    std::string in;
    std::deque<std::string> out;
    bool closing = false;
  };
  std::string name;
  api::TransportSink* sink = nullptr;
  Security security;
  HANDLE wake = nullptr;
  std::mutex mutex;
  std::map<api::ClientId, Conn> conns;
  api::ClientId next = 1;
  std::jthread thread;

  HANDLE new_instance() {
    return CreateNamedPipeA(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                            PIPE_UNLIMITED_INSTANCES, 64 * 1024, 64 * 1024, 0, &security.attrs);
  }

  void loop(const std::stop_token& st) {
    HANDLE listening = new_instance();
    OVERLAPPED accept_ov{};
    accept_ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    ConnectNamedPipe(listening, &accept_ov);
    while (!st.stop_requested()) {
      std::vector<HANDLE> handles{wake, accept_ov.hEvent};
      std::vector<api::ClientId> ids;
      {
        const std::lock_guard lock(mutex);
        for (auto& [id, c] : conns) {
          handles.push_back(c.read_ov.hEvent);
          ids.push_back(id);
        }
      }
      const DWORD r = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, 100);
      if (r == WAIT_OBJECT_0 + 1) {  // a client connected
        const api::ClientId id = next++;
        {
          const std::lock_guard lock(mutex);
          Conn& c = conns[id];
          c.pipe = listening;
          c.read_ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
          ReadFile(c.pipe, c.buf, sizeof(c.buf), nullptr, &c.read_ov);
        }
        sink->on_open(id);
        listening = new_instance();
        ResetEvent(accept_ov.hEvent);
        ConnectNamedPipe(listening, &accept_ov);
      } else if (r >= WAIT_OBJECT_0 + 2 && r < WAIT_OBJECT_0 + handles.size()) {
        const api::ClientId id = ids[r - WAIT_OBJECT_0 - 2];
        std::vector<std::string> msgs;
        bool dead = false;
        {
          const std::lock_guard lock(mutex);
          Conn& c = conns[id];
          DWORD got = 0;
          if (!GetOverlappedResult(c.pipe, &c.read_ov, &got, FALSE) || got == 0) {
            dead = true;
          } else {
            c.in.append(c.buf, got);
            for (auto nl = c.in.find('\n'); nl != std::string::npos; nl = c.in.find('\n')) {
              msgs.push_back(c.in.substr(0, nl));
              c.in.erase(0, nl + 1);
            }
            if (c.in.size() > api::kMaxMessageBytes) dead = true;
            ResetEvent(c.read_ov.hEvent);
            if (!dead) ReadFile(c.pipe, c.buf, sizeof(c.buf), nullptr, &c.read_ov);
          }
        }
        for (auto& m : msgs) sink->on_message(id, std::move(m));
        if (dead) drop(id);
      }
      flush();
    }
    CloseHandle(listening);
    CloseHandle(accept_ov.hEvent);
  }

  void flush() {
    std::vector<api::ClientId> dead;
    {
      const std::lock_guard lock(mutex);
      for (auto& [id, c] : conns) {
        while (!c.out.empty()) {
          DWORD wrote = 0;
          // Replies are small; a blocking write on this pipe instance is bounded by the pipe buffer.
          if (!WriteFile(c.pipe, c.out.front().data(), static_cast<DWORD>(c.out.front().size()), &wrote,
                         nullptr)) {
            c.closing = true;
            break;
          }
          c.out.pop_front();
        }
        if (c.closing && c.out.empty()) dead.push_back(id);
      }
    }
    for (auto id : dead) drop(id);
  }

  void drop(api::ClientId id) {
    {
      const std::lock_guard lock(mutex);
      auto it = conns.find(id);
      if (it == conns.end()) return;
      CancelIo(it->second.pipe);
      DisconnectNamedPipe(it->second.pipe);
      CloseHandle(it->second.pipe);
      CloseHandle(it->second.read_ov.hEvent);
      conns.erase(it);
    }
    sink->on_close(id);
  }
};

NamedPipeTransport::NamedPipeTransport(std::string name) : impl_(std::make_unique<Impl>()) {
  impl_->name = std::move(name);
}
NamedPipeTransport::~NamedPipeTransport() { stop(); }

Status NamedPipeTransport::start(api::TransportSink& sink) {
  impl_->sink = &sink;
  if (!impl_->security.init())
    return Error{ErrorCode::kPermission, "cannot build the pipe's security descriptor"};
  impl_->wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  impl_->thread = std::jthread([this](const std::stop_token& st) { impl_->loop(st); });
  return ok_status();
}

void NamedPipeTransport::stop() {
  if (!impl_ || !impl_->thread.joinable()) return;
  impl_->thread.request_stop();
  SetEvent(impl_->wake);
  impl_->thread.join();
  std::vector<api::ClientId> ids;
  {
    const std::lock_guard lock(impl_->mutex);
    for (auto& [id, c] : impl_->conns) ids.push_back(id);
  }
  for (auto id : ids) impl_->drop(id);
  CloseHandle(impl_->wake);
}

bool NamedPipeTransport::send(api::ClientId client, std::string message) {
  {
    const std::lock_guard lock(impl_->mutex);
    auto it = impl_->conns.find(client);
    if (it == impl_->conns.end()) return false;
    it->second.out.push_back(std::move(message) + "\n");
  }
  SetEvent(impl_->wake);
  return true;
}

void NamedPipeTransport::close(api::ClientId client) {
  {
    const std::lock_guard lock(impl_->mutex);
    auto it = impl_->conns.find(client);
    if (it != impl_->conns.end()) it->second.closing = true;
  }
  SetEvent(impl_->wake);
}

Result<NamedPipeClient> NamedPipeClient::connect(const std::string& name) {
  if (!WaitNamedPipeA(name.c_str(), 2000))
    return Error{ErrorCode::kUnavailable, "the HuygenSync service is not running"};
  HANDLE h = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return Error{ErrorCode::kUnavailable, "cannot open the control pipe"};
  NamedPipeClient c;
  c.handle_ = h;
  return c;
}

NamedPipeClient::NamedPipeClient(NamedPipeClient&& o) noexcept
    : handle_(std::exchange(o.handle_, nullptr)), buffer_(std::move(o.buffer_)) {}
NamedPipeClient& NamedPipeClient::operator=(NamedPipeClient&& o) noexcept {
  std::swap(handle_, o.handle_);
  buffer_ = std::move(o.buffer_);
  return *this;
}
NamedPipeClient::~NamedPipeClient() {
  if (handle_ != nullptr) CloseHandle(static_cast<HANDLE>(handle_));
}

Status NamedPipeClient::send(const std::string& message) {
  const std::string line = message + "\n";
  DWORD wrote = 0;
  if (!WriteFile(static_cast<HANDLE>(handle_), line.data(), static_cast<DWORD>(line.size()), &wrote,
                 nullptr)) {
    return Error{ErrorCode::kIo, "write to the control pipe failed"};
  }
  return ok_status();
}

Result<std::string> NamedPipeClient::receive(Duration) {
  // Blocking read; the service always answers or closes the pipe.
  for (;;) {
    if (const auto nl = buffer_.find('\n'); nl != std::string::npos) {
      std::string m = buffer_.substr(0, nl);
      buffer_.erase(0, nl + 1);
      return m;
    }
    char buf[4096];
    DWORD got = 0;
    if (!ReadFile(static_cast<HANDLE>(handle_), buf, sizeof(buf), &got, nullptr) || got == 0) {
      return Error{ErrorCode::kDisconnected, "the service closed the pipe"};
    }
    buffer_.append(buf, got);
    if (buffer_.size() > api::kMaxMessageBytes) return Error{ErrorCode::kOutOfRange, "reply too large"};
  }
}

Result<std::optional<std::string>> NamedPipeClient::try_receive() {
  for (;;) {
    if (const auto nl = buffer_.find('\n'); nl != std::string::npos) {
      std::string m = buffer_.substr(0, nl);
      buffer_.erase(0, nl + 1);
      return std::optional<std::string>(std::move(m));
    }
    DWORD available = 0;
    if (!PeekNamedPipe(static_cast<HANDLE>(handle_), nullptr, 0, nullptr, &available, nullptr)) {
      return Error{ErrorCode::kDisconnected, "the service closed the pipe"};
    }
    if (available == 0) return std::optional<std::string>();
    char buf[4096];
    DWORD got = 0;
    const DWORD want = available < sizeof(buf) ? available : static_cast<DWORD>(sizeof(buf));
    if (!ReadFile(static_cast<HANDLE>(handle_), buf, want, &got, nullptr) || got == 0) {
      return Error{ErrorCode::kDisconnected, "the service closed the pipe"};
    }
    buffer_.append(buf, got);
    if (buffer_.size() > api::kMaxMessageBytes) return Error{ErrorCode::kOutOfRange, "reply too large"};
  }
}

}  // namespace huysync::backends::winpipe
