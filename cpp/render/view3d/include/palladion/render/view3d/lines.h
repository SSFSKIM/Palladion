// engine.lines: where the points of a frame's lines (scene::Lines, package.fbs Lines) are in its view, worked out on the GPU
// from the rows' values (engine.rows): for each step of the shutter their places as its part of the shutter opens, in its
// middle and as it closes, how far along its line each is, and where its line crosses the point's own cross-section then. A
// Data-stage node, one for a frame's view. A cross-lane contract: its terms enter the kind's hash.
//
//   Input `rows`: the products of engine.rows (rows.v1), in ViewLines::works' order.
//   Parameters, values: `view`, `scene3`, their hashes; `width`, `height`, of the view, whose margin is in them, and `margin`; `whole`, 1
//   where one picture has the whole shutter, else 0.
//   Output, form lines.v1: shaders/view3d/lines.h.slang, from a LinesHead on.
//
// The view draws a quad for each point from it (shaders/view3d/lines_draw.slang), six corners each, and nothing where no piece
// begins. In a frame of many steps each step's view has the lines smeared over its own part, so that all of them together are
// one even smear. Where the shutter is looked up in few views no view has them, and one picture has all of it (`whole`; lines_tiles.h).
#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kLines[] = "engine.lines", kLinesForm[] = "lines.v1";
/// The most points that one frame's lines may have, a step.
inline constexpr std::uint32_t kMostLinePoints = 1u << 20;
/// Of two lines that lie on each other or cross at one depth the later in the scene lies over the earlier. That is looked at for
/// the pieces of so many points a step, of the nodes with the fewest; the others go by how far away their middles are.
inline constexpr std::uint32_t kMostLyingPoints = 4096;

namespace abi {
struct LinesHead {
  std::uint32_t draws, points, steps, ordered;
  std::uint32_t cameras_at, draws_at, steps_at, points_at, slid_at, order_at;  // words
  float middle[2];
  std::uint32_t perspective, moves;
  float size[2];
  std::uint32_t lies, lies_at, given, pad;
};
struct LineCamera {
  float view[3][4], back[3][4];
  float focal, near;
  float depth[2];
};
struct LineDraw {
  std::uint64_t places, looks, matrices, which;
  std::uint32_t at[9], stride[4];
  std::uint32_t matrix_stride, which_stride, child;
  std::uint32_t first, count, rows, flags;
  float color[4];
  float width, most, blur;
  std::uint32_t shown, lies, pad[3];
};
struct LineStep {
  float space[3][4], below[3][4];
  float scale, part[2];
  std::uint32_t pad;
};
struct LinesPush {
  std::uint64_t head, draws, from, sums;
  std::uint32_t base, end, level, words;
};
struct LinesSort {
  std::uint64_t head, from, to, counts, lying;
  std::uint32_t base, end, level, round;
};
static_assert(sizeof(LinesSort) == 56);
static_assert(sizeof(LinesHead) == 80 && sizeof(LineCamera) == 112 && sizeof(LineDraw) == 160 && sizeof(LineStep) == 112 && sizeof(LinesPush) == 48);
inline constexpr std::uint32_t kLinePointWords = 19, kLineSlidWords = 10;  // LinePoint, LineSlid
inline constexpr std::uint32_t kLineDots = 1, kLineClosed = 2, kLineCovers = 4, kLineSpace = 8, kLineLit = 16, kLineEncoded = 32, kLineAlpha = 64, kLineComes = 128, kLineCapFrom = 8;
/// lines_draw.slang's.
struct LinesDrawn {
  std::uint64_t head, air, bodies;
  std::uint32_t step, shown;
  std::uint64_t depth;
};
static_assert(sizeof(LinesDrawn) == 40);
}  // namespace abi

/// The lines of a frame in a view of it. From the description alone, so that every node that asks has the same.
struct ViewLines {
  /// Null where the frame has none; strands are left out. Throws std::invalid_argument for lines that it cannot draw.
  /// `whole`: one picture of them has the whole shutter, for a frame whose solid things are looked up in few views (shutter.h). Else
  /// each of its steps has its own.
  static std::shared_ptr<const ViewLines> of(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t margin, bool whole = false);

  abi::LinesHead head{};
  std::vector<abi::LineCamera> cameras;  // by step
  struct Draw {
    abi::LineDraw draw;  // without its addresses
    std::uint32_t places, looks, copies;  // of `works`; UINT32_MAX: none
  };
  std::vector<Draw> draws;               // in the scene's order
  std::vector<abi::LineStep> places;     // draw after draw, each at every step
  std::vector<std::uint32_t> lies;       // the points that are looked at for what they lie on, in the scene's order
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // each once
  std::uint32_t points() const { return head.points * head.steps; }
  std::uint32_t words() const { return head.points_at; }  // what the processor says of them, before the points
  std::uint64_t bytes() const;
  /// Whether any is light, and whether any is shown as it is: a picture each.
  bool light = false, shown = false;
};
/// Whether the frame has lines that are no strands, which are ViewLines' whole; and whether it has strands (scene::Lines::strand).
inline bool has_lines(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->lines, [](const scene::Lines& l) { return !l.strand; });
}
inline bool has_strands(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->lines, [](const scene::Lines& l) { return l.strand != 0; });
}

/// The node for the views of a frame that has lines, in pictures of this size.
graph::NodeRef add_lines(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t margin, bool whole = false);
/// Declares the kind and its form.
void register_lines_kind(graph::Registry&);
void ensure_lines_form(graph::Registry&);
void register_lines(graph::Registry&);

}  // namespace palladion::render::view3d
