// Which way is up in the picture of a camera that comes near straight above or below what it looks at (package.fbs
// Upright): found at build, as it goes by where the camera comes from and where it goes.
//
// An upright picture turns with the azimuth, which close to straight above runs round within a frame or two. So there the
// picture keeps to `home`, the azimuth its author stated last, and between that and an upright one it turns as the view
// does: of all the ways, the one with the least of (turned, a radian of the view's turning)^2, against how far from
// upright it is where the view is level enough to show it.
//
// - It turns only while the view turns, and stands where the camera stands: a stop has the picture that a camera which
//   had always stood there has, upright or by `home`, wherever the two can be told apart from where it came from.
// - What the author turns by (`said`) is nobody else's: there the picture goes back to the author's own.
// - A frame depends on what is within kUprightReach seconds of it, and on nothing across a cut or a stop.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

inline constexpr double kUprightReach = 8;  // seconds

/// The camera at one of many even moments.
struct UprightLook {
  double azimuth = 0, elevation = 0, home = 0;  // radians
  double roll = 0;    // the author's
  bool said = false;  // its angles are the author's
  bool cut = false;   // what is before it is another shot
  bool stop = false;  // the view stands
};

/// Which way is up at that moment: the azimuth, as its cosine and sine, by which the picture stands, where `share` is 1; at
/// 0 it stands by its own. By Upright's rule the picture is so rolled by `share` times (above + and below -) the angle from
/// that azimuth to the camera's own.
struct UprightRow {
  double x = 0, y = 0, share = 0;
};

/// `looks`, `seconds` apart, the first being the `first`th from the start of the film.
std::vector<UprightRow> hold_upright(std::span<const UprightLook> looks, double seconds, std::int64_t first = 0);

struct UprightBaked {
  std::uint32_t node = 0;           // the camera
  std::vector<std::uint8_t> table;  // a SampledFunction over the film's seconds: UprightRow
};

/// The cameras whose Upright isn't made yet, by node. Empty for a package with none, which the stage does no work for.
std::vector<std::uint32_t> plan_uprights(const schema::ScenePackage& package);

/// Those of `nodes` whose table can be made of `package` as it is so far: what the camera goes by reaches no bake that is
/// still to come, nor, with `before_layout`, a place that the layout gives. Nothing when one can never be: what the camera
/// goes by follows its own picture's roll (EXPR_READ_CYCLE).
std::optional<std::vector<UprightBaked>> bake_uprights(const ir::Container& package, std::span<const std::uint32_t> nodes,
                                                       bool before_layout, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
