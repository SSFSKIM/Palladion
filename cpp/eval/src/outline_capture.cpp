#include "palladion/eval/outline_capture.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/captures.h"
#include "palladion/eval/reads.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

// curve::align's verbs are written as a PathVerbs', and read back as a path's.
static_assert(std::uint8_t(curve::Verb::Move) == std::uint8_t(S::PathVerb::MoveTo) &&
              std::uint8_t(curve::Verb::Line) == std::uint8_t(S::PathVerb::LineTo) &&
              std::uint8_t(curve::Verb::Quad) == std::uint8_t(S::PathVerb::QuadTo) &&
              std::uint8_t(curve::Verb::Cubic) == std::uint8_t(S::PathVerb::CubicTo) &&
              std::uint8_t(curve::Verb::Close) == std::uint8_t(S::PathVerb::Close));

std::string name_of(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  return s + " (node " + std::to_string(i) + ")";
}

/// A diagnostic at node `i`: its id and where it was written.
bool report(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp, std::uint32_t i,
            std::string message) {
  ir::Diagnostic& diag = d.add(code, std::move(message));
  const S::Node& n = *comp.nodes()->Get(i);
  diag.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
  return false;
}
bool invalid(ir::Diagnostics& d, const S::Composition& comp, std::uint32_t i, std::string message) {
  return report(d, ir::code("PACKAGE_INVALID"), comp, i, std::move(message));
}

using Affine = std::array<double, 6>;  // SVG order
constexpr Affine kSame{1, 0, 0, 1, 0, 0};

/// First `a`, then `c`.
Affine then(const Affine& a, const Affine& c) {
  return {c[0] * a[0] + c[2] * a[1],        c[1] * a[0] + c[3] * a[1],        c[0] * a[2] + c[2] * a[3],
          c[1] * a[2] + c[3] * a[3],        c[0] * a[4] + c[2] * a[5] + c[4], c[1] * a[4] + c[3] * a[5] + c[5]};
}

/// The plane a card's content is drawn in, in the world: frame_snapshot.cpp places a card by
/// its root's world transform, and the content has z = 0 there, so what reaches the picture is
/// that transform's origin and its X and Y axes. Its Z axis does not: a card flattened along
/// z, or stretched along it, draws the same plane.
struct Plane {
  std::array<double, 3> origin, x, y;
  explicit Plane(const Mat4& w) : origin{w[12], w[13], w[14]}, x{w[0], w[1], w[2]}, y{w[4], w[5], w[6]} {}
};
double dot(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

enum class Onto { Same, NoPlane, Apart };
/// The 2D affine `out` from coordinates on the plane `from` to coordinates on the plane `to`,
/// where the two are one plane in the world. NoPlane when `to`'s axes span no plane (one is
/// zero, or they are parallel); Apart when `from` does not lie in `to`'s plane.
///
/// kInPlane is the largest part of a length that may stand out of the plane, along its unit
/// normal: 1e-9. A product of some tens of transforms in doubles is off by about 1e-14 of its
/// size, so two cards an author placed in one plane pass with five orders to spare; and what
/// passes is displaced by less than 1e-9 of the extent drawn, four orders below the 2^-16 of
/// the frame's height curves are flattened to. The measure is in world units against the unit
/// normal, so no scale of either card along its own z changes the answer.
Onto onto_plane(const Plane& from, const Plane& to, std::array<double, 6>& out) {
  constexpr double kInPlane = 1e-9;
  const double xx = dot(to.x, to.x), yy = dot(to.y, to.y), xy = dot(to.x, to.y);
  std::array<double, 3> normal = {to.x[1] * to.y[2] - to.x[2] * to.y[1], to.x[2] * to.y[0] - to.x[0] * to.y[2],
                                  to.x[0] * to.y[1] - to.x[1] * to.y[0]};
  const double area = std::sqrt(dot(normal, normal));  // |x| |y| sin of the angle between the axes
  if (!std::isfinite(area) || !(area > kInPlane * std::sqrt(xx) * std::sqrt(yy))) return Onto::NoPlane;
  for (double& v : normal) v = v / area;
  const std::array<double, 3> offset = {from.origin[0] - to.origin[0], from.origin[1] - to.origin[1],
                                        from.origin[2] - to.origin[2]};
  const double fx = std::sqrt(dot(from.x, from.x)), fy = std::sqrt(dot(from.y, from.y));
  const double extent = std::sqrt(dot(offset, offset)) + fx + fy + std::sqrt(xx) + std::sqrt(yy);
  if (!(std::fabs(dot(normal, from.x)) <= kInPlane * fx) || !(std::fabs(dot(normal, from.y)) <= kInPlane * fy) ||
      !(std::fabs(dot(normal, offset)) <= kInPlane * extent))
    return Onto::Apart;
  // A vector of the plane in `to`'s coordinates: the least squares solution on its two axes
  // (exact for a vector in the plane; what stands out of it, below kInPlane, is dropped).
  const double det = xx * yy - xy * xy;  // area squared: not zero
  auto coordinates = [&](const std::array<double, 3>& w) -> std::array<double, 2> {
    const double wx = dot(to.x, w), wy = dot(to.y, w);
    return {(yy * wx - xy * wy) / det, (xx * wy - xy * wx) / det};
  };
  const auto cx = coordinates(from.x), cy = coordinates(from.y), co = coordinates(offset);
  out = {cx[0], cx[1], cy[0], cy[1], co[0], co[1]};
  for (double v : out)
    if (!std::isfinite(v)) return Onto::NoPlane;
  return Onto::Same;
}

/// `outline`'s node and the outline, for a refusal.
std::string outline_name(const S::Composition& comp, const ClipGraph::Outline& o) {
  return name_of(comp, o.node) + ": its captured outline " + std::to_string(o.alternate + 1);
}
constexpr const char* kEnds[2] = {"source", "target"};

/// A refusal of the outline being made, kept in its memo: what draws it has no points, and the bake reports it.
struct Refused {
  const ir::DiagnosticCode* code;
  std::string message;
};

/// Taking one outline's ends.
struct Taking {
  const SceneEvaluator::Impl& e;
  const ClipGraph::Outline& o;
  OutlineMemo& memo;
  const S::Composition& comp = *e.pkg->composition();

  const S::OutlineEnd& end(std::size_t k) const { return k == 0 ? *o.capture->source() : *o.capture->target(); }
  std::uint32_t place() const { return outline_place(o.node, *o.capture); }
  bool own(std::size_t k) const { return end(k).node() == o.node; }
  /// How many ends are taken: one, where both are the same.
  std::size_t ends() const {
    const S::OutlineEnd &a = end(0), &b = end(1);
    const auto moves = [](const S::OutlineEnd& s) {
      const auto* out = s.move() ? s.move()->outputs() : nullptr;
      return out ? std::vector<std::uint32_t>(out->begin(), out->end()) : std::vector<std::uint32_t>{};
    };
    return a.node() == b.node() && a.choice() == b.choice() && a.at_end() == b.at_end() && a.point() == b.point() &&
                   moves(a) == moves(b)
               ? 1
               : 2;
  }
  std::string what(std::size_t k) const {
    const std::uint32_t node = end(k).node();
    return outline_name(comp, o) + "'s " + kEnds[k] + (node == kNone ? "" : " " + name_of(comp, node));
  }
  [[noreturn]] void refuse(const ir::DiagnosticCode& code, std::string message) const {
    throw Refused{&code, std::move(message)};
  }
  [[noreturn]] void refuse(std::string message) const { refuse(ir::code("PACKAGE_INVALID"), std::move(message)); }

  /// The affine from coordinates on the card, or on the screen, of end `k` to those of the drawing node's.
  Affine across(std::size_t k, std::uint32_t from, std::uint32_t to, const EvaluatedScene& scene) const {
    if (from == to) return kSame;
    const auto card = [&](std::uint32_t frame) { return frame != kWorldFrame && frame != e.view_group; };
    const auto where = [&](std::uint32_t frame) {
      return card(frame) ? "on the in-world card " + name_of(comp, frame) : std::string("on the screen");
    };
    if (!card(from) || !card(to))
      refuse(ir::code("MORPH_ENDPOINT"),
             what(k) + " is drawn " + where(from) + ", and the outline " + where(to) +
                 ". A camera places a card on the screen, so the two have no fixed relation: put what changes its shape and "
                 "what it goes from and to on the screen together, or on cards in one plane.");
    Affine out;
    const Onto onto = onto_plane(Plane(scene.nodes[from].world), Plane(scene.nodes[to].world), out);
    if (onto != Onto::Same)
      refuse(ir::code("MORPH_ENDPOINT"),
             what(k) + " is drawn " + where(from) + ", and the outline " + where(to) +
                 (onto == Onto::Apart ? ": at the start of the change the two do not lie in one plane. An outline is drawn "
                                        "in one plane: put its ends on cards that lie in it."
                                      : ": at the start of the change that card spans no plane (its X and Y axes are zero "
                                        "or parallel there), so nothing can be placed in it."));
    return out;
  }

  /// The vector (x, y) of what stands in the place `w` (node `whose`'s) in the coordinates it has there.
  std::array<double, 2> back(double x, double y, std::size_t k, const Affine& w, std::uint32_t whose) const {
    const double det = w[0] * w[3] - w[1] * w[2];
    if (det == 0 || !std::isfinite(det))
      refuse(what(k) + " has no place in the coordinates of the node that draws the outline: " + name_of(comp, whose) +
             " is flattened at the start of the change (its transform in the plane, or that of what holds it, has no "
             "inverse there)");
    return {(w[3] * x - w[2] * y) / det, (w[0] * y - w[1] * x) / det};
  }

  /// The points `p` of end `k`, which `way` places in the scene (or `own`, where OutlineMemo::End::own is), in the
  /// coordinates of the drawing node.
  void bring(std::vector<double>& p, std::size_t k, const Affine& way, bool own = false) const {
    const OutlineMemo::End& s = memo.ends[k];
    const bool moves = s.move != std::array<double, 2>{};
    const Affine& w = own ? s.own : memo.way;
    const std::uint32_t whose = own ? o.node : place();
    if (std::memcmp(way.data(), w.data(), sizeof way) != 0 || (moves && !own))
      for (std::size_t j = 0; j + 1 < p.size(); j += 2) {
        const double x = way[0] * p[j] + way[2] * p[j + 1] + way[4], y = way[1] * p[j] + way[3] * p[j + 1] + way[5];
        const std::array<double, 2> less = own ? std::array<double, 2>{} : s.move;
        const auto q = back(x - less[0] - w[4], y - less[1] - w[5], k, w, whose);
        p[j] = q[0], p[j + 1] = q[1];
      }
    if (own && moves) {
      const auto less = back(s.move[0], s.move[1], k, memo.way, place());
      for (std::size_t j = 0; j + 1 < p.size(); j += 2) p[j] = p[j] - less[0], p[j + 1] = p[j + 1] - less[1];
    }
  }

  /// End `k`'s points where they lie in the drawing node, `ways` found: `scene` its instant's state.
  void take(std::size_t k, EvaluatedScene& scene, const Activation& activation) const {
    const S::OutlineEnd& s = end(k);
    OutlineMemo::End& out = memo.ends[k];
    const auto point_at = [&](std::array<double, 2> at, const Affine& way, bool own = false) {
      out.points = {at[0], at[1], at[0], at[1], at[0], at[1], at[0], at[1]};
      bring(out.points, k, way, own);
    };
    if (s.point()) {
      if (s.node() == kNone) return point_at({}, kSame);
      const auto box = e.read_box({s.node(), S::ReadChannel::AnchorBox, {}, 0, false, embedding_of(comp, s.node())}, scene, activation);
      return point_at({(box[0] + box[3]) / 2, (box[1] + box[4]) / 2}, out.ways.front());
    }
    const NodePrep& p = e.nodes[s.node()];
    const S::Node& node = *comp.nodes()->Get(s.node());
    EvaluatedNode n = e.as_drawing(scene, s.node(), s.choice() == kNone ? kShown : drawing_of(node, s.choice()), activation);
    const auto drawn = p.chosen(n);
    const Affine& way = out.ways[drawn && s.choice() == kNone && *drawn < out.ways.size() ? *drawn : 0];
    if (own(k)) {  // the trim goes on cutting what the node draws, and so does the dash of a drawing that has one
      n.properties[std::size_t(S::PropertyId::TrimStart)][0] = 0;
      n.properties[std::size_t(S::PropertyId::TrimEnd)][0] = 1;
    }
    e.draw(scene, n, s.node(), activation, !(own(k) && e.nodes[o.node].alternates[o.alternate].ops.dash));
    if (n.geometry.path && !n.geometry.path->complete) {
      const EvaluatedPath::Loose& at = n.geometry.path->loose;
      if (n.geometry.path->refusal == EvaluatedPath::Refusal::TrimUnderWarp)
        refuse(ir::code("PLOT_TRIM_UNDER_WARP"),
               what(k) + " is a curve whose partial trim is under a warp: the trim is measured on the curve's "
                         "parameter, which a warp does not keep");
      if (n.geometry.path->refusal == EvaluatedPath::Refusal::Dashes)
        refuse(ir::code("PLOT_UNRESOLVED"), what(k) + " has more than the 2^20 dashes a path may have");
      if (at.nothing)
        refuse(ir::code("PLOT_UNRESOLVED"), what(k) + " is a curve with no point at that instant (its expression has no "
                                                      "value there), and a change of shape takes its points: change it "
                                                      "where it has some, or fade it instead");
      char range[96];
      std::snprintf(range, sizeof range, "from t = %.6g to %.6g", at.t0, at.t1);
      refuse(ir::code("PLOT_UNRESOLVED"),
             what(k) + " is a curve that is not resolved " + range + ", and a change of shape takes its points: end the "
                       "curve's range before that, or plot it for the change from a number of points of your own (samples=)");
    }
    if (!drawn) return point_at({}, way, own(k));  // it draws nothing: a point at its own origin
    const auto points = e.points_of(n, s.node());
    if (!points) refuse(what(k) + " has no control points to go from or to");
    // Of an outline without a point: the scene's origin, as Manim's empty object lies there.
    if (points->points.empty()) return point_at({}, kSame);
    curve::PathD path{points->verbs, points->points};
    std::vector<double>* widths = nullptr;
    if (!points->widths.empty()) path.carries = curve::bit(curve::Number::Width), path.numbers = points->widths, widths = &out.widths;
    if (points->pieces) out.pieces = *points->pieces;
    bring(path.points, k, way, own(k));
    try {
      if (p.drawn(n).captured)  // as Manim's transformed object holds them: a curve per cubic, no closing curve added
        out.points = curve::aligned_manim_points(path, widths);
      else
        out.points = curve::manim_points(path, out.pieces.empty() ? nullptr : &out.pieces, widths);
    } catch (const std::invalid_argument& error) {
      refuse(what(k) + " does not read (" + error.what() + ")");
    }
  }
  /// Whether node `n` is seen elsewhere before the camera than the node that draws the outline.
  bool seen_elsewhere(std::uint32_t n, EvaluatedScene& scene) const {
    const auto a = e.seen(n, kNone, scene), b = e.seen(o.node, kNone, scene);
    for (std::size_t k = 0; k < a.size(); ++k)  // NaN where a layout is refused by its own name (check_layouts)
      if (std::fabs(a[k] - b[k]) > 1e-9 * std::max({1.0, std::fabs(a[k]), std::fabs(b[k])})) return true;
    return false;
  }
  /// Refuses an end, or the place the outline is made in, that is seen elsewhere than the outline is, which is seen as its
  /// node (ClipGraph::Outline::held). At the start of the change; at its end, where what is there from then on takes its
  /// place, the target.
  void check_seen(EvaluatedScene& scene, bool at_end) const {
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t n = o.held[k];
      if (n == kNone || (at_end && k != 1)) continue;
      const std::int32_t l = layer_holding(comp, n);
      // A target that is plain flat lends its shape: it is laid out like the rest, and seen as what turns into it is.
      if (k == 1 && (l < 0 || e.choice_of(std::uint32_t(e.clip_graph->layer_of(std::uint32_t(l))), scene.nodes[std::size_t(l)]) == 0u))
        continue;
      if (!seen_elsewhere(n, scene)) continue;
      refuse(ir::code("MORPH_ENDPOINT"),
             (k < 2 ? what(k) : outline_name(comp, o) + "'s place " + name_of(comp, n)) +
                 " stands before the camera in another way than " + name_of(comp, o.node) + ", which draws the outline, does at the " +
                 (at_end ? "end" : "start") + " of the change (one is at a distance, or fixed to the frame, where the other is "
                 "not or is at another), so the shape would jump: put the two at one distance, or fade from one to the other");
    }
  }
  void check_finite(std::size_t k) const {
    for (double v : memo.ends[k].points)
      if (!std::isfinite(v))
        refuse(what(k) + " has no finite place in the drawing node's coordinates: a point or a transform it is drawn "
                         "through is not finite");
  }
};

}  // namespace

void SceneEvaluator::Impl::make_places(std::uint32_t k) const {
  OutlineMemo& memo = *outlines[k];
  const Taking t{*this, clip_graph->outlines()[k], memo};
  const ClipGraph::Outline& o = t.o;
  const std::uint32_t frame = embedding_of(t.comp, o.node);
  try {
    in_state({Memo::Kind::Places, k, 0}, [&](EvaluatedScene& scene, const Activation& activation) {
      // A node's place in a frame, drawing its first unless another is named: where a Glyph's outlines stand.
      const auto placed = [&](std::uint32_t node, std::uint32_t in, std::int32_t drawing = 0) {
        return affine2(place_of(scene, as_drawing(scene, node, drawing, activation), node, in, activation));
      };
      t.check_seen(scene, false);
      memo.way = placed(t.place(), frame);
      take_reads(o.at_start.reads, scene, activation);
      for (std::size_t i = 0; i < t.ends(); ++i) {
        const S::OutlineEnd& s = t.end(i);
        OutlineMemo::End& end = memo.ends[i];
        if (const auto& move = outline_moves[k][i]) {
          move->evaluate(Point{FrameGrid::seconds(scene.time), {}, scene.reads}, std::span<double>(end.move));
          if (!std::isfinite(end.move[0]) || !std::isfinite(end.move[1])) t.refuse(t.what(i) + " moves by a value that is not finite");
        }
        if (s.node() == kNone) continue;
        const NodePrep& p = nodes[s.node()];
        const S::Node& node = *t.comp.nodes()->Get(s.node());
        const std::uint32_t its = embedding_of(t.comp, s.node());
        const Affine onto = t.across(i, its, frame, scene);
        if (s.point()) {
          end.ways = {onto};
          continue;
        }
        // An own end is taken in its parent, where only a Glyph's items stand apart; as it is, where none does.
        const std::uint32_t in = !t.own(i) ? its : p.parent < 0 ? kWorldFrame : std::uint32_t(p.parent);
        if (t.own(i)) {
          end.own = kSame, end.ways = {kSame};
          if (!own_end_apart(node, s)) continue;
          end.own = placed(o.node, in), end.ways.clear();
        }
        // Its node's place, for each of a Glyph's items where the end's instant says which one it draws.
        const std::size_t ways = s.choice() == kNone && p.glyph && p.chooses ? p.glyph_choices() : 1;
        for (std::size_t item = 0; item < ways; ++item) {
          const std::int32_t drawing = s.choice() != kNone ? drawing_of(node, s.choice()) : ways > 1 ? std::int32_t(item) : kShown;
          const Affine there = placed(s.node(), in, drawing);
          end.ways.push_back(its == frame ? there : then(there, onto));
        }
      }
      for (std::size_t i = 0; i < t.ends(); ++i)
        if (!t.end(i).at_end() || t.end(i).node() == kNone) t.take(i, scene, activation);
    });
  } catch (Refused& why) {
    memo.refusal = why.code;
    memo.why = std::move(why.message);
  }
}

void SceneEvaluator::Impl::make_outline(std::uint32_t k) const {
  ensure({Memo::Kind::Places, k, 0});
  OutlineMemo& memo = *outlines[k];
  if (memo.refusal) return;
  const Taking t{*this, clip_graph->outlines()[k], memo};
  try {
    if (!t.o.at_end.empty())
      in_state({Memo::Kind::Outline, k, 0}, [&](EvaluatedScene& scene, const Activation& activation) {
        t.check_seen(scene, true);
        for (std::size_t i = 0; i < t.ends(); ++i)
          if (t.end(i).at_end() && t.end(i).node() != kNone) t.take(i, scene, activation);
      });
    for (std::size_t i = 0; i < t.ends(); ++i) t.check_finite(i);
    if (t.ends() == 1) memo.ends[1] = memo.ends[0];
    const Affine& w = memo.way;
    const double det = w[0] * w[3] - w[1] * w[2];
    // The scene's origin in the drawing node's coordinates, far from their own where the node turned or grew about a middle
    // far out, as that of a graph with a pole is.
    std::array<double, 2> origin{(w[2] * w[5] - w[3] * w[4]) / det, (w[1] * w[4] - w[0] * w[5]) / det};
    if (!std::isfinite(origin[0]) || !std::isfinite(origin[1])) origin = {};
    curve::Aligned pair;
    try {
      const auto rule = t.o.capture->rule() == S::MorphRule::Topology ? curve::MorphRule::Topology : curve::MorphRule::Manim;
      pair = curve::align(memo.ends[0].points, memo.ends[1].points, rule, memo.ends[0].pieces, memo.ends[1].pieces,
                          memo.ends[0].widths, memo.ends[1].widths, origin);
    } catch (const std::invalid_argument& error) {
      t.refuse(outline_name(t.comp, t.o) + "'s two ends do not pair (" + error.what() + ")");
    }
    const std::uint32_t rows = std::uint32_t(pair.source.size() / 2), columns = t.o.capture->turned() ? 8 : 4;
    memo.matrix.resize(std::size_t(rows) * columns);
    // A quarter turn counterclockwise in the scene, in the drawing node's coordinates: inverse(W) J W.
    if (columns == 8 && (det == 0 || !std::isfinite(det)))
      t.refuse(outline_name(t.comp, t.o) + " goes along an arc, which has no place in the coordinates of a node that is "
                                           "flattened at its start (its transform in the plane has no inverse there)");
    const double turn[4] = {-(w[0] * w[2] + w[1] * w[3]) / det, (w[0] * w[0] + w[1] * w[1]) / det,
                            -(w[2] * w[2] + w[3] * w[3]) / det, (w[0] * w[2] + w[1] * w[3]) / det};
    for (std::size_t side = 0; side < 2; ++side) {
      const std::vector<double>& points = side == 0 ? pair.source : pair.target;
      double* const plain = memo.matrix.data() + 2 * side * rows;
      double* const turned = memo.matrix.data() + (4 + 2 * side) * rows;
      for (std::uint32_t i = 0; i < rows; ++i) {
        const double x = points[2 * i], y = points[2 * i + 1];
        plain[i] = x, plain[rows + i] = y;
        if (columns == 4) continue;
        turned[i] = turn[0] * x + turn[2] * y, turned[rows + i] = turn[1] * x + turn[3] * y;
      }
    }
    for (double v : memo.matrix)
      if (!std::isfinite(v)) t.refuse(outline_name(t.comp, t.o) + " has a point that is not finite");
    memo.path.verbs = std::move(pair.verbs);
    if (!pair.pieces.empty()) memo.path.pieces = std::make_shared<const std::vector<std::uint32_t>>(std::move(pair.pieces));
    memo.path.rows = rows;
    for (std::vector<double>* side : {&pair.source_widths, &pair.target_widths})
      for (double& w : *side) w = double(float(w));  // as the bake writes them
    if (pair.source_widths != pair.target_widths) memo.path.widths_to = std::move(pair.target_widths);
    memo.path.widths = std::move(pair.source_widths);
    memo.path.terms = {{memo.matrix.data(), nullptr, columns}};
  } catch (Refused& why) {
    memo.refusal = why.code;
    memo.why = std::move(why.message);
  }
}

const OutlineMemo& SceneEvaluator::Impl::outline(std::uint32_t k) const {
  ensure({Memo::Kind::Outline, k, 0});
  return *outlines[k];
}

// ---------------------------------------------------------------- validation

bool check_outlines(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  const auto* rows = pkg.baked() ? pkg.baked()->outlines() : nullptr;
  bool ok = true;
  if (comp) {
    const std::uint32_t intervals =
        comp->timing() && comp->timing()->intervals() ? comp->timing()->intervals()->size() : 0;
    for (std::uint32_t i = 0; i < count; ++i)
      if (const S::Path2D* path = nodes->Get(i)->kind_as_Path2D();
          path && path->source_as_LinearPath() && path->source_as_LinearPath()->captured())
        ok = invalid(d, *comp, i, name_of(*comp, i) + ": a captured outline is one of a PathSwitch's alternates or of a "
                                                      "Glyph's outlines, not a node's own source");
    // Parents out of order are refused later (facts_through_reads), and no question about them is asked before.
    bool ordered = true;
    for (std::uint32_t i = 0; i < count; ++i) ordered = ordered && nodes->Get(i)->parent() < std::int64_t(i);
    std::vector<char> glyph_parent;  // C3 AD9: nodes their Glyph children draw
    each_captured(*comp, [&](std::uint32_t i, std::uint32_t k, const S::OutlineCapture& c) {
      const std::string name = name_of(*comp, i) + ": its captured outline " + std::to_string(k + 1);
      const auto bad = [&](const std::string& why) { ok = invalid(d, *comp, i, name + why); };
      if (const std::uint32_t place = c.place(); place != kNone) {
        if (place >= count)
          bad("'s place, node " + std::to_string(place) + ", does not exist");
        else if (ordered && embedding_of(*comp, place) != embedding_of(*comp, i))
          bad("'s place is taken from " + name_of(*comp, place) +
              ", which is not in the coordinates that node is in: both under the view group, both on one in-world card, or "
              "both in the scene");
      }
      if (c.interval() >= intervals) bad("'s interval " + std::to_string(c.interval()) + " does not exist");
      for (std::size_t e = 0; e < 2; ++e) {
        const S::OutlineEnd* end = e == 0 ? c.source() : c.target();
        if (!end) {
          bad(std::string(" has no ") + kEnds[e]);
          continue;
        }
        const auto wrong = [&](const std::string& why) { bad(std::string("'s ") + kEnds[e] + why); };
        if (const S::ExprRef* move = end->move(); move && (!move->outputs() || move->outputs()->size() != 2))
          wrong(" moves by other than two values");
        if (end->node() == kNone && end->point()) continue;
        if (end->node() >= count) {
          wrong(", node " + std::to_string(end->node()) + ", does not exist");
          continue;
        }
        if (end->point()) {
          if (end->choice() != kNone) wrong(" is a point, which no choice draws");
          continue;
        }
        const S::Node& n = *nodes->Get(end->node());
        const auto is = [&] { return " " + name_of(*comp, end->node()) + " is "; };
        const S::Path2D* path = n.kind_as_Path2D();
        const S::NodeKind kind = n.kind_type();
        const bool text = kind == S::NodeKind::Text || kind == S::NodeKind::Equation;
        if (text && glyph_parent.empty()) {
          glyph_parent.assign(count, 0);
          for (const S::Node* g : *nodes)
            if (g->kind_type() == S::NodeKind::Glyph && g->parent() >= 0 && std::uint32_t(g->parent()) < count)
              glyph_parent[std::uint32_t(g->parent())] = 1;
        }
        if (path && path->source_type() == S::PathSource::StepTrail) {
          // C3 V7 (the design's ruling): an author can write Transform(trail, x), so it takes the author's code.
          ok = report(d, ir::code("MORPH_ENDPOINT"), *comp, i,
                      name + "'s " + kEnds[e] + is() +
                          "a StepTrail (a traced path), whose points are a range of its history at each instant, not a "
                          "shape a change can take; transform a shape that copies the trail's points, or fade the trail "
                          "out and another shape in");
        } else if (path && path->source_type() == S::PathSource::PathChoice) {
          wrong(is() + "a redraw slot (PathChoice), whose shape is another one at each frame");
        } else if (path && path->source_type() == S::PathSource::LatticeLines) {
          wrong(is() + "a LatticeLines path, whose drawn lines are not its points");
        } else if (!path && !text && kind != S::NodeKind::Glyph) {
          wrong(is() + "a " + std::string(S::EnumNameNodeKind(kind)) + ", which has no control points to go from or to");
        } else if (text && glyph_parent[end->node()]) {
          wrong(is() + "a " + std::string(S::EnumNameNodeKind(kind)) +
                " drawn by its Glyph children, which has no control points of its own; transform the glyphs");
        } else if (end->choice() != kNone && drawing_of(n, end->choice()) == kNothing &&
                   !(end->choice() == 0 && drawings_of(n))) {
          wrong(" " + name_of(*comp, end->node()) + " has no drawing that its choice picks with " +
                std::to_string(end->choice()));
        }
      }
    });
  }
  // Baked.outlines (absent in the wire form): sorted, which is how outline_bake finds one.
  for (std::uint32_t k = 0; rows && k < rows->size(); ++k) {
    const S::OutlineBake& b = *rows->Get(k);
    const std::string at = "Baked.outlines[" + std::to_string(k) + "]";
    const auto* alternates = b.node() < count ? alternates_of(*nodes->Get(b.node())) : nullptr;
    const auto* path = alternates && b.alternate() < alternates->size()
                           ? alternates->Get(b.alternate())->source_as_LinearPath()
                           : nullptr;
    if (!path || !path->captured()) {
      d.add(ir::code("PACKAGE_INVALID"), at + " names alternate " + std::to_string(b.alternate()) + " of node " +
                                             std::to_string(b.node()) + ", which is no captured outline");
      ok = false;
    } else if (k > 0 && std::pair(rows->Get(k - 1)->node(), rows->Get(k - 1)->alternate()) >= std::pair(b.node(), b.alternate())) {
      ok = invalid(d, *comp, b.node(), at + " is out of order or repeated; outlines are sorted by node, then alternate");
    }
  }
  return ok;
}

// ---------------------------------------------------------------- the bake

std::optional<std::vector<OutlineBaked>> bake_outlines(const ir::Container& package, bool all, ir::Diagnostics& d) {
  std::vector<OutlineBaked> out;
  EvaluatorOptions options;
  options.defer_missing_bakes = options.unmasked = options.curves_in_lines = true;
  const auto evaluator = SceneEvaluator::create(package, d, options);
  if (!evaluator) return std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  if (!e.clip_graph) return out;
  const auto& outlines = e.clip_graph->outlines();
  const std::vector<char> later = all ? std::vector<char>(outlines.size(), 0) : e.clip_graph->outlines_after_steps();
  bool ok = true;
  for (std::uint32_t k = 0; k < outlines.size(); ++k) {
    if (later[k]) continue;
    const OutlineMemo& made = e.outline(k);
    if (made.refusal) {
      ok = report(d, *made.refusal, *e.pkg->composition(), outlines[k].node, made.why);
      continue;
    }
    OutlineBaked b{outlines[k].node, outlines[k].alternate, {}, {}};
    const auto finished = [](flatbuffers::FlatBufferBuilder& fbb) {
      return std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    };
    {
      flatbuffers::FlatBufferBuilder fbb;
      const auto verbs = fbb.CreateVector(made.path.verbs);
      const auto pieces = made.path.pieces ? fbb.CreateVector(*made.path.pieces) : 0;
      const auto numbers = [&](const std::vector<double>& widths) {
        return widths.empty() ? flatbuffers::Offset<flatbuffers::Vector<float>>() : fbb.CreateVector(std::vector<float>(widths.begin(), widths.end()));
      };
      const auto widths = numbers(made.path.widths), widths_to = numbers(made.path.widths_to);
      fbb.Finish(S::CreatePathVerbs(fbb, verbs, pieces, widths, widths_to));
      b.verbs = finished(fbb);
    }
    flatbuffers::FlatBufferBuilder fbb;
    const auto wide = fbb.CreateVector(made.matrix);
    fbb.Finish(S::CreateLinearData(fbb, made.path.rows, made.path.terms.front().columns, wide));
    b.data = finished(fbb);
    out.push_back(std::move(b));
  }
  if (!ok) return std::nullopt;
  return out;
}

}  // namespace palladion::eval
