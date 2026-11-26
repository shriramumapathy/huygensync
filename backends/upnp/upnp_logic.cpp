#include "upnp_logic.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace huysync::backends::upnp {

namespace {
bool iequal(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}
std::string_view trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}
std::string unescape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') {
      out.push_back(s[i]);
      continue;
    }
    const auto semi = s.find(';', i);
    if (semi == std::string_view::npos || semi - i > 6) {
      out.push_back('&');
      continue;
    }
    const auto e = s.substr(i + 1, semi - i - 1);
    if (e == "amp")
      out.push_back('&');
    else if (e == "lt")
      out.push_back('<');
    else if (e == "gt")
      out.push_back('>');
    else if (e == "quot")
      out.push_back('"');
    else if (e == "apos")
      out.push_back('\'');
    else {
      out.append(s.substr(i, semi - i + 1));  // left as it is: no other entities are expanded
    }
    i = semi;
  }
  return out;
}
}  // namespace

std::optional<std::string> ssdp_header(std::string_view reply, std::string_view name) {
  std::size_t at = 0;
  while (at < reply.size()) {
    const auto end = reply.find("\r\n", at);
    const auto line = reply.substr(at, end == std::string_view::npos ? reply.size() - at : end - at);
    const auto colon = line.find(':');
    if (colon != std::string_view::npos && iequal(trim(line.substr(0, colon)), name))
      return std::string(trim(line.substr(colon + 1)));
    if (end == std::string_view::npos) break;
    at = end + 2;
  }
  return std::nullopt;
}

std::optional<std::string> xml_text(std::string_view doc, std::string_view name) {
  std::size_t at = 0;
  while ((at = doc.find('<', at)) != std::string_view::npos) {
    const auto close = doc.find('>', at);
    if (close == std::string_view::npos) return std::nullopt;
    auto tag = doc.substr(at + 1, close - at - 1);
    at = close + 1;
    if (tag.empty() || tag[0] == '/' || tag[0] == '?' || tag[0] == '!') continue;
    const auto space = tag.find_first_of(" \t\r\n/");
    const auto full = tag.substr(0, space);
    const auto colon = full.find(':');
    const auto local = colon == std::string_view::npos ? full : full.substr(colon + 1);
    if (local != name) continue;
    if (tag.back() == '/') return std::string();  // <RelTime/>
    const std::string end = "</" + std::string(full) + ">";
    const auto stop = doc.find(end, at);
    if (stop == std::string_view::npos) return std::nullopt;
    return unescape(trim(doc.substr(at, stop - at)));
  }
  return std::nullopt;
}

std::optional<HttpUrl> parse_http_url(std::string_view url) {
  constexpr std::string_view kScheme = "http://";
  if (!url.starts_with(kScheme)) return std::nullopt;
  url.remove_prefix(kScheme.size());
  const auto slash = url.find('/');
  const auto hostport = url.substr(0, slash);
  HttpUrl u;
  u.path = slash == std::string_view::npos ? "/" : std::string(url.substr(slash));
  const auto colon = hostport.rfind(':');
  if (colon != std::string_view::npos && hostport.find(']') == std::string_view::npos) {
    int port = 0;
    const auto p = hostport.substr(colon + 1);
    const auto [ptr, ec] = std::from_chars(p.data(), p.data() + p.size(), port);
    if (ec != std::errc{} || ptr != p.data() + p.size() || port <= 0 || port > 65535) return std::nullopt;
    u.port = port;
    u.host = std::string(hostport.substr(0, colon));
  } else {
    u.host = std::string(hostport);
  }
  if (u.host.empty()) return std::nullopt;
  return u;
}

std::string resolve_url(std::string_view base, std::string_view ref) {
  if (ref.starts_with("http://") || ref.starts_with("https://")) return std::string(ref);
  const auto b = parse_http_url(base);
  if (!b) return std::string(ref);
  const std::string origin = "http://" + b->host + ":" + std::to_string(b->port);
  if (ref.starts_with('/')) return origin + std::string(ref);
  const auto dir = b->path.substr(0, b->path.rfind('/') + 1);
  return origin + dir + std::string(ref);
}

std::optional<Renderer> parse_description(std::string_view xml, std::string_view location) {
  if (xml.size() > kMaxDescription) return std::nullopt;
  const auto type = xml_text(xml, "deviceType");
  if (!type || type->find("MediaRenderer") == std::string::npos) return std::nullopt;
  Renderer r;
  r.name = xml_text(xml, "friendlyName").value_or("A TV");
  r.udn = xml_text(xml, "UDN").value_or(std::string(location));
  const std::string base = xml_text(xml, "URLBase").value_or(std::string(location));
  // Each <service> block: its type and control URL.
  std::size_t at = 0;
  while ((at = xml.find("<service>", at)) != std::string_view::npos) {
    const auto end = xml.find("</service>", at);
    if (end == std::string_view::npos) break;
    const auto block = xml.substr(at, end - at);
    at = end;
    const auto st = xml_text(block, "serviceType");
    const auto control = xml_text(block, "controlURL");
    if (!st || !control) continue;
    if (st->find(":AVTransport:") != std::string::npos) r.av_transport = resolve_url(base, *control);
    if (st->find(":RenderingControl:") != std::string::npos) r.rendering = resolve_url(base, *control);
  }
  if (r.av_transport.empty()) return std::nullopt;
  if (r.name.size() > 64) r.name.resize(64);
  return r;
}

std::optional<double> parse_rel_time(std::string_view s) {
  s = trim(s);
  int h = 0, m = 0;
  double sec = 0;
  const auto c1 = s.find(':');
  const auto c2 = s.find(':', c1 == std::string_view::npos ? 0 : c1 + 1);
  if (c1 == std::string_view::npos || c2 == std::string_view::npos) return std::nullopt;
  const auto hs = s.substr(0, c1), ms = s.substr(c1 + 1, c2 - c1 - 1), ss = s.substr(c2 + 1);
  if (std::from_chars(hs.data(), hs.data() + hs.size(), h).ec != std::errc{}) return std::nullopt;
  if (std::from_chars(ms.data(), ms.data() + ms.size(), m).ec != std::errc{}) return std::nullopt;
  if (std::from_chars(ss.data(), ss.data() + ss.size(), sec).ec != std::errc{}) return std::nullopt;
  if (h < 0 || m < 0 || m > 59 || sec < 0 || sec >= 61) return std::nullopt;
  return h * 3600.0 + m * 60.0 + sec;
}

std::string format_rel_time(double s) {
  const auto t = static_cast<long>(std::max(0.0, std::floor(s)));
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
  return buf;
}

std::string xml_escape(std::string_view s) {
  std::string out;
  for (char c : s) {
    switch (c) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      case '\'':
        out += "&apos;";
        break;
      default:
        out.push_back(c);
    }
  }
  return out;
}

std::string soap_body(std::string_view service, std::string_view action,
                      const std::vector<std::pair<std::string, std::string>>& args) {
  std::string b =
      "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
      "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
      "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:";
  b += action;
  b += " xmlns:u=\"urn:schemas-upnp-org:service:";
  b += service;
  b += ":1\">";
  for (const auto& [k, v] : args) b += "<" + k + ">" + xml_escape(v) + "</" + k + ">";
  b += "</u:";
  b += action;
  b += "></s:Body></s:Envelope>";
  return b;
}

std::string didl_video(std::string_view title, std::string_view url, std::string_view mime) {
  return "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
         "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
         "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">"
         "<item id=\"huysync-0\" parentID=\"0\" restricted=\"1\"><dc:title>" +
         xml_escape(title) +
         "</dc:title><upnp:class>object.item.videoItem</upnp:class><res protocolInfo=\"http-get:*:" +
         xml_escape(mime) + ":DLNA.ORG_OP=01;DLNA.ORG_CI=0\">" + xml_escape(url) +
         "</res></item></DIDL-Lite>";
}

}  // namespace huysync::backends::upnp
