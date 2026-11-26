// FakeFilePicker: the file chooser for tests and the simulated daemon. It answers at once, from the
// caller's thread: with the file it was given, or "cancelled" when it was given none (as if the person
// closed the dialog). It never opens anything on a screen.
// Thread-safety: pick() from any thread.
#pragma once

#include <string>

#include "huysync/api/services.hpp"

namespace huysync::backends::fake {

class FakeFilePicker final : public api::FilePicker {
 public:
  explicit FakeFilePicker(std::string path = {}) : path_(std::move(path)) {}
  void pick(const std::string& /*title*/, Kind /*kind*/,
            std::function<void(Result<std::string>)> done) override {
    ++asked;
    if (path_.empty())
      done(Error{ErrorCode::kCancelled, "no file was chosen"});
    else
      done(path_);
  }
  int asked = 0;

 private:
  std::string path_;
};

}  // namespace huysync::backends::fake
