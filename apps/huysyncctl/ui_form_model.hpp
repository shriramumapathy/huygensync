// 'huysyncctl ui', the actions of a section that have no key of their own: o opens the section's list,
// a letter or Enter picks one, and its form asks for what the method needs (field by field: Tab and
// Shift-Tab move, Enter sends, Esc closes). The reply is shown under the form. Every API method an
// interface offers is reachable this way without the ':' command line (scripts/check_parity.py).
// Pure and unit-tested; ui_view_form.cpp draws it. Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"

namespace huysync::ctl {

enum class FieldKind {
  kText,    // sent as a string; empty: left out when optional
  kNumber,  // sent as a number
  kChoice,  // one of `choices`, cycled with the left and right keys
  kJson,    // sent as the JSON typed (an object or an array)
};

struct FormField {
  std::string name;   // the parameter
  std::string label;  // what the form calls it
  FieldKind kind = FieldKind::kText;
  std::vector<std::string> choices;  // kChoice
  bool optional = false;
  std::string value;  // as typed (or the choice shown)
};

struct FormAction {
  char key = 0;        // in the section's list
  std::string label;   // "Rename the speaker"
  std::string method;  // "device.rename"
  std::vector<FormField> fields;
  bool confirm = false;  // a second Enter sends it (stopping the daemon)
};

class FormModel {
 public:
  // The section's actions: `section` is the screen's name ("Home", "Speakers", ...); `selected` is the
  // selected speaker's id, filled in where a form asks for one.
  void open_list(std::string_view section, const std::string& selected);
  // True when the key was the form's or the list's (both take every key while open).
  bool on_key(std::string_view token);
  [[nodiscard]] bool listing() const { return listing_; }
  [[nodiscard]] bool editing() const { return editing_.has_value(); }
  [[nodiscard]] bool open() const { return listing_ || editing_.has_value() || !result_.empty(); }
  [[nodiscard]] const std::vector<FormAction>& actions() const { return actions_; }
  [[nodiscard]] std::size_t picked() const { return picked_; }
  [[nodiscard]] const std::optional<FormAction>& form() const { return editing_; }
  [[nodiscard]] std::size_t field() const { return field_; }
  [[nodiscard]] bool confirming() const { return confirming_; }
  [[nodiscard]] const std::vector<std::string>& result() const { return result_; }
  [[nodiscard]] const std::string& title() const { return title_; }
  [[nodiscard]] const std::string& error() const { return error_; }

  std::vector<TuneRequest> take_requests();
  void on_reply(const TuneRequest& request, const std::string& error);
  void on_result(const TuneRequest& request, const api::Json& result);

  // Every action of every section, for the parity of the interfaces and for tests.
  static std::vector<FormAction> catalogue(std::string_view section);

 private:
  void pick(std::size_t i);
  void send();
  void close();

  std::vector<FormAction> actions_;
  bool listing_ = false;
  std::size_t picked_ = 0;
  std::optional<FormAction> editing_;
  std::size_t field_ = 0;
  bool confirming_ = false;
  std::string selected_;
  std::vector<TuneRequest> out_;
  std::optional<std::string> pending_;  // the method sent, until its reply
  std::string title_;                   // the action whose reply is shown
  std::vector<std::string> result_;     // its reply, a line each
  std::string error_;                   // why the form was not sent, or the daemon's refusal
};

}  // namespace huysync::ctl
