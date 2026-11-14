#include "loop_source.hpp"

#include <utility>

namespace huysync::sources {

LoopSource::LoopSource(std::unique_ptr<source::AudioSource> first, Reopen reopen)
    : current_(std::move(first)), reopen_(std::move(reopen)), info_(current_->info()) {}

bool LoopSource::restart() {
  if (fresh_) return false;  // a whole pass gave nothing: stop instead of spinning
  auto next = reopen_();
  if (!next || !*next || (*next)->info().format != info_.format) return false;
  current_ = std::move(next).value();
  fresh_ = true;
  return true;
}

Result<source::SourceRead> LoopSource::read(std::span<std::byte> dst, Duration timeout) {
  source::SourceRead out;
  while (out.bytes < dst.size()) {
    auto r = current_->read(dst.subspan(out.bytes), timeout);
    if (!r) return r.error();
    out.bytes += r->bytes;
    if (r->bytes > 0) fresh_ = false;
    if (r->end_of_stream) {
      if (!restart()) {
        out.end_of_stream = true;
        break;
      }
    } else if (r->bytes == 0) {
      break;  // nothing more for now
    }
  }
  return out;
}

}  // namespace huysync::sources
