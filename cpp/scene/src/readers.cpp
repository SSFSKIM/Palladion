// The readers' accessors (readers.h): the abort that names an inexact read (D19's first trap).
#include "readers.h"

#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

namespace palladion::scene::detail {

const char* reader_name(Reader r) {
  switch (r) {
    case Reader::E3: return "E3 (a curve's sampling tolerance)";
    case Reader::E4: return "E4 (a geometry step's world bounds)";
    case Reader::W1: return "W1 (K5.d's cheap test)";
    case Reader::W2: return "W2 (a draw past the switch)";
    case Reader::W3: return "W3 (a draw in view at exceptional values)";
    case Reader::W4: return "W4 (a clipped curve's cut)";
    case Reader::W5: return "W5 (a lattice)";
    case Reader::W6: return "W6 (the unresolved gate)";
    case Reader::W7: return "W7 (a direct or own stroke's width)";
    case Reader::W8: return "W8 (the header)";
    case Reader::W9: return "W9 (the camera, a Tier-1 surface, a card's root, a light)";
    case Reader::W10: return "W10 (the self-check)";
    case Reader::Direct: return "a draw outside the view group";
  }
  return "an unnamed reader";
}

void inexact_read(std::uint32_t node, const char* field, Reader reader) {
  std::fprintf(stderr,
               "palladion: N1 asked for the %s of node %u, which is under the moving view group and is no read node "
               "(D19: it is not evaluated on a camera frame), by reader %s\n",
               field, node, reader_name(reader));
  std::abort();
}

eval::EvaluatedNode with_exact(const NodeRef& r) {
  eval::EvaluatedNode out = r.n;
  out.world = r.x->world;
  out.stroke_scale = r.x->stroke_scale;
  out.bounds = r.x->bounds;
  return out;
}

namespace {

/// What the three cpp/eval functions read of an eval::EvaluatedNode, at this code (cpp/eval/src/frame_snapshot.cpp):
/// - eval::stroke_width (line 1137): `n[S::PropertyId::StrokeWidth][0]` and `n.stroke_scale`;
/// - eval::stroke_reach (lines 1115-1130): the node only through stroke_width(n) (line 1125); its join, miter
///   limit and cap are the preparation's, `e.nodes[i]`;
/// - eval::drawn_half_extents (lines 1111-1113): the node only through stroke_reach (and `e.frame_size`).
/// No other field of the node: world, local, visible, opacity, embedding, domain, geometry, bounds,
/// local_bounds and every other property are never read. So a node holding those two values gives their
/// results. One per thread, valid until this thread's next call.
///
/// Three traps hold this list. ReadersCensus.TheStrokeProxyCopiesWhatItsThreeEvalFunctionsReadOfANode reads
/// the three functions' code and this one's: it fails when a function's code changes (a hash of each), when
/// eval::EvaluatedNode's definition changes (a hash of it, its accessor operator[] and its fields' order
/// included), or when what they read of a node and what this copies differ. evaluated_node_shape (below) fails the build
/// when the node's fields change. The self-check (ExactValues::check) compares every read with a whole
/// copy's, and SceneCarry.AStrokedDeepZoomDrawsEveryStrokeKindFromItsExactValues sets every stroke
/// property under it.
const eval::EvaluatedNode& stroke_node(const NodeRef& r) {
  thread_local eval::EvaluatedNode n;
  n.properties[std::size_t(schema::PropertyId::StrokeWidth)] = r.n[schema::PropertyId::StrokeWidth];
  n.stroke_scale = r.x->stroke_scale;
  return n;
}

/// The shape trap: eval::EvaluatedNode's fields bound in order, each by its type. A field added, removed,
/// reordered or retyped fails this build; stroke_node's list above is then checked again.
[[maybe_unused]] void evaluated_node_shape(const eval::EvaluatedNode& n) {
  const auto& [world, local, properties, visible, opacity, stroke_scale, embedding, domain, geometry, bounds,
               local_bounds] = n;
  static_assert(std::is_same_v<decltype(world), const eval::Mat4>);
  static_assert(std::is_same_v<decltype(local), const eval::Mat4>);
  static_assert(std::is_same_v<decltype(properties), const std::array<std::array<double, 4>, eval::kPropertyCount>>);
  static_assert(std::is_same_v<decltype(visible), const bool>);
  static_assert(std::is_same_v<decltype(opacity), const double>);
  static_assert(std::is_same_v<decltype(stroke_scale), const double>);
  static_assert(std::is_same_v<decltype(embedding), const schema::Embedding>);
  static_assert(std::is_same_v<decltype(domain), const schema::RadiometricDomain>);
  static_assert(std::is_same_v<decltype(geometry), const eval::NodeGeometry>);
  static_assert(std::is_same_v<decltype(bounds), const eval::Bounds>);
  static_assert(std::is_same_v<decltype(local_bounds), const eval::Bounds>);
}

[[noreturn]] void stroke_differs(const NodeRef& r, const char* what) {
  std::fprintf(stderr,
               "palladion: N1 node %u's %s from its stroke values alone (D19) differs from the one read from a copy of "
               "the whole node\n",
               r.i, what);
  std::abort();
}

bool same(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

}  // namespace

double exact_stroke_width(const NodeRef& r) {
  const double v = eval::stroke_width(stroke_node(r));
  if (r.x->check && !same(v, eval::stroke_width(with_exact(r)))) stroke_differs(r, "stroke width");
  return v;
}

double exact_stroke_reach(const eval::SceneEvaluator::Impl& e, const NodeRef& r) {
  const double v = eval::stroke_reach(e, stroke_node(r), r.i);
  if (r.x->check && !same(v, eval::stroke_reach(e, with_exact(r), r.i))) stroke_differs(r, "stroke reach");
  return v;
}

std::array<double, 2> exact_drawn_half_extents(const eval::SceneEvaluator::Impl& e, const NodeRef& r) {
  const std::array<double, 2> v = eval::drawn_half_extents(e, stroke_node(r), r.i);
  if (r.x->check) {
    const std::array<double, 2> w = eval::drawn_half_extents(e, with_exact(r), r.i);
    if (!same(v[0], w[0]) || !same(v[1], w[1])) stroke_differs(r, "drawn half extents");
  }
  return v;
}

}  // namespace palladion::scene::detail
