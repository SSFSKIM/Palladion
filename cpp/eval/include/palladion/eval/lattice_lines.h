// A NumberPlane's lines, generated for the view (C3 V7, M3). Owner: C3's V7.
//
// The schema's comment on `LatticeLines` (cpp/ir/schema/package.fbs) is the contract:
// which levels exist, the weight of the next finer one, which lines exist, what a read
// sees and what a frame draws. This file is its one implementation in the evaluator:
//
// - `lattice_level` walks the ladder and computes the weight (the owner's B: linear in
//   the logarithm of the zoom); every caller asks it, so two draws of one node never
//   disagree about their level.
// - `lattice_read_path` is the node's geometry for every reader (box and support reads,
//   reach, lint): level 0's existing lines, as if `follows_view` were false.
// - `lattice_draws` is what a frame's snapshot draws for a node at one shutter step: up to
//   `kLatticeMaxDraws` stroke draws, each the lines of one family at one level that cross
//   the frame grown by an eighth of its height, each line cut to that box, in the node's
//   local units (float64). The snapshot writer re-bases them on an anchor near the view
//   before it narrows them (frame_snapshot.cpp).
//
// Bounded for every input: a draw holds at most `kLatticeMaxLines` lines (beyond, the lines
// whose rank among the draw's eligible indices is a multiple of 2^j, the least j that
// brings the count under the cap; rank counted from the lattice's origin, so a pan does not
// change which are kept), and the work is a constant times that. Nothing is drawn unless
// the magnification is finite and above 0, or the node's matrix is finite and invertible
// in the plane.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

inline constexpr std::size_t kLatticeMaxDraws = 4;      // a Grid's; an axis line is one
inline constexpr std::int64_t kLatticeMaxLines = 4096;  // per draw
inline constexpr double kLatticeMargin = 1.0 / 8;       // of the frame's height, on every side
// |a line's index| and |its rank| at most this, so the widest range's count hi - lo + 1 is
// at most 2^62 + 1 and every difference the stride and the draw loops take fits in int64
// (an index past it is clamped to it)
inline constexpr std::int64_t kLatticeIndexLimit = std::int64_t(1) << 61;

/// The source's constants, as the evaluator reads them.
struct LatticeSpec {
  std::array<double, 2> origin{0, 0};
  std::array<double, 2> step{1, 1};
  std::array<std::int64_t, 2> first{0, 0}, last{0, 0};  // family 0 (x), family 1 (y)
  std::array<double, 2> domain_min{0, 0}, domain_max{0, 0};
  bool follows_view = false;
  schema::LatticePart part = schema::LatticePart::Grid;
  std::vector<std::uint32_t> ratios;
};

/// The spec of a schema member, or a refusal (non-empty `why`): step finite and above 0,
/// first <= 0 <= last, the domain finite with min <= 0 <= max, each ratio at least 2.
LatticeSpec lattice_spec(const schema::LatticeLines& src, std::string& why);

/// The main level for magnification `z`: L(m) = num / den lines apart in q (both exact
/// integers, one of them 1), the ratio r to the next finer level and its weight w (the
/// schema's formula), and whether anything is drawn (z finite and above 0).
struct LatticeLevel {
  bool drawn = false;
  std::int64_t index = 0;  // m
  double num = 1, den = 1;
  std::uint32_t ratio = 0;  // r; 0 when no finer level exists
  double weight = 0;        // w
};
LatticeLevel lattice_level(double z, std::span<const std::uint32_t> ratios);

/// Level 0's existing lines for the part, read as if `follows_view` were false: two-point
/// subpaths in the node's local units, family 1 then family 0, in a family q = 0, 1, 2, ...
/// then -1, -2, ... (Manim's order).
EvaluatedPath lattice_read_path(const LatticeSpec& s);

/// The node's local bounds: the read path's box, unbounded in x and y with `follows_view`
/// (an unbounded node is background: placement and avoidance treat it so, never as an
/// obstacle).
Bounds lattice_local_bounds(const LatticeSpec& s);

/// The stride (a power of 2) that thins a draw's ranks [lo, hi], each within
/// ±kLatticeIndexLimit: the least that leaves at most kLatticeMaxLines of its multiples in
/// [lo, hi].
std::int64_t lattice_stride(std::int64_t lo, std::int64_t hi);

/// One stroke draw: lines in the node's local units, and the weight its width and alpha
/// take (1, or w for the finer level).
struct LatticeDraw {
  EvaluatedPath path;
  double weight = 1;
};

/// The draws of a node at one shutter step, in paint order (a Grid: the finer level's
/// family 1 then family 0, then the main level's family 1 then family 0; an axis: its one
/// line), each with at least one line. `world` is the node's world matrix, `z` the view's
/// magnification, `frame` the composition's frame size (frame units, about its centre).
std::vector<LatticeDraw> lattice_draws(const LatticeSpec& s, const Mat4& world, double z,
                                       std::array<double, 2> frame);

}  // namespace palladion::eval
