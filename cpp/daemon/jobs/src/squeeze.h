// Whether a job's frames stand in line for memory because other programs hold the device's: what a master says of itself
// where it would otherwise only be slow.
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace palladion::daemon::jobs::detail {

class Squeeze {
 public:
  using Time = std::chrono::steady_clock::time_point;
  // `limit`: what the frame budget would give the frames; `bound`: what the system leaves of that now (gpu::Budget::bound);
  // `used`: what they hold. What there is to say: after it has lasted for kFor, again every kAgain while it does, and once when it
  // is over. A moment in which they hold little doesn't end it: kFor of them does. The job is the subject.
  std::optional<std::string> look(std::uint64_t limit, std::uint64_t bound, std::uint64_t used, Time now);
  static constexpr std::chrono::seconds kFor{2};
  static constexpr std::chrono::minutes kAgain{10};

 private:
  std::optional<Time> since_;
  Time full_{};  // when they were last seen to hold what there is, since since_
  std::optional<Time> told_;  // when it last said that the job waits; none: nothing that is not over
};

}  // namespace palladion::daemon::jobs::detail
