// Which key views a frame's light from all round is found in (description.h, Around): a function of the opened scene
// alone, so that a frame says the same whoever describes it and whichever frames were asked for.
//
// A key view holds all that light falls on as it stands at the view's own time, what moves included. A frame between two
// reads both, a moving thing's surfaces at their places on the thing, by its time between them.
//
// There is a key view where the camera or a thing starts to move, one where all rest again, and between them one wherever
// enough has changed. Of the camera: what neither of a frame's two shows grows with the way between them and is asked again
// in every frame, while a key view is asked once in as many frames as they are apart, so that their sum is least where
// frames times way is a constant. The way counts in distances of what is seen: that of the things from the camera, each by
// how much of all round it could cover. Of the things: the light on them and beside them runs evenly enough over `moved`.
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
  /// The most from one key view to the next while things move or change (but see `least`).
  double moved = 12;
  /// The fewest frames from one key view to the next, whatever changes: a key view costs many times a frame. What a frame shows
  /// that no key view of it does, it asks for itself. The first frame of a rest that lasts as long has one, in place of one
  /// that a move has put just before it, and a cut has two, right before and after it, unless another cut is as near.
  std::int64_t least = 12;
  double jump = .25;   // distances from one frame to the next that are a cut; or half of `turn`; or the share of the things
                       // that come, go or change all at once
  double reach = 1.2;  // Around::reach, metres
};

class AroundTimes {
 public:
  explicit AroundTimes(const OpenedScene::Impl&, const AroundRules& = {});

  const std::vector<std::int64_t>& keys() const { return keys_; }  // their frames, ascending; the first is 0
  /// A frame outside the scene is at its nearer end.
  struct Between {
    std::int64_t before = 0, after = 0;  // key frames; equal where the frame is at one, or none follows
    float weight = 0;
  };
  Between between(std::int64_t frame) const;
  double reach() const { return rules_.reach; }
  std::size_t camera_steps() const { return camera_steps_; }  // run again at each frame to find where the camera is

 private:
  struct Camera {
    std::array<double, 3> at{}, right{}, up{}, back{};
    double lens = 0;
    bool operator==(const Camera&) const = default;
  };
  void changes(const OpenedScene::Impl&, std::int64_t frames);
  void place_keys(const OpenedScene::Impl&, std::int64_t frames);
  const AroundRules rules_;
  double per_frame_ = 1;  // sixtieths
  std::vector<std::uint32_t> surfaces_;
  std::vector<char> goes_, leaps_;  // by frame: a thing is another in the next; and so many at once that it is a cut
  std::vector<std::int64_t> keys_;
  std::size_t camera_steps_ = 0;
};

/// A key view as the frames about it take it.
struct KeyScene {
  std::shared_ptr<const FrameDescription> seen;
  std::array<double, 3> origin{};  // in the world
  std::vector<Drawn3> drawn;       // by draw of `seen`
};
/// The key scene of a frame's description: its scene-referred surfaces alone, `keep` by draw. It sees
/// kRim times as much each way as the frame does: a blurred frame's views show a rim about the picture that moves into it
/// (view3d's usual_margin, 48 lines of 1080), and a camera that turns brings one in.
std::shared_ptr<const FrameDescription> only_lit(const FrameDescription&, std::span<const std::uint8_t> keep);
inline constexpr double kRim = 1 + 2 * 48. / 1080;

/// What an opened scene keeps of it: the times, found when first asked for, and the last key scenes made.
class AroundCache {
 public:
  const AroundTimes& times(const OpenedScene::Impl&) const;
  std::shared_ptr<const KeyScene> find(std::int64_t frame) const;
  /// `made`, or what was kept of it before.
  std::shared_ptr<const KeyScene> keep(std::int64_t frame, std::shared_ptr<const KeyScene> made) const;

 private:
  static constexpr std::size_t kKept = 8;
  mutable std::once_flag once_;
  mutable std::unique_ptr<const AroundTimes> times_;
  mutable std::mutex m_;
  struct Entry {
    std::int64_t frame;
    std::shared_ptr<const KeyScene> scene;
  };
  mutable std::vector<Entry> kept_;  // the last used last
};

}  // namespace palladion::scene::detail
