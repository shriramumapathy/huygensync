// Command group: ownership (taking the outputs from the desktop and giving them back).
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

Json to_json(const device::OwnershipStatus& s) {
  return Json{{"available", true},
              {"state", std::string(device::to_string(s.state))},
              {"held", s.held},
              {"problems", s.problems}};
}

}  // namespace

void register_ownership_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("ownership.get", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    // Absent is an answer, not an error: clients show "not managed here" instead of failing.
    if (!ctx.services.ownership) {
      return Json{
          {"available", false}, {"state", "released"}, {"held", Json::array()}, {"problems", Json::array()}};
    }
    return to_json(ctx.services.ownership->status());
  });

  // Both can take seconds (the session manager restarts, speakers reconnect), so they run as jobs.
  auto submit = [&ctx](bool take) -> Result<Json> {
    auto* own = ctx.services.ownership;
    if (!own) return Error{ErrorCode::kUnavailable, "this daemon does not manage device ownership"};
    auto* c = &ctx;
    return Json{{"job", ctx.jobs->submit(take ? "takeover" : "release", [own, c, take](JobContext& job) {
                   job.progress(0.1, take ? "taking the outputs over" : "giving the outputs back");
                   const Status done = take ? own->take_over() : own->release();
                   Json result = to_json(own->status());
                   c->executor->post([c, result] { c->broadcast(make_event("ownership_changed", result)); });
                   if (!done) return Result<Json>(done.error());
                   return Result<Json>(std::move(result));
                 })}};
  };

  ex.register_method("ownership.takeover", [submit](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    return submit(true);
  });

  ex.register_method("ownership.release", [&ctx, submit](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.ownership) {
      return Error{ErrorCode::kUnavailable, "this daemon does not manage device ownership"};
    }
    // Nothing may be playing on a device at the moment it goes back to the desktop: the group is emptied
    // first, here on the control thread, so every output thread is joined and every device closed.
    for (const auto& o : ctx.engine.outputs()) {
      if (auto s = ctx.engine.remove_output(o.id); !s) return s.error();
      ctx.broadcast(make_event("group_changed", Json{{"removed", o.id.str()}}));
    }
    return submit(false);
  });
}

}  // namespace huysync::api::detail
