// The text side of DLNA / UPnP AV, testable without a network: SSDP replies, a renderer's description
// (its name and where its AVTransport and RenderingControl services answer), SOAP requests and the values
// in their replies, REL_TIME strings, and the DIDL-Lite that names the video. Everything that comes from a
// device is size-capped and read without recursion or entity expansion: a device is not trusted.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace huysync::backends::upnp {

inline constexpr std::size_t kMaxDescription = 64 * 1024;
inline constexpr std::size_t kMaxReply = 32 * 1024;

// "HTTP/1.1 200 OK\r\nLOCATION: http://...\r\n..." -> the value of one header (case-insensitive).
std::optional<std::string> ssdp_header(std::string_view reply, std::string_view name);

// The text of the first element whose local name is `name` ("RelTime" matches <RelTime> and <u:RelTime>),
// with &amp; &lt; &gt; &quot; &apos; undone. nullopt when absent.
std::optional<std::string> xml_text(std::string_view doc, std::string_view name);

struct Renderer {
  std::string name;          // friendlyName
  std::string udn;           // uuid:...
  std::string av_transport;  // control URL, absolute
  std::string rendering;     // control URL, absolute; empty: the TV cannot be muted from here
};
// A device description fetched from `location`: a MediaRenderer with an AVTransport service, or nothing.
std::optional<Renderer> parse_description(std::string_view xml, std::string_view location);

// `ref` against the base URL `base` ("http://h:p/dir/desc.xml"): absolute, root-relative or relative.
std::string resolve_url(std::string_view base, std::string_view ref);

struct HttpUrl {
  std::string host;
  int port = 80;
  std::string path;  // with the query
};
std::optional<HttpUrl> parse_http_url(std::string_view url);

// "1:02:03" or "0:00:07.250" -> seconds; nullopt for "NOT_IMPLEMENTED" or junk.
std::optional<double> parse_rel_time(std::string_view s);
// 3723.5 -> "1:02:03" (whole seconds: what renderers accept).
std::string format_rel_time(double s);

std::string xml_escape(std::string_view s);

// A SOAP request body for `action` of `service` ("AVTransport"), arguments in order.
std::string soap_body(std::string_view service, std::string_view action,
                      const std::vector<std::pair<std::string, std::string>>& args);
// The DIDL-Lite metadata for SetAVTransportURI: a video item with its title and the resource's type.
std::string didl_video(std::string_view title, std::string_view url, std::string_view mime);

}  // namespace huysync::backends::upnp
