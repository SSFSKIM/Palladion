// The readers' accessors (readers.h): the abort that names an inexact read (D19's first trap).
#include "readers.h"

#include <bit>
#include <cstdio>
#include <cstdlib>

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

/// What the three cpp/eval functions read of a node, at this code: eval::stroke_width (frame_snapshot.cpp)
/// reads `properties[StrokeWidth][0]` and `stroke_scale`; eval::stroke_reach reads the node only through
/// stroke_width (its join, miter limit and cap are the preparation's, `e.nodes[i]`); and
/// eval::drawn_half_extents only through stroke_reach (and `e.frame_size`). So a node holding those two
/// values, every other one never read, gives their results. One per thread, valid until this thread's next
/// call. A change in cpp/eval that reads another value of the node fails
/// SceneCarry.TheExactStrokeReadersReadOnlyAStrokeWidthAndAStrokeScaleOfANode by name, and the self-check
/// (ExactValues::check) at every such read.
const eval::EvaluatedNode& stroke_node(const NodeRef& r) {
  thread_local eval::EvaluatedNode n;
  n.properties[std::size_t(schema::PropertyId::StrokeWidth)] = r.n[schema::PropertyId::StrokeWidth];
  n.stroke_scale = r.x->stroke_scale;
  return n;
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
