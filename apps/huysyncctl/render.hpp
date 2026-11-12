// Human-readable output for huysyncctl. JSON output (--json) bypasses this.
#pragma once

#include <string>

#include "huysync/api/protocol.hpp"

namespace huysync::ctl {

std::string render(const std::string& method, const api::Json& result);
std::string render_dashboard(const api::Json& telemetry);

}  // namespace huysync::ctl
