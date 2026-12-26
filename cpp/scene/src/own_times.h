// When what a node with time of its own shows changes, in the scene's time (package.fbs Node.shown_frame, Node.own_time;
// eval's own_time.h). What makes a step vary is known in the time of its node: a clip's start, a table's samples. A frame
// of the scene shows some of that time, a drawing that is held one instant of it; so a change is where a frame, or the
// step from one frame to the next, passes over one.
#pragma once
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "own_time.h"
#include "scene_impl.h"
#include "time_changes.h"

namespace palladion::scene::detail {
using eval::TimeChange;

/// Changes by whose time they are in: the scene's, and that of each domain (scene_impl.h TimeDomain).
struct ChangesByTime {
  std::vector<TimeChange> scene;
  std::vector<std::vector<TimeChange>> own;  // by domain, [0] unused; empty in a package without domains
  std::vector<char> whenever;                // by domain: something changes whenever its time does
  void clear();
};

class OwnTimes {
 public:
  /// Half-open spans in Flicks, ascending and apart (Varies::Frames).
  using Spans = std::vector<std::pair<std::int64_t, std::int64_t>>;

  explicit OwnTimes(const eval::SceneEvaluator::Impl& e);
  bool none() const { return shown_.empty(); }
  std::size_t domains() const { return shown_.size(); }
  ChangesByTime found() const;  // an empty one

  /// What of domain `d`'s time the scene shows at all.
  const eval::TimeSpan& ever(std::uint32_t d) const { return ever_[d]; }
  /// Whether domain `d` stands at one instant all through frames `f0` to `f1`, or they are one frame.
  bool rests(std::uint32_t d, std::int64_t f0, std::int64_t f1) const;
  /// `changes`' domains' changes joined to its scene's, which are left sorted and disjoint.
  void into_scene(ChangesByTime& changes) const;
  /// When the scene shows an instant of domain `d`'s time in one of `spans`: whole frames.
  Spans when(std::uint32_t d, const Spans& spans) const;

 private:
  eval::FrameGrid grid_;
  // By domain, by frame, and last what every frame past the scene's end shows together: one may be asked for.
  std::vector<std::vector<eval::TimeSpan>> shown_;
  std::vector<std::vector<std::uint32_t>> rests_from_;  // by domain, by frame that stands at one instant: the first of those before it that stand there
  std::vector<eval::TimeSpan> ever_;
};

/// `changes` in order of time, those that touch made one.
void join(std::vector<TimeChange>& changes);

}  // namespace palladion::scene::detail
