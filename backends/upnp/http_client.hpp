// A small HTTP/1.1 client for talking to TVs on the home network: one request per connection, a timeout
// on every step, the reply capped in size, Content-Length, chunked or until-close bodies. Blocking: call
// it from a worker thread. POSIX; IPv4.
#pragma once

#include <string>
#include <vector>

#include "huysync/util/clock.hpp"
#include "huysync/util/result.hpp"

namespace huysync::backends::upnp {

struct HttpReply {
  int status = 0;
  std::string head;
  std::string body;
};

// `clock` measures the timeout (the daemon's clock: no code reads a system clock of its own).
Result<HttpReply> http_request(util::Clock& clock, const std::string& method, const std::string& url,
                               const std::vector<std::pair<std::string, std::string>>& headers,
                               const std::string& body, int timeout_ms, std::size_t max_bytes);

}  // namespace huysync::backends::upnp
