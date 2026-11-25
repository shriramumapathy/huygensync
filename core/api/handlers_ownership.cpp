// Command group: ownership (taking the outputs from the desktop and giving them back).
#include "huysync/api/params.hpp"

#include "device_opener.hpp"
#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

Json to_json(const device::OwnershipStatus& s) {
  Json headphones = Json::array();
  for (const auto& h : s.headphones) headphones.push_back(Json{{"card", h.card}, {"split", h.split}});
  return Json{{"available", true},
              {"state", std::string(device::to_string(s.state))},
              {"held", s.held},
              {"problems", s.problems},
              {"jack_route", std::string(device::to_string(s.jack_route))},
              {"headphones", headphones}};
}

}  // namespace

Json ownership_json(const ServerContext& ctx) {
  // Absent is an answer, not an error: clients show "not managed here" instead of failing.
  if (!ctx.services.ownership) {
    return Json{{"available", false},        {"state", "released"},  {"held", Json::array()},
                {"problems", Json::array()}, {"jack_route", "auto"}, {"headphones", Json::array()}};
  }
  return to_json(ctx.services.ownership->status());
}

void register_ownership_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method({"ownership.get", "What the daemon holds, and what it could not take or give back.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> { return ownership_json(ctx); });

  ex.register_method(
      {"ownership.set_jack_route",
       "Where a sound card that has both built-in speakers and a headphone jack sends its sound. They share "
       "one stream, so they are switched, not played separately: auto lets plugged-in headphones take over "
       "from the speakers. Saved, and applied to every card the daemon holds.",
       {param::choice("route", {"auto", "speakers", "headphones", "both"})}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        auto* own = ctx.services.ownership;
        if (!own) return Error{ErrorCode::kUnavailable, "this daemon does not manage device ownership"};
        const std::string route = a.str("route");
        if (ctx.services.config) {
          auto saved = ctx.services.config->set(Json{{"ownership", {{"jack_route", route}}}});
          if (!saved) return saved.error();
        }
        const Status s = own->set_jack_route(*device::jack_route_from_string(route));
        Json result = ownership_json(ctx);
        ctx.broadcast(make_event("ownership_changed", result));
        if (!s) return s.error();
        return result;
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

  ex.register_method({"ownership.takeover", "Takes the outputs from the desktop. Returns a job.", {}},
                     [submit](const Args&, const CallContext&) -> Result<Json> { return submit(true); });

  ex.register_method({"ownership.release",
                      "Empties the group and gives the outputs back to the desktop. Returns a job.",
                      {}},
                     [&ctx, submit](const Args&, const CallContext& call) -> Result<Json> {
                       if (!ctx.services.ownership) {
                         return Error{ErrorCode::kUnavailable,
                                      "this daemon does not manage device ownership"};
                       }
                       // Outputs still opening for the group are not added when they open (and are closed).
                       ++ctx.group_epoch;
                       // Nothing may be playing on a device at the moment it goes back to the desktop: the
                       // group is emptied first, here on the control thread, so every output thread is joined
                       // and every device closed.
                       for (const auto& o : ctx.engine.outputs()) {
                         if (auto s = ctx.engine.remove_output(o.id); !s) return s.error();
                         ctx.broadcast(make_event("group_changed", Json{{"removed", o.id.str()}}));
                       }
                       // A device may be opening on the opener right now: the release starts behind it, once
                       // whatever it was doing is finished and closed again.
                       if (ctx.opener != nullptr && ctx.executor != nullptr) {
                         ctx.opener->post([ex = ctx.executor, submit, respond = call.defer()] {
                           ex->post([submit, respond] { respond(submit(false)); });
                         });
                         return Json::object();
                       }
                       return submit(false);
                     });
}

}  // namespace huysync::api::detail
