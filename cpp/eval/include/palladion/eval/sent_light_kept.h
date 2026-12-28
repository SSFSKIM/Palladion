// What was measured of the light that surfaces send on (sent_light.h), kept by what the measuring read: the data itself, so that
// whatever else is another in a scene costs no ray. For a process that builds one scene after another, by several jobs at once.
//
// A film whose bodies move is measured at moments that are chosen as it goes: what is kept for a state is then the frame that is asked
// for next, and with what that frame holds the next state; at the end of them stands the result.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "palladion/eval/sent_light.h"
#include "palladion/eval/watch.h"
#include "palladion/ir/hash.h"

namespace palladion::eval {

class KeptSentLight {
 public:
  /// `most`: bytes of results; past that those go that were asked for the longest ago.
  explicit KeptSentLight(std::size_t most = std::size_t(64) << 20) : most_(most) {}

  struct Next {
    std::int64_t frame = -1;                  // the one that is looked at next, or
    std::shared_ptr<const SentLight> result;  // but for its lights, its jumps and how the way between the moments goes, which are the scene's own
  };
  std::optional<Next> find(const ir::Hash& state);
  void keep(const ir::Hash& state, Next next);
  /// How a scene goes from frame to frame (watch.h), by what that was found by; the last few.
  std::shared_ptr<const SceneWatch> watched(const ir::Hash& by) const;
  void keep(const ir::Hash& by, SceneWatch watch);

  /// Held by who measures from a state on: who begins from the same one meanwhile waits here, and finds it then.
  class Turn {
   public:
    Turn(KeptSentLight& of, const ir::Hash& state);
    ~Turn();
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

   private:
    KeptSentLight& of_;
    const ir::Hash state_;
  };

  /// How many results it holds, and how often one was found; and how many watches it holds.
  struct Counts {
    std::size_t held = 0, found = 0, watches = 0;
  };
  Counts counts() const;

 private:
  struct Entry {
    Next next;
    std::size_t bytes = 0;
    std::uint64_t used = 0;
  };
  const std::size_t most_;
  mutable std::mutex mutex_;
  std::condition_variable done_;
  std::map<ir::Hash, Entry> entries_;
  std::set<ir::Hash> measured_;  // now, by somebody
  std::vector<std::pair<ir::Hash, std::shared_ptr<const SceneWatch>>> watches_;  // the last one kept at the end
  std::size_t bytes_ = 0, found_ = 0;
  std::uint64_t clock_ = 0;
};

}  // namespace palladion::eval
