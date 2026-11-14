#include "huysync/ownership/journal.hpp"

#include <nlohmann/json.hpp>

namespace huysync::ownership {

namespace {
using Json = nlohmann::json;
constexpr int kVersion = 1;
constexpr std::size_t kMaxActions = 256;  // far more than any machine has cards and speakers
}  // namespace

std::string serialize_journal(const std::vector<Action>& actions) {
  Json list = Json::array();
  for (const auto& a : actions) {
    Json e{{"kind", to_string(a.kind)}, {"target", a.target}};
    if (!a.detail.empty()) e["detail"] = a.detail;
    list.push_back(std::move(e));
  }
  return Json{{"version", kVersion}, {"actions", std::move(list)}}.dump(2) + "\n";
}

Result<std::vector<Action>> parse_journal(std::string_view text) {
  const Json j = Json::parse(text, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return Error{ErrorCode::kCorrupt, "takeover record is not JSON"};
  const auto version = j.find("version");
  if (version == j.end() || !version->is_number_integer() || version->get<int>() != kVersion) {
    return Error{ErrorCode::kCorrupt, "takeover record has an unknown version"};
  }
  const auto list = j.find("actions");
  if (list == j.end() || !list->is_array() || list->size() > kMaxActions) {
    return Error{ErrorCode::kCorrupt, "takeover record has no action list"};
  }
  std::vector<Action> actions;
  for (const auto& e : *list) {
    if (!e.is_object() || !e.contains("kind") || !e["kind"].is_string() || !e.contains("target") ||
        !e["target"].is_string()) {
      return Error{ErrorCode::kCorrupt, "takeover record has a malformed action"};
    }
    const auto kind = action_kind_from_string(e["kind"].get<std::string>());
    if (!kind) return Error{ErrorCode::kCorrupt, "takeover record names an unknown action"};
    Action a{*kind, e["target"].get<std::string>()};
    if (const auto detail = e.find("detail"); detail != e.end()) {
      if (!detail->is_string()) return Error{ErrorCode::kCorrupt, "takeover record has a malformed action"};
      a.detail = detail->get<std::string>();
    }
    if (!is_valid_action(a)) return Error{ErrorCode::kCorrupt, "takeover record has an invalid target"};
    actions.push_back(std::move(a));
  }
  return actions;
}

Status Journal::load() {
  actions_.clear();
  auto text = store_.read(kJournalKey);
  if (!text) {
    if (text.error().code == ErrorCode::kNotFound) return {};
    return text.error();
  }
  auto parsed = parse_journal(*text);
  if (!parsed) {
    // Kept for inspection as takeover.journal.corrupt; never acted on.
    (void)store_.quarantine(kJournalKey);
    return parsed.error();
  }
  actions_ = std::move(*parsed);
  return {};
}

Status Journal::persist(const std::vector<Action>& actions) {
  if (actions.empty()) {
    auto s = store_.remove(kJournalKey);
    if (!s && s.error().code == ErrorCode::kNotFound) return {};
    return s;
  }
  return store_.write(kJournalKey, serialize_journal(actions));
}

Status Journal::push(const Action& action) {
  if (!is_valid_action(action)) return Error{ErrorCode::kInvalidArgument, "invalid takeover action"};
  if (actions_.size() >= kMaxActions) return Error{ErrorCode::kOutOfRange, "takeover record is full"};
  auto next = actions_;
  next.push_back(action);
  if (auto s = persist(next); !s) return s;
  actions_ = std::move(next);
  return {};
}

Status Journal::erase(std::size_t index) {
  if (index >= actions_.size()) return Error{ErrorCode::kOutOfRange, "no such takeover record entry"};
  actions_.erase(actions_.begin() + static_cast<std::ptrdiff_t>(index));
  return persist(actions_);
}

}  // namespace huysync::ownership
