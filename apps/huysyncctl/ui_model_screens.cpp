// UiModel: which screen is in front, the keys that change it, and moving to another zone.
#include "ui_model.hpp"

namespace huysync::ctl {

bool UiModel::on_global(std::string_view t) {
  const auto count = static_cast<int>(kUiTabs);
  // The details are Now's: Tab from them goes on from Now.
  const int at = screen_ == UiScreen::kMixer ? 0 : static_cast<int>(screen_);
  if (t == "q" || t == "\x03" || t == "\x04") {
    quit_ = true;
  } else if (t == "\t") {
    show(static_cast<UiScreen>((at + 1) % count));
  } else if (t == "\x1b[Z") {  // Shift-Tab
    show(static_cast<UiScreen>((at + count - 1) % count));
  } else if (t.size() == 1 && t[0] >= '1' && t[0] < static_cast<char>('1' + count)) {
    show(static_cast<UiScreen>(t[0] - '1'));
  } else if (t == "\x1bOP" || t == "\x1b[11~") {
    show(UiScreen::kHome);
  } else if (t == "\x1bOQ" || t == "\x1b[12~") {
    show(UiScreen::kSpeakers);
  } else if (t == "\x1bOR" || t == "\x1b[13~") {
    show(UiScreen::kSound);
  } else if (t == "\x1bOS" || t == "\x1b[14~") {
    show(UiScreen::kWatch);
  } else if (t == "\x1b[15~") {
    show(UiScreen::kRoom);
  } else if (t == "\x1b[17~") {
    show(UiScreen::kTune);
  } else if (t == "\x1b[18~") {
    show(UiScreen::kSettings);
  } else if (t == "[") {
    adjust_master(-1);
  } else if (t == "]") {
    adjust_master(1);
  } else if (t == "{") {
    adjust_master(-kFast);
  } else if (t == "}") {
    adjust_master(kFast);
  } else {
    return false;
  }
  return true;
}

void UiModel::show(UiScreen screen) {
  if (screen == screen_) return;
  screen_ = screen;
  message_.clear();
  confirm_remove_ = false;
  devices_.set_visible(screen == UiScreen::kSpeakers);
  room_.set_visible(screen == UiScreen::kRoom);
  system_.set_visible(screen == UiScreen::kSettings);
  watch_.set_visible(screen == UiScreen::kWatch);
}

std::optional<std::string> UiModel::take_zone() {
  if (auto z = command_.take_zone()) return z;
  return system_.take_zone();
}

void UiModel::enter_zone(const std::string& zone) {
  UiModel fresh;
  fresh.command_ = std::move(command_);
  fresh.zone_ = zone;
  fresh.system_.set_zone(zone);
  fresh.show(screen_);
  fresh.message_ = "zone " + zone;
  *this = std::move(fresh);
}

}  // namespace huysync::ctl
