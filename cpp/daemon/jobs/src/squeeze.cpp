#include "squeeze.h"

#include <cstdio>

namespace palladion::daemon::jobs::detail {

namespace {
std::string gb(std::uint64_t bytes) {
  char s[24];
  std::snprintf(s, sizeof s, "%.1f", double(bytes) / 1e9);
  return s;
}
}  // namespace

std::optional<std::string> Squeeze::look(std::uint64_t limit, std::uint64_t bound, std::uint64_t used, Time now) {
  // A device that others use a little leaves less than the limit too. Under half of it something large is there; and it is
  // over only with some more than half, so that a figure that wavers is told once.
  if (bound >= limit / 2 + (told_ ? limit / 8 : 0)) {
    since_.reset();
    if (!told_) return {};
    told_.reset();
    return "goes on: its frames have " + gb(bound) + " GB of the GPU's memory";
  }
  // Small frames may need no more than there is. Where another of the same size has no room, more than half is in use; but
  // not at every moment, since a frame larger than the bound begins only when no other holds any.
  if (used > bound / 2) {
    full_ = now;
    if (!since_) since_ = now;
  } else if (now - full_ >= kFor) {
    since_.reset();
  }
  if (!since_ || now - *since_ < kFor || (told_ && now - *told_ < kAgain)) return {};
  const bool again = told_.has_value();
  told_ = now;
  return std::string(again ? "still " : "") + "waits for memory: other programs hold so much of the GPU's that its frames share " +
         gb(bound) + " GB, not " + gb(limit) + ", and fewer are drawn at once";
}

}  // namespace palladion::daemon::jobs::detail
