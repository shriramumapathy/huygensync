#include "huysync/api/protocol.hpp"

#include <string>

namespace huysync::api {
namespace {

// Rejects nesting deeper than kMaxNestingDepth before the parser builds anything. Strings are skipped so
// brackets inside them do not count.
bool nesting_ok(std::string_view s) {
  int depth = 0;
  bool in_string = false;
  bool escape = false;
  for (const char c : s) {
    if (in_string) {
      if (escape) {
        escape = false;
      } else if (c == '\\') {
        escape = true;
      } else if (c == '"') {
        in_string = false;
      }
      continue;
    }
    if (c == '"') {
      in_string = true;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxNestingDepth) return false;
    } else if (c == ']' || c == '}') {
      --depth;
    }
  }
  return true;
}

Json envelope() {
  Json j = Json::object();
  j["jsonrpc"] = "2.0";
  j["huysync"] = kProtocolVersion;
  return j;
}

}  // namespace

Result<Request> parse_request(std::string_view text, RpcError* rpc_error) {
  auto fail = [&](int code, ErrorCode ec, std::string msg) -> Result<Request> {
    Error e{ec, std::move(msg)};
    if (rpc_error) *rpc_error = RpcError{code, e};
    return e;
  };
  if (text.size() > kMaxMessageBytes)
    return fail(kInvalidRequest, ErrorCode::kOutOfRange, "message too large");
  if (!nesting_ok(text)) return fail(kInvalidRequest, ErrorCode::kOutOfRange, "message nested too deeply");
  Json j = Json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (j.is_discarded()) return fail(kParseError, ErrorCode::kParse, "malformed JSON");
  if (!j.is_object()) return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "request must be an object");
  Request r;
  if (const auto it = j.find("id"); it != j.end()) {
    if (!it->is_number_integer() && !it->is_string() && !it->is_null()) {
      return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "id must be an integer or a string");
    }
    if (it->is_string() && it->get_ref<const std::string&>().size() > 128) {
      return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "id too long");
    }
    r.id = *it;
  }
  if (const auto it = j.find("jsonrpc"); it == j.end() || *it != "2.0") {
    return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "jsonrpc must be \"2.0\"");
  }
  if (const auto it = j.find("huysync"); it != j.end()) {
    if (!it->is_number_integer() || *it != kProtocolVersion) {
      return fail(kInvalidRequest, ErrorCode::kUnsupported, "unsupported protocol version");
    }
  }
  const auto m = j.find("method");
  if (m == j.end() || !m->is_string() || m->get_ref<const std::string&>().empty() ||
      m->get_ref<const std::string&>().size() > 64) {
    return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "method must be a short string");
  }
  r.method = m->get<std::string>();
  if (const auto p = j.find("params"); p != j.end() && !p->is_null()) {
    if (!p->is_object()) return fail(kInvalidParams, ErrorCode::kInvalidArgument, "params must be an object");
    r.params = *p;
  }
  for (const auto& [key, value] : j.items()) {
    if (key != "jsonrpc" && key != "huysync" && key != "id" && key != "method" && key != "params") {
      return fail(kInvalidRequest, ErrorCode::kInvalidArgument, "unknown member in request");
    }
  }
  return r;
}

int rpc_code_for(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::kInvalidArgument:
    case ErrorCode::kOutOfRange:
      return kInvalidParams;
    case ErrorCode::kParse:
      return kParseError;
    default:
      return kServerError;
  }
}

Json make_response(const Json& id, Json result) {
  Json j = envelope();
  j["id"] = id;
  j["result"] = std::move(result);
  return j;
}

Json make_error(const Json& id, int code, const Error& error) {
  Json j = envelope();
  j["id"] = id;
  j["error"] = {{"code", code},
                {"message", error.message.empty() ? std::string(to_string(error.code)) : error.message},
                {"data", {{"kind", std::string(to_string(error.code))}}}};
  return j;
}

Json make_notification(std::string_view method, Json params) {
  Json j = envelope();
  j["method"] = std::string(method);
  j["params"] = std::move(params);
  return j;
}

Json make_event(std::string_view type, Json data) {
  if (!data.is_object()) data = Json{{"value", std::move(data)}};
  data["type"] = std::string(type);
  return make_notification("event", std::move(data));
}

std::string dump(const Json& j) { return j.dump(-1, ' ', false, Json::error_handler_t::replace); }

}  // namespace huysync::api
