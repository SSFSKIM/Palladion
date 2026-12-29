// At which moments the clouds of a frame are walked through, where they are not walked through for the frame itself
// (description.h, Walked): a function of the opened scene alone, as the key views of the light from all round are
// (around.h).
//
// The moments stand `apart` frames from each other, each in the middle of a frame: so no frame is one of them, and all are
// read alike. A frame takes the two about it. Where the camera or the clouds go too far between them, or the light in
// them changes unevenly, it takes two that are half as far apart, or a quarter; and where that is too far too, or nothing of
// it changes at all, it has none and is walked through as it is. What is walked through as it is
// is a little sharper than what is read: so a pair of moments serves all frames between them or none, as far as the camera
// goes evenly from the one to the other. What may differ between a frame and a moment, and between the two:
//
//   the camera's place   by a share of how far the nearest cloud in sight is: what hides what changes by that, and the
//                        light, which goes by the way to the sun
//   its turn, its lens   by so much that a texel of the one is still about one of the other
//   the clouds' place    if they all go one way; those of one walk are read by one map
//   their light          if it goes evenly from the one moment to the other
//
// Their shape may not, nor which of them are there.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene::detail {

struct WalkRules {
  std::int64_t apart = 16;  // frames, a power of two
  std::int64_t least = 4;
  double way = .1;          // of the nearest cloud's distance
  double turn = 12;         // degrees
  double lens = 1.15;       // how much wider or narrower
  double beside = 7e-4;     // of the picture's height: how far what goes another way than the rest may lie from where it is read
  double rim = .012;        // likewise: how far past the picture's edges a walk of a moment surely sees (view3d's walk_margin)
  double uneven = .01;      // of all the light there is
  double sun = 3;           // degrees that a sun, or another lamp as the nearest of a cloud sees it, may go from one moment to the next
};

/// A frame that has only what a walk through its clouds follows from: the view, the clouds and what lights them.
std::shared_ptr<const FrameDescription> only_clouds(const FrameDescription&);

/// What clouds may fill, by their forms: the same in all frames of a scene, which has a thousand clouds of a dozen forms.
struct Shape;
class Shapes {
 public:
  std::shared_ptr<const Shape> of(const Cloud&) const;

 private:
  static constexpr std::size_t kKept = 256;
  mutable std::mutex m_;
  mutable std::map<Hash, std::shared_ptr<const Shape>> kept_;
};

/// Null: the frame is walked through itself. `times`: of its steps, in frames, the first of the frame `frame` on; `frames`: how many
/// the scene has. `at`: the clouds in the middle of a frame (only_clouds), or null for one that can't be described.
std::shared_ptr<const Walked> walked_of(const FrameDescription&, std::int64_t frame, std::int64_t frames, std::span<const double> times,
                                        const std::function<std::shared_ptr<const FrameDescription>(std::int64_t)>& at, const Shapes&, const WalkRules& = {});

/// The last moments that a scene was described at, and its clouds' shapes.
class WalkCache {
 public:
  const Shapes shapes{};
  std::shared_ptr<const FrameDescription> find(std::int64_t frame) const;
  std::shared_ptr<const FrameDescription> keep(std::int64_t frame, std::shared_ptr<const FrameDescription> made) const;

 private:
  static constexpr std::size_t kKept = 24;
  mutable std::mutex m_;
  mutable std::vector<std::pair<std::int64_t, std::shared_ptr<const FrameDescription>>> kept_;  // the last used last
};

}  // namespace palladion::scene::detail
