// LocalAuthority's files, and the iOS profile that installs the authority.
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "huysync/util/sha256.hpp"

#if !defined(_WIN32)
#include "posix/unique_fd.hpp"
#endif
#include "tls.hpp"

namespace huysync::backends::tls {
namespace {

namespace fs = std::filesystem;

std::optional<std::string> read_file(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream s;
  s << f.rdbuf();
  return s.str();
}

// Written whole to a temporary file with `mode`, then renamed over the old one: never half a key. On
// Windows the folder's permissions (the user's own %LOCALAPPDATA%) keep it private; `mode` is for Unix.
Status write_file(const fs::path& p, std::string_view data, int mode) {
  const fs::path tmp = p.string() + ".tmp";
#if defined(_WIN32)
  (void)mode;
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(data.data(), static_cast<std::streamsize>(data.size())) || !f.flush())
      return Error{ErrorCode::kIo, "cannot write " + tmp.string()};
  }
#else
  posix::UniqueFd fd(
      ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, static_cast<mode_t>(mode)));
  if (!fd.valid()) return Error{ErrorCode::kIo, "cannot write " + tmp.string()};
  std::size_t done = 0;
  while (done < data.size()) {
    const ssize_t n = ::write(fd.get(), data.data() + done, data.size() - done);
    if (n <= 0) return Error{ErrorCode::kIo, "cannot write " + tmp.string()};
    done += static_cast<std::size_t>(n);
  }
  if (::fchmod(fd.get(), static_cast<mode_t>(mode)) != 0 || ::fsync(fd.get()) != 0)
    return Error{ErrorCode::kIo, "cannot write " + tmp.string()};
  fd = posix::UniqueFd();
#endif
  std::error_code ec;
  fs::rename(tmp, p, ec);
  if (ec) return Error{ErrorCode::kIo, "cannot replace " + p.string()};
  return ok_status();
}

// A UUID-shaped string from a digest: the profile's identifiers stay the same for the same authority.
std::string uuid_from(std::string_view seed) {
  const std::string h = util::sha256_hex(seed);
  return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" +
         h.substr(20, 12);
}

// The base64 body of a PEM block, joined into one line.
std::string pem_body(std::string_view pem) {
  std::string out;
  std::istringstream in{std::string(pem)};
  std::string line;
  while (std::getline(in, line)) {
    if (line.starts_with("-----")) continue;
    for (const char c : line) {
      if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '+' || c == '/' || c == '=') out += c;
    }
  }
  return out;
}

std::string xml_text(std::string_view s) {
  std::string out;
  for (const char c : s) {
    if (c == '&')
      out += "&amp;";
    else if (c == '<')
      out += "&lt;";
    else if (c == '>')
      out += "&gt;";
    else if (static_cast<unsigned char>(c) >= 0x20)
      out += c;
  }
  return out;
}

}  // namespace

std::string mobileconfig(std::string_view ca_cert_pem, std::string_view computer) {
  const std::string body = pem_body(ca_cert_pem);
  const std::string name = xml_text("HuygenSync on " + std::string(computer));
  return std::string(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>PayloadContent</key>
  <array>
    <dict>
      <key>PayloadCertificateFileName</key><string>huysync-local-authority.crt</string>
      <key>PayloadContent</key><data>)") +
         body + R"(</data>
      <key>PayloadDisplayName</key><string>)" +
         name + R"(</string>
      <key>PayloadIdentifier</key><string>app.huysync.authority.)" +
         uuid_from(body) + R"(</string>
      <key>PayloadType</key><string>com.apple.security.root</string>
      <key>PayloadUUID</key><string>)" +
         uuid_from("cert" + body) + R"(</string>
      <key>PayloadVersion</key><integer>1</integer>
    </dict>
  </array>
  <key>PayloadDisplayName</key><string>)" +
         name + R"(</string>
  <key>PayloadDescription</key><string>Lets this phone open HuygenSync over HTTPS on your home network.</string>
  <key>PayloadIdentifier</key><string>app.huysync.profile.)" +
         uuid_from("profile" + body) + R"(</string>
  <key>PayloadType</key><string>Configuration</string>
  <key>PayloadUUID</key><string>)" +
         uuid_from("uuid" + body) + R"(</string>
  <key>PayloadVersion</key><integer>1</integer>
</dict>
</plist>
)";
}

Result<Bundle> LocalAuthority::ensure(std::span<const std::string> ips, std::span<const std::string> names,
                                      std::string_view computer, std::int64_t now_unix) {
  std::error_code ec;
  fs::create_directories(dir_, ec);
  if (ec) return Error{ErrorCode::kIo, "cannot create " + dir_.string()};
  fs::permissions(dir_, fs::perms::owner_all, fs::perm_options::replace, ec);
  Bundle b;
  auto ca_cert = read_file(dir_ / "authority.crt");
  auto ca_key = read_file(dir_ / "authority.key");
  std::optional<CertInfo> ca_info;
  if (ca_cert && ca_key) {
    if (auto i = inspect(*ca_cert); i && i->ca && i->not_after > now_unix) ca_info = *i;
  }
  bool fresh_authority = false;
  if (!ca_info) {
    auto made = make_authority(computer, now_unix);
    if (!made) return made.error();
    if (auto s = write_file(dir_ / "authority.key", made->key_pem, 0600); !s) return s.error();
    if (auto s = write_file(dir_ / "authority.crt", made->cert_pem, 0644); !s) return s.error();
    ca_cert = made->cert_pem;
    ca_key = made->key_pem;
    auto i = inspect(*ca_cert);
    if (!i) return i.error();
    ca_info = *i;
    fresh_authority = true;
  }
  b.authority = KeyPair{*ca_cert, *ca_key};
  b.authority_info = *ca_info;
  auto cert = read_file(dir_ / "server.crt");
  auto key = read_file(dir_ / "server.key");
  bool reissue = fresh_authority || !cert || !key;
  if (!reissue) {
    const auto i = inspect(*cert);
    reissue = !i || needs_reissue(*i, ips, names, now_unix);
  }
  if (reissue) {
    auto issued = issue_server(b.authority, ips, names, now_unix);
    if (!issued) return issued.error();
    if (auto s = write_file(dir_ / "server.key", issued->key_pem, 0600); !s) return s.error();
    if (auto s = write_file(dir_ / "server.crt", issued->cert_pem, 0644); !s) return s.error();
    cert = issued->cert_pem;
    key = issued->key_pem;
  }
  b.server = KeyPair{*cert, *key};
  return b;
}

}  // namespace huysync::backends::tls
