// Keyboard shortcuts: the table every window of an interface reads its keys from (shortcuts.get), and
// changing or resetting them (shortcuts.set, shortcuts.reset). Saved in the config file when there is one;
// a `shortcuts_changed` event tells the other windows.
#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

Json table_json(const ShortcutTable& t) {
  Json actions = Json::array();
  for (const auto& a : shortcut_actions()) {
    Json j{{"id", std::string(a.id)}, {"label", std::string(a.label)}};
    if (!a.web.empty()) j["web"] = t.key(ShortcutUi::kWeb, a.id), j["default_web"] = std::string(a.web);
    if (!a.tui.empty()) j["tui"] = t.key(ShortcutUi::kTui, a.id), j["default_tui"] = std::string(a.tui);
    actions.push_back(std::move(j));
  }
  return Json{{"actions", actions}};
}

Result<Json> save(ServerContext& ctx) {
  if (ctx.services.config) {
    auto saved = ctx.services.config->set(Json{{"shortcuts", ctx.shortcuts.to_flat()}});
    if (!saved) return saved.error();
  }
  Json t = table_json(ctx.shortcuts);
  ctx.broadcast(make_event("shortcuts_changed", t));
  return t;
}

}  // namespace

void register_shortcut_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"shortcuts.get", "Every action that has a key, with its key in each interface and the default.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> { return table_json(ctx.shortcuts); });

  ex.register_method(
      {"shortcuts.set",
       "Gives an action another key in one interface. A key another action has, or one the interface keeps "
       "for "
       "itself, is refused.",
       {param::choice("ui", {"web", "tui"}), param::string("action", 32), param::string("key", 4)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const ShortcutTable before = ctx.shortcuts;
        if (auto s = ctx.shortcuts.set(*shortcut_ui_from_string(a.str("ui")), a.str("action"), a.str("key"));
            !s)
          return s.error();
        auto r = save(ctx);
        if (!r) ctx.shortcuts = before;  // not saved: not changed
        return r;
      });

  ex.register_method({"shortcuts.reset",
                      "Puts the keys of one interface (or of both) back to their defaults.",
                      {param::choice("ui", {"web", "tui"}).optional()}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto ui = a.opt_str("ui");
                       ctx.shortcuts.reset(ui ? shortcut_ui_from_string(*ui) : std::nullopt);
                       return save(ctx);
                     });
}

}  // namespace huysync::api::detail
