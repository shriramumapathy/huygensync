// Journal: the durable record of every takeover action, written before the action is made.
// Contract: push() returns only after the record is on disk (Store::write is atomic), so whatever happens
// next, a later process can read what may have been changed. A record that cannot be parsed, or that names
// anything but a well-formed action, is moved aside and reported, never acted on.
// Thread-safety: not thread-safe; the coordinator serialises access. Not real-time safe.
#pragma once

#include <string>
#include <vector>

#include "huysync/config/store.hpp"
#include "huysync/ownership/takeover_platform.hpp"

namespace huysync::ownership {

inline constexpr const char* kJournalKey = "takeover.journal";

std::string serialize_journal(const std::vector<Action>& actions);
Result<std::vector<Action>> parse_journal(std::string_view text);

class Journal {
 public:
  explicit Journal(config::Store& store) : store_(store) {}
  // Reads the record left by this or an earlier process. A missing record is an empty journal.
  Status load();
  [[nodiscard]] const std::vector<Action>& actions() const noexcept { return actions_; }
  [[nodiscard]] bool empty() const noexcept { return actions_.empty(); }
  // Appends and persists. On failure nothing is appended.
  Status push(const Action& action);
  // Removes the entry at `index` and persists. The in-memory entry is removed even if persisting fails (a
  // stale record only causes one harmless extra undo).
  Status erase(std::size_t index);

 private:
  Status persist(const std::vector<Action>& actions);
  config::Store& store_;
  std::vector<Action> actions_;
};

}  // namespace huysync::ownership
