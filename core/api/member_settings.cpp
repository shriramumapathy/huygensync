// One member of the group as it is written down: in a profile, and in the list of outputs the group has
// had (what an output that appears again joins with).
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

Error invalid(const char* what, const Error& e) {
  return Error{ErrorCode::kCorrupt, std::string("member ") + what + " is invalid: " + e.message};
}

}  // namespace

dsp::MixSettings mix_from(const Args& a) {
  dsp::MixSettings m;
  m.ll = static_cast<float>(a.num("ll"));
  m.lr = static_cast<float>(a.num("lr"));
  m.rl = static_cast<float>(a.num("rl"));
  m.rr = static_cast<float>(a.num("rr"));
  return m;
}

Json member_to_json(const ServerContext& ctx, const engine::OutputStatus& o) {
  Json m{{"id", o.id.str()},
         {"name", o.name},
         {"gain", o.params.gain},
         {"muted", o.params.muted},
         {"trim_ms", to_ms(ctx.offsets.trim(o.id))},
         {"eq", eq_to_json(o.params.eq)},
         {"hearing", eq_to_json(o.params.hearing)},
         {"crossover", crossover_to_json(o.params.crossover)}};
  if (o.params.upmix.part != dsp::UpmixPart::kNone)
    m["upmix"] = std::string(dsp::to_string(o.params.upmix.part));
  add_mix(m, o.params.mix);  // solo and the equaliser bypass are for the moment and are not saved
  return m;
}

Result<MemberSettings> member_from_json(const Json& member) {
  ParamReader mr(member);
  const auto id = mr.device_id();
  const auto name = mr.string("name", 256, false);  // members saved before P4 have none
  const auto gain = mr.number("gain", 0.0, Gain::kMaxLinear);
  const auto muted = mr.boolean("muted");
  // Members saved before the matrix existed have only the route.
  const auto route = mr.choice("route", {"stereo", "left", "right", "mono", "custom"});
  const auto matrix = mr.object("matrix", false);
  const auto balance = mr.number("balance", -1.0, 1.0, false);
  const auto inverted = mr.boolean("inverted", false);
  const auto trim = mr.number("trim_ms", -to_ms(sync::kMaxTrim), to_ms(sync::kMaxTrim));
  const auto eq = mr.array("eq", dsp::kMaxEqBands);
  const auto crossover = mr.object("crossover", false);
  const auto hearing = mr.array("hearing", dsp::kMaxEqBands, false);  // members saved before P17 have none
  const auto upmix = mr.choice("upmix", {"none", "front", "centre", "rear"}, false);  // P26
  if (auto s = mr.finish(); !s) return Error{ErrorCode::kCorrupt, "member is invalid: " + s.error().message};
  auto eqs = eq_from_json(*eq);
  if (!eqs) return invalid("EQ", eqs.error());
  MemberSettings out;
  out.id = *id;
  out.name = name.value_or(id->str());
  out.trim = from_ms(*trim);
  dsp::ChainParams& p = out.params;
  p.gain = static_cast<float>(*gain);
  p.muted = *muted;
  if (matrix) {
    const auto coeffs = check(matrix_fields(), *matrix);
    if (!coeffs) return invalid("matrix", coeffs.error());
    p.mix = mix_from(*coeffs);
  } else if (const auto preset = dsp::route_mode_from_string(*route)) {
    p.mix = dsp::mix_preset(*preset);
  } else {
    return Error{ErrorCode::kCorrupt, "member has a custom route and no matrix"};
  }
  if (upmix) p.upmix.part = *dsp::upmix_part_from_string(*upmix);
  p.mix.balance = static_cast<float>(balance.value_or(0.0));
  p.mix.inverted = inverted.value_or(false);
  if (auto s = dsp::validate(p.mix); !s) return invalid("matrix", s.error());
  p.eq = *eqs;
  if (hearing) {
    auto h = eq_from_json(*hearing);
    if (!h) return invalid("hearing EQ", h.error());
    p.hearing = *h;
  }
  if (crossover) {
    const auto fields = check(crossover_fields(), *crossover);
    if (!fields) return invalid("crossover", fields.error());
    p.crossover = crossover_from(*fields, {});
    if (auto s = dsp::validate(p.crossover); !s) return invalid("crossover", s.error());
  }
  return out;
}

}  // namespace huysync::api::detail
