// Which key views a frame's light from all round is found in (description.h, Around): a function of the opened scene
// alone, so that a frame says the same whoever describes it and whichever frames were asked for.
//
// The scene's time is cut into stretches. Within one, a surface is still where nothing changes its place, its shape, its
// opacity or whether it is shown; every key view of the stretch holds those and no others. A cut where things start or
// stop changing costs key views on both sides of it, and none there costs the rays of what changes, in every frame of
// the longer stretch. So the cuts are those with the least of both, a cut being worth `rest` frames of one thing.
//
// Within a stretch there is a key view where the camera starts to move, one where it stops, and between them one wherever
// it has gone far enough: what neither of a frame's two shows grows with the way between them and is asked again in every
// frame, while a key view is asked once in as many frames as they are apart, so that their sum is least where frames
// times way is a constant. The way counts in distances of what is seen: that of the still things from the camera, each by
// how much of all round it could cover.
//
// Times count in sixtieths of a second, whatever the scene's rate.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "program.h"

namespace palladion::scene::detail {

struct AroundRules {
  double way = 4;      // frames times distances from one key view to the next
  double turn = 25;    // degrees
  double lens = 1.25;  // how much wider or narrower
  double most = 64;    // frames
  /// The fewest frames from one key view to the next, whatever changes: a key view costs many times a frame. What a frame shows
  /// that no key view of it does, it asks for itself. The first frame of a rest that lasts as long has one, in place of one
  /// that a move has put just before it, and a cut has two, right before and after it, unless another cut is as near.
  std::int64_t least = 12;
  double jump = .25;   // distances from one frame to the next that are a cut; or half of `turn`
  double rest = 12;    // the frames of one changing thing that a cut in time is worth
  double reach = 1.2;  // Around::reach, metres
  double loose = 30;   // the frames in which what moves passes from one manner of taking light to the other (Around::Box)
};

struct Camera {
  std::array<double, 3> at{}, right{}, up{}, back{};
  double lens = 0;
  bool operator==(const Camera&) const = default;
};
/// The scene's camera at frames of one's choosing: only what moves it is run again.
class CameraPath {
 public:
  CameraPath(const OpenedScene::Impl&, std::uint32_t node);
  std::size_t steps() const { return steps_.size(); }  // none: it stands still
  Camera at(std::int64_t frame);

 private:
  const OpenedScene::Impl& o_;
  const std::uint32_t node_;
  const bool perspective_;
  std::vector<std::uint32_t> steps_, reads_;
  EvaluatedScene scene_;
};

class AroundTimes {
 public:
  explicit AroundTimes(const OpenedScene::Impl&, const AroundRules& = {});

  struct Stretch {
    std::int64_t first = 0, end = 0;  // frames
    std::vector<std::int64_t> keys;   // ascending; the first is `first`
    std::vector<char> still;          // by the index of a surface among the scene's
    bool any = false;                 // whether one is
  };
  const std::vector<Stretch>& stretches() const { return stretches_; }
  /// A frame outside the scene is at its nearer end.
  std::size_t stretch_at(std::int64_t frame) const;
  struct Between {
    std::int64_t before = 0, after = 0;  // key frames; equal where the frame is at one, or none follows
    float weight = 0;
  };
  Between between(const Stretch&, std::int64_t frame) const;
  bool still(const Stretch& s, std::uint32_t node) const { return place_[node] >= 0 && s.still[std::size_t(place_[node])]; }
  /// Around::Box::loose of a surface that is not still in a stretch.
  float loose(std::size_t stretch, std::int64_t frame, std::uint32_t node) const;
  double reach() const { return rules_.reach; }
  bool sky() const { return sky_; }    // Around::sky: there is one, and what stands in its way keeps it off
  bool flat() const { return flat_; }  // the scene says that surfaces send nothing on, and none of its lights casts shadows
  std::size_t camera_steps() const { return camera_steps_; }  // run again at each frame to find where the camera is

 private:
  void cut(const OpenedScene::Impl&, std::int64_t frames);
  void place_keys(const OpenedScene::Impl&);
  const AroundRules rules_;
  double per_frame_ = 1;  // sixtieths
  bool sky_ = false, flat_ = false;
  std::vector<std::int32_t> place_;
  std::vector<std::uint32_t> surfaces_;
  std::vector<Stretch> stretches_;
  std::size_t camera_steps_ = 0;
};

/// Where the camera stands at each frame, and when each surface changes: OpenedScene::standpoints and rests.
class RestTimes {
 public:
  explicit RestTimes(const OpenedScene::Impl&);
  std::span<const OpenedScene::Standpoint> standpoints() const { return at_; }
  OpenedScene::Frames rests(std::uint32_t node, std::int64_t frame, std::int64_t first, std::int64_t end) const;

 private:
  struct Changing {
    std::int64_t first = 0, end = 0;  // frames; equal where it changes all at once as frame `first` opens
  };
  struct Of {
    bool always = false;
    std::vector<Changing> at;
  };
  std::vector<OpenedScene::Standpoint> at_;
  std::vector<std::int32_t> place_;  // by node, among of_
  std::vector<Of> of_;
};

/// A key view as the frames about it take it.
struct KeyScene {
  std::shared_ptr<const FrameDescription> seen;
  std::array<double, 3> origin{};  // in the world
};
/// The key scene of a frame's description: its still scene-referred surfaces alone. `still`: by draw. It sees
/// kRim times as much each way as the frame does: a blurred frame's views show a rim about the picture that moves into it
/// (view3d's usual_margin, 48 lines of 1080), and a camera that turns brings one in.
std::shared_ptr<const FrameDescription> only_still(const FrameDescription&, std::span<const std::uint8_t> still);
inline constexpr double kRim = 1 + 2 * 48. / 1080;

/// What an opened scene keeps of it: the times, found when first asked for, and the last key scenes made.
class AroundCache {
 public:
  const AroundTimes& times(const OpenedScene::Impl&) const;
  const RestTimes& rests(const OpenedScene::Impl&) const;
  std::shared_ptr<const KeyScene> find(std::size_t stretch, std::int64_t frame) const;
  /// `made`, or what was kept of it before.
  std::shared_ptr<const KeyScene> keep(std::size_t stretch, std::int64_t frame, std::shared_ptr<const KeyScene> made) const;

 private:
  static constexpr std::size_t kKept = 8;
  mutable std::once_flag once_, rests_once_;
  mutable std::unique_ptr<const AroundTimes> times_;
  mutable std::unique_ptr<const RestTimes> rests_;
  mutable std::mutex m_;
  struct Entry {
    std::size_t stretch;
    std::int64_t frame;
    std::shared_ptr<const KeyScene> scene;
  };
  mutable std::vector<Entry> kept_;  // the last used last
};

}  // namespace palladion::scene::detail
