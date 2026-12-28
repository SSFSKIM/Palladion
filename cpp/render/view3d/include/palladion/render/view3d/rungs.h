// engine.copy_rungs: the words of a frame's copies (shapes/form.h, copy.forms.v1): which form of its mesh each has, and how coarse it is
// drawn. A Data-stage node of a frame whose picture's size is known (scene::FrameDescription::picture_height). A cross-lane
// contract: its terms enter the kind's hash.
//
//   Input `rows`: the products of engine.rows that say where the copies stand that may be coarser (shapes/groups.h, coarser_works).
//   Input `forms`: engine.copy_forms, where the frame has it.
//   Parameters, values: `view`, `scene3`, their hashes; `height`, the picture's in pixels.
//
// A copy is drawn by its mesh's coarsest list (shapes/coarser.h) that is off what the full mesh shows by a quarter of a pixel at most,
// where the copy is nearest to the eye in the middle of the shutter; whatever way it lies from there, so that what only a mirror or a
// shadow shows is as fine. One that may be drawn larger for others that are left out (package.fbs Copies.thins) counts as so large. Once a frame: the raster, the lamps' rays and what is mirrored read the same word, or a copy would throw a
// shadow on itself. It follows from the frame alone.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

inline constexpr float kMostOff = .25f;  // of a pixel
/// Of a frame where a lamp without a size casts shadows: its shadow of a thing far off may lie before the eye, four times as large.
inline constexpr float kMostOffHard = kMostOff / 4;

struct Rungs {
  static Rungs of(const FrameData& view);
  std::vector<std::shared_ptr<const eval::RowWork>> works;
  struct Draw {
    abi::RungDraw draw;                 // without its addresses
    std::uint32_t work = UINT32_MAX;    // whose rows; none: its words are handed on
    std::uint64_t forms = UINT64_MAX;   // of engine.copy_forms' words, where its own begin
  };
  std::vector<Draw> draws;  // in the scene's order
  std::uint32_t units = 0;  // of 64 rows of one draw
  std::uint64_t words = 0;
  float per_metre = 0, flat = 0, focal = 0, most = kMostOff;
};

void register_rungs_kind(graph::Registry&);
void register_rungs(graph::Registry&);

}  // namespace palladion::render::view3d
