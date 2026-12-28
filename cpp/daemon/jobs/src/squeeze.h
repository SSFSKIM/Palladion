// What a job says of itself where other programs hold the GPU's memory. Squeeze: whether a job's frames stand in line for memory because other programs hold the device's: what a master says of itself
// where it would otherwise only be slow.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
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

// Where not one frame fits what the others leave, the loop asks again and again, and in the end gives the job up.
class Crowded {
 public:
  using Time = std::chrono::steady_clock::time_point;
  struct Wait {  // bytes: what a frame was refused, what others hold, what the GPU has; how long the job asks in all
    std::uint64_t needs = 0, others = 0, all = 0;
    std::chrono::seconds most{};
    bool operator==(const Wait&) const = default;
  };
  // `who`: who the others are, asked for only where it is said. At once, again every kAgain while it lasts, and once when it is
  // over. The job is the subject.
  std::optional<std::string> look(const std::optional<Wait>& wait, const std::function<std::string()>& who, Time now);
  // What the last look said of the wait, for a job that was given up; empty: it never waited.
  std::string gave_up() const;
  static constexpr std::chrono::minutes kAgain{1};

 private:
  std::optional<Wait> last_;
  std::string who_;
  std::optional<Time> told_;
};

// The largest holders of the GPU's memory beside this process, as the NVIDIA driver tells: "python3 (pid 41) 9.5 GB, ...";
// empty where it doesn't. `uuid`: the GPU (gpu::ExportFacts).
std::string holders(const std::array<std::uint8_t, 16>& uuid);

}  // namespace palladion::daemon::jobs::detail
