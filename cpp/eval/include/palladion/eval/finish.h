// The finish of a scene (package.fbs FrameFinish): what a package may state of it, what its numbers are at an instant, and which
// of a frame's flat drawings lie over the finished picture. The one copy of each, for whoever writes a frame.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// One finish at most, named by the composition, a root or directly under the only root, with no children and no other
/// property than its own (FINISH_INVALID); and what it says is fixed to the frame blends by Normal or Plus with what is below it (FINISH_UNSUPPORTED). Its numbers that are constants are finite (check_values holds every value to that).
bool check_finish(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Of a scene with a finish that may change something at some time: whether its picture may be brighter than white
/// before that (snapshot.fbs FinishSection.above_white).
bool may_pass_white(const schema::Composition& composition);
/// The other mark of a scene: it has a finish that may change something, and its drawings may pass white by a brightness above 1
/// or by light that is added (snapshot.fbs FinishSection.overlay_above).
/// Whether a node, with what lies in it, may be drawn brighter than white under a finish: by its brightness, or added up.
bool shines(const schema::Node& node);
bool may_shine(const schema::Composition& composition);

/// Whether a finish can have grain at some time: no frame of the scene is then known to equal its neighbour.
bool may_have_grain(const schema::Composition& composition);

/// snapshot.fbs FinishSection, but for the drawings over it.
struct FinishNumbers {
  float bloom = 0, bloom_from = 1, halation = 0;
  float contrast = 1, contrast_around = 0.18f, saturation = 1, contrast_color = 1;
  std::array<float, 3> tint_darks{}, tint_lights{};
  float grain = 0, exposure = 1, glare = 0, vignette = 0;
  std::int64_t time = 0;
  /// Of a frame without 3D in a scene that has some: drawings glow from white on, as they do beside 3D, or a page would
  /// stop glowing when the first solid comes in.
  void beside_3d() { bloom_from = std::max(bloom_from, 1.f); }
  bool operator==(const FinishNumbers&) const = default;
};

/// A component of the FrameFinish node's property at the frame's instant.
using FinishValue = std::function<double(schema::PropertyId, std::size_t)>;
/// The finish of the frame that starts at `time` (Flicks): nothing where it changes nothing. `fault`: the name of a number
/// that is not finite there, or left alone.
std::optional<FinishNumbers> finish_at(const FinishValue& value, std::int64_t time, std::string* fault = nullptr);
/// What a frame refused for such a number says.
void finish_fault(std::int64_t frame, const std::string& what, ir::Diagnostics& diagnostics);

/// The first of a step's draws that lies over the finish, by those from it on: `count` for none. `fixed(k)`: whether draw k is of
/// what is fixed to the frame. Drawings that are, and are painted before one that isn't, stay below it; `each_group`
/// calls its argument with the first and the last of every group, and none is cut in two.
template <class Fixed, class EachGroup>
std::size_t over_finish(std::size_t count, Fixed&& fixed, EachGroup&& each_group) {
  std::size_t from = count;
  while (from > 0 && fixed(from - 1)) --from;
  for (bool moved = true; moved;) {
    moved = false;
    each_group([&](std::size_t first, std::size_t last) {
      if (first < from && from < last) from = last, moved = true;
    });
  }
  return from;
}

}  // namespace palladion::eval
