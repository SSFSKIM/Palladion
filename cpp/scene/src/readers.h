// The readers of a node's world transform, world bounds and inherited stroke scale (the plan's
// D19, its table and its first trap): the one place per field through which cpp/scene reads them,
// and through which it calls the cpp/eval functions that take them from a node (drawn_path,
// drawn_half_extents, stroke_reach, stroke_width).
//
// Under a moving view group a node that is not a read node is not evaluated on a camera frame
// (D19.1): its scene's values of the three fields are the resident scene's, or an earlier instant's,
// with no error. So every read names its reader (a row of D19's table), and a read of one of those
// values aborts in every build, naming the node, the field and the reader. A value made exactly on
// demand (the evaluator's own fold, Writer::exact) is read through the same accessors.
//
// The census test (readers_census_test.cpp) counts, per file of cpp/eval/src and cpp/scene/src, the
// tokens through which the three fields are read: a reader added or removed anywhere fails it by
// name until D19's table is edited.
#pragma once
#include <array>
#include <cstdint>
#include <memory>

#include "scene_impl.h"

namespace palladion::scene::detail {

/// A row of D19's table, as a caller names itself.
enum class Reader : std::uint8_t {
  E3,   // a parametric curve's sampling tolerance (the geometry memo's key: curve_exponent)
  E4,   // the world bounds a geometry step writes (the memo's hit: apply)
  W1,   // K5.d's cheap test (keeps_plain)
  W2,   // a draw past the switch (rebased_draws: decide_rebase, rebased_affine, stroke_reach)
  W3,   // a draw in view at exceptional values (own by range)
  W4,   // a clipped curve's cut (drawn_once, the cut and narrowing memos' keys)
  W5,   // a lattice (its anchor, its lines, its memo's key; the group's zoom)
  W6,   // the unresolved gate (stroke_width of a path that is not complete)
  W7,   // the width of a direct or own stroke (stroke_width)
  W8,   // the header (the view group's world and stroke scale)
  W9,   // the camera, a Tier-1 surface, a card's root, a light
  W10,  // the self-check's comparisons with the full evaluation
  Direct,  // a draw outside the view group, or a card's (its transform): never under the group
};
const char* reader_name(Reader r);

/// A node as cpp/scene reads it: every evaluated value, and whether its world, world bounds and
/// stroke scale are the full evaluation's (`exact`). They are not exactly for a node under a moving
/// view group that is not a read node, read from a worker's or the resident scene (D19); a node a
/// full evaluation holds (the oracle), and a value made on demand, are exact.
/// D19's exact values of a node made on demand (Writer::exact_world): its world transform and stroke
/// scale by the evaluator's own fold, and the world bounds the transform step writes from them. A
/// NodeRef that carries them reads these three fields from them and every other value from its node,
/// so the exact draw is written from the scene's own node with no copy of it.
struct ExactValues {
  eval::Mat4 world{};
  double stroke_scale = 0;
  eval::Bounds bounds;
  /// The self-check: each stroke read from these values is also made from a whole copy of the node
  /// (with_exact) and compared bit for bit.
  bool check = false;
};

struct NodeRef {
  const eval::EvaluatedNode& n;
  std::uint32_t i = 0;
  bool exact = true;
  const ExactValues* x = nullptr;  // the three fields made on demand (then `exact`)
};

/// Aborts, naming the node, the field and the reader: an inexact value requested (D19's first trap).
[[noreturn]] void inexact_read(std::uint32_t node, const char* field, Reader reader);

/// The node with the values made on demand in place, for the cpp/eval functions that take a whole
/// node: a copy, made only where one of them is called on such a reference.
eval::EvaluatedNode with_exact(const NodeRef& r);

/// The cpp/eval stroke functions on a node with values made on demand, without the copy: each is
/// called on the node's eval::StrokeValues (its StrokeWidth and exact stroke scale), and under the
/// self-check (ExactValues::check) compared with its result on with_exact's copy.
double exact_stroke_width(const NodeRef& r);
double exact_stroke_reach(const eval::SceneEvaluator::Impl& e, const NodeRef& r);
std::array<double, 2> exact_drawn_half_extents(const eval::SceneEvaluator::Impl& e, const NodeRef& r);

inline const eval::Mat4& world(const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "world transform", reader);
  return r.x ? r.x->world : r.n.world;
}
inline const eval::Bounds& world_bounds(const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "world bounds", reader);
  return r.x ? r.x->bounds : r.n.bounds;
}
inline double stroke_scale(const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "stroke scale", reader);
  return r.x ? r.x->stroke_scale : r.n.stroke_scale;
}
/// eval::stroke_width: StrokeWidth times the node's inherited stroke scale.
inline double stroke_width(const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "stroke scale", reader);
  return r.x ? exact_stroke_width(r) : eval::stroke_width(r.n);
}
/// eval::stroke_reach: the stroke's width as written, times its join's or cap's factor.
inline double stroke_reach(const eval::SceneEvaluator::Impl& e, const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "stroke scale", reader);
  return r.x ? exact_stroke_reach(e, r) : eval::stroke_reach(e, r.n, r.i);
}
/// eval::drawn_half_extents: the box about the view grown by the stroke's reach.
inline std::array<double, 2> drawn_half_extents(const eval::SceneEvaluator::Impl& e, const NodeRef& r, Reader reader) {
  if (!r.exact) inexact_read(r.i, "stroke scale", reader);
  return r.x ? exact_drawn_half_extents(e, r) : eval::drawn_half_extents(e, r.n, r.i);
}
/// eval::drawn_path. It reads the world and the stroke scale only for a clipped curve (its first
/// branch returns any other node's path and local bounds as they are), so only a clipped curve's
/// request needs them exact; every clipped curve under the view group is a read node (W4), so none
/// is read with values made on demand.
inline std::shared_ptr<const eval::EvaluatedPath> drawn_path(const eval::SceneEvaluator::Impl& e, const NodeRef& r,
                                                             const curve::Affine& map, eval::Bounds* bounds,
                                                             std::vector<eval::CutSeam>* seams, Reader reader) {
  if (!r.exact && e.nodes[r.i].clipped_curve) inexact_read(r.i, "world transform", reader);
  if (r.x && e.nodes[r.i].clipped_curve) return eval::drawn_path(e, with_exact(r), r.i, map, bounds, seams);
  return eval::drawn_path(e, r.n, r.i, map, bounds, seams);
}

}  // namespace palladion::scene::detail
