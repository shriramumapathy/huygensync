// Room correction: measure each output's frequency response and level at the listening position, propose
// an equaliser that flattens it and gains that make every output equally loud there, apply the proposal,
// and undo it. The sweeps are mixed in after each output's chain, so what is measured is the speaker and
// the room alone; the proposal replaces the output's own equaliser and sets its gain outright.
#include <cmath>

#include "huysync/calibration/response.hpp"
#include "huysync/dsp/room_correction.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

std::vector<double> numbers(const Json& j) {
  std::vector<double> v;
  if (!j.is_array()) return v;
  for (const auto& x : j) v.push_back(x.is_number() ? x.get<double>() : 0.0);
  return v;
}

double level_of(const std::vector<double>& hz, const std::vector<double>& db) {
  calibration::Response r;
  r.ok = true;
  r.hz = hz;
  r.db = db;
  return calibration::level_db(r);
}

}  // namespace

Json room_proposal_from(const Json& report, const dsp::CorrectionConfig& config) {
  struct Fit {
    std::string id;
    std::vector<double> hz;
    std::vector<double> before;
    std::vector<double> after;
    dsp::EqSettings eq;
    double level_before = 0.0;
    double level_after = 0.0;
  };
  std::vector<Fit> fits;
  Json out = Json::array();
  for (const auto& d : report.value("devices", Json::array())) {
    const std::string id = d.value("id", std::string());
    const Json resp = d.value("response", Json::object());
    Fit f{id, numbers(resp.value("hz", Json::array())), numbers(resp.value("db", Json::array())), {}, {}, 0.0,
          0.0};
    if (f.hz.empty() || f.hz.size() != f.before.size()) {
      out.push_back(
          Json{{"id", id}, {"ok", false}, {"reason", d.value("reason", std::string("not measured"))}});
      continue;
    }
    f.eq = dsp::fit_correction(f.hz, f.before, config);
    f.after = dsp::corrected_db(f.hz, f.before, f.eq, config.rate);
    f.level_before = level_of(f.hz, f.before);
    f.level_after = level_of(f.hz, f.after);
    fits.push_back(std::move(f));
  }
  std::vector<double> levels;
  for (const auto& f : fits) levels.push_back(f.level_after);
  const auto gains = dsp::level_match(levels);
  for (std::size_t i = 0; i < fits.size(); ++i) {
    auto& f = fits[i];
    std::vector<double> after = f.after;
    for (double& v : after) v += gains[i];
    out.push_back(
        Json{{"id", f.id},
             {"ok", true},
             {"eq", eq_to_json(f.eq)},
             {"gain_db", gains[i]},
             {"level_db", f.level_before},
             {"hz", f.hz},
             {"before_db", f.before},
             {"after_db", after},
             {"deviation_before_db", dsp::deviation_db(f.hz, f.before, config.low_hz, config.high_hz)},
             {"deviation_after_db", dsp::deviation_db(f.hz, f.after, config.low_hz, config.high_hz)}});
  }
  return Json{
      {"devices", out}, {"band_hz", {config.low_hz, config.high_hz}}, {"max_boost_db", config.max_boost_db}};
}

void register_room_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"room.measure",
       "Measures each output's frequency response and level at the microphone with a wide sweep, and "
       "proposes an equaliser and gains (room.proposal). Changes nothing. Returns a job.",
       {param::array("devices", 32).optional().note("device ids; absent: the whole group"),
        param::choice("mic", {"computer", "phone"})
            .optional()
            .note("phone: the paired phone that is listening, at the seat")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.calibration) return Error{ErrorCode::kUnavailable, "calibration is not available"};
        const std::string mic = a.opt_str("mic").value_or("computer") == "phone" ? "phone" : "";
        std::vector<DeviceId> ids;
        for (const auto& d : a.opt_json("devices").value_or(Json::array())) {
          if (!d.is_string() || d.get_ref<const std::string&>().empty() ||
              d.get_ref<const std::string&>().size() > 128)
            return Error{ErrorCode::kInvalidArgument, "devices must be device ids"};
          ids.emplace_back(d.get<std::string>());
        }
        auto* cal = ctx.services.calibration;
        auto* c = &ctx;
        const JobId job = ctx.jobs->submit("room", [cal, ids, c, mic](JobContext& jc) -> Result<Json> {
          auto report = cal->measure_room(jc, ids, mic);
          if (!report) return report.error();
          Json proposal = room_proposal_from(*report, {});
          c->executor->post([c, proposal] {
            c->room_proposal = proposal;
            c->broadcast(make_event("room", Json{{"measured", true}}));
          });
          return Json{{"report", *report}, {"proposal", proposal}};
        });
        return Json{{"job", job}};
      });

  ex.register_method({"room.proposal",
                      "The last room measurement's proposal: per output the equaliser, the gain, and the "
                      "response before and as it would be after.",
                      {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.room_proposal)
                         return Error{ErrorCode::kNotFound, "the room has not been measured"};
                       return *ctx.room_proposal;
                     });

  ex.register_method({"room.apply",
                      "Applies the proposal: each measured output gets the proposed equaliser (in place of "
                      "its own) and gain. "
                      "room.undo puts back what they had.",
                      {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.room_proposal)
                         return Error{ErrorCode::kNotFound, "the room has not been measured"};
                       Json applied = Json::array();
                       for (const auto& d : ctx.room_proposal->value("devices", Json::array())) {
                         if (!d.value("ok", false)) continue;
                         const DeviceId id{d["id"].get<std::string>()};
                         const auto o = ctx.engine.output(id);
                         if (!o) continue;
                         auto eq = eq_from_json(d["eq"]);
                         if (!eq) return eq.error();
                         if (!ctx.room_undo.contains(id.str()))
                           ctx.room_undo[id.str()] = {o->params.eq, o->params.gain};
                         const auto gain =
                             static_cast<float>(std::pow(10.0, d["gain_db"].get<double>() / 20.0));
                         auto r = update_params(ctx, id, [&](dsp::ChainParams& p) {
                           p.eq = *eq;
                           p.gain = gain;
                         });
                         if (!r) return r.error();
                         applied.push_back(id.str());
                       }
                       ctx.broadcast(make_event("room", Json{{"applied", applied}}));
                       return Json{{"applied", applied}};
                     });

  ex.register_method(
      {"room.undo", "Puts back the equalisers and gains the outputs had before room.apply.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        Json restored = Json::array();
        for (const auto& [id, before] : ctx.room_undo) {
          const auto& [eq, gain] = before;
          if (update_params(ctx, DeviceId{id}, [&](dsp::ChainParams& p) {
                p.eq = eq;
                p.gain = gain;
              }))
            restored.push_back(id);
        }
        ctx.room_undo.clear();
        ctx.broadcast(make_event("room", Json{{"undone", restored}}));
        return Json{{"restored", restored}};
      });
}

}  // namespace huysync::api::detail
