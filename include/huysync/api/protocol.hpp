// The control protocol: JSON messages modelled on JSON-RPC 2.0, with a protocol version field.
//   request:   {"jsonrpc":"2.0","huysync":1,"id":<int|string>,"method":"output.set_gain","params":{...}}
//   response:  {"jsonrpc":"2.0","huysync":1,"id":...,"result":...}
//   error:
//   {"jsonrpc":"2.0","huysync":1,"id":...,"error":{"code":-32602,"message":"...","data":{"kind":"out_of_range"}}}
//   event:     {"jsonrpc":"2.0","huysync":1,"method":"event","params":{"type":"device_state",...}}
//   telemetry: {"jsonrpc":"2.0","huysync":1,"method":"telemetry","params":{...}}
// Contract: parse_request() never throws and rejects oversized, too deeply nested, malformed or
// wrongly-typed messages before anything else sees them. dump() always produces valid JSON: strings are
// escaped by the library, and invalid UTF-8 from devices is replaced, never passed through (finding 4).
// Thread-safety: pure functions. Not real-time safe.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "huysync/util/result.hpp"

namespace huysync::api {

using Json = nlohmann::json;

inline constexpr int kProtocolVersion = 1;
inline constexpr std::size_t kMaxMessageBytes = 1 << 20;
inline constexpr int kMaxNestingDepth = 32;

// JSON-RPC error codes.
inline constexpr int kParseError = -32700;
inline constexpr int kInvalidRequest = -32600;
inline constexpr int kMethodNotFound = -32601;
inline constexpr int kInvalidParams = -32602;
inline constexpr int kServerError = -32000;

struct Request {
  Json id;  // null for notifications
  std::string method;
  Json params = Json::object();
};

struct RpcError {
  int code = kServerError;
  Error error;
};

// Parses and structurally validates one request.
Result<Request> parse_request(std::string_view text, RpcError* rpc_error = nullptr);

Json make_response(const Json& id, Json result);
Json make_error(const Json& id, int code, const Error& error);
// The RPC code for an application error.
int rpc_code_for(ErrorCode code) noexcept;
Json make_notification(std::string_view method, Json params);
Json make_event(std::string_view type, Json data);

// Compact serialisation that never throws: invalid UTF-8 is replaced with U+FFFD.
std::string dump(const Json& j);

}  // namespace huysync::api
