// From N1's frame description to Tier 0's display list (C12 N4's 2D nodes, D4), with no second
// check of the description: its one check is where it is written (N4's "a description is checked
// once"). The per-draw arithmetic is tier0::overlay_lists's (cpp/render/tier0/src/overlay.cpp),
// applied to each draw as scene::composed_draw gives it back (the composed float32 transform, the
// scene map and the composed stroke width), so the display list equals overlay_lists'
// over to_snapshot of the description, draw for draw. The standing proof is
// pld-overlay2d-strips (tests/strips_tool.cpp) and adapter_test.cpp.
//
// Coordinates: s = width / frame_size.x; pixel (x, y) = (s x + width / 2, height / 2 - s y).
// Colour: premultiplied (r a', g a', b a', a') with a' = alpha * opacity. A stroke is stroked in
// pixels (width s * width) with curve::stroke_draw and filled non-zero; a fill keeps its rule.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/ir/hash.h"
#include "palladion/render/tier0/display_list.h"
#include "palladion/scene/description.h"

namespace palladion::render::overlay2d {

/// The bytes of a PathData resource by its package hash (the shared frame context's `resources`).
using Resources = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

/// PathData parsed and verified once per resource hash. A resource hash is the hash of the
/// resource's bytes, so an entry is valid for every package that names it. Bounded: past
/// `max_points` points held it empties itself before taking the next path (a list being built
/// keeps the paths it took alive).
class PathCache {
 public:
  explicit PathCache(std::size_t max_points = std::size_t(1) << 22) : max_points_(max_points) {}
  /// The path of resource `h`; throws std::invalid_argument naming `at` when its bytes are absent,
  /// do not verify as PathData, or do not make a path.
  std::shared_ptr<const curve::Path> get(const ir::Hash& h, const Resources& resources, const std::string& at);
  std::uint64_t parses() const { return parses_; }
  std::size_t entries() const { return paths_.size(); }

 private:
  std::map<std::array<std::uint8_t, 32>, std::shared_ptr<const curve::Path>> paths_;
  std::size_t points_ = 0, max_points_;
  std::uint64_t parses_ = 0;
};

/// The path cache of the calling thread (the worker's): PathData is parsed once per resource hash on
/// a worker, across frames. Used by the node; tests may make their own.
PathCache& thread_path_cache();

/// A step's display list with the paths it borrows (move-only: the list points into `paths` and
/// `held`; a deque's elements stay put when it moves).
struct StepList {
  std::deque<curve::Path> paths;                         // generated paths and stroke outlines
  std::vector<std::shared_ptr<const curve::Path>> held;  // resource paths from the cache
  tier0::DisplayList list;

  StepList() = default;
  StepList(const StepList&) = delete;
  StepList& operator=(const StepList&) = delete;
  StepList(StepList&&) = default;
  StepList& operator=(StepList&&) = default;
};

/// Overlay step `step` (described step index `index`, for messages) at width x height pixels under
/// the view's `frame_size`, stroked within `tolerance` px. Throws std::invalid_argument with
/// overlay_lists' message ("overlay.steps[k].draws[i]: ...") for a stroke that curve refuses or a
/// PathData that does not verify; it checks nothing else of the description.
void display_list(const scene::OverlayStep& step, std::uint32_t index, const scene::Vec2& frame_size, int width,
                  int height, const Resources& resources, PathCache& cache, float tolerance, StepList& out);

}  // namespace palladion::render::overlay2d
