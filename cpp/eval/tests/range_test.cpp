// The range evaluator (range.h) against the scene evaluator: at densely sampled
// instants of every range asked (frame starts, shutter steps, the Flicks either side
// of every clip boundary and layout pose, Flicks inside a frame), the evaluator's value
// lies inside the enclosure, with no tolerance. Over the packages the scene,
// capture and read tests build (rebuilt here through scene_build.h) and seeded
// generated ones; the cases that must not be refused; tightening; a step at a range's
// end; each refusal by name; every schema enum switched over; place().
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>
#include <cstring>
#include <random>
#include <set>
#include <sstream>
#include <functional>

#include "palladion/eval/captures.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/range.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "../src/scene_impl.h"
#include "hand_glyphs.h"
#include "scene_build.h"
#include "table_build.h"
#include "view_group_scene.h"

namespace palladion::eval {
// range.cpp's test seam (range.h's friend), declared token for token as range.cpp has it.
struct RangeProbe {
  static std::optional<std::vector<double>> held_end(const RangeEvaluator& r, std::uint32_t track,
                                                     std::uint32_t clip, ir::Diagnostics& d);
};
}  // namespace palladion::eval

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using Later = std::function<void(ir::PackageBuild&)>;

// ------------------------------------------------------------------ package helpers

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
       bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}
E captured(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  return read(s, node, channel, component, property, true);
}

std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}

std::uint32_t progress(Package& s, std::uint32_t node, P property, std::uint32_t interval,
                       const std::vector<E>& value, S::ClipMode mode = S::ClipMode::Absolute) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  return s.clip(node, property, interval, std::move(u), mode);
}

/// A sampled function of `x` (one component), added to the package as a resource.
E sampled(Package& s, double lo, double hi, const std::vector<double>& v, E x) {
  std::vector<std::uint8_t> bytes = sampled_function(lo, hi, 1, v);
  const auto table = sampled_table(bytes);
  const std::uint32_t r = s.resource(std::move(bytes));
  return s.b.sampled(table ? std::make_shared<const SampledTable>(*table) : nullptr, r, x);
}

std::uint32_t text(Package& s, std::uint32_t parent) {
  S::TextT t;
  t.source = "x";
  S::NodeKindUnion k;
  k.Set(std::move(t));
  return s.add(std::move(k), parent, "Text");
}

/// A path with every verb: a move, a line, a quadratic, a cubic, a close.
std::vector<std::uint8_t> every_verb() {
  using V = S::PathVerb;
  return path_data({V::MoveTo, V::LineTo, V::QuadTo, V::CubicTo, V::Close},
                   {0, 0, 1, 0, 1.5, 0.5, 1, 1, 0.5, 1.5, -0.25, 1.25, 0, 1});
}

/// A Morph path from `source` to `target` over `interval` (C3 AD8).
std::uint32_t morph(Package& s, std::uint32_t parent, std::uint32_t source, std::uint32_t target,
                    std::uint32_t interval) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  return s.add(std::move(k), parent, "Morph");
}

struct Pose {
  std::uint32_t node;
  std::int64_t frame;
  double x, y;
};
/// Layout boxes written by the layout stage's place in the build (K9's stand-in).
Later poses(std::vector<Pose> list) {
  return [list = std::move(list)](ir::PackageBuild& pb) {
    for (const Pose& p : list) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = p.node;
      box->frame = p.frame;
      box->origin = std::make_unique<S::Vec2>(p.x, p.y);
      box->min = std::make_unique<S::Vec2>(p.x - 1, p.y - 1);
      box->max = std::make_unique<S::Vec2>(p.x + 1, p.y + 1);
      pb.object().baked->layout.push_back(std::move(box));
    }
  };
}
struct Travel {
  std::uint32_t node;
  std::int64_t start, end, until;
  double fx, fy, tx, ty;
  std::uint32_t rate = 0xFFFFFFFFu;
};
/// Layout travels written by the layout stage (sorted by node, then start, as the
/// stage writes them), after `first`.
Later travels(std::vector<Travel> list, Later first = {}) {
  return [list = std::move(list), first = std::move(first)](ir::PackageBuild& pb) {
    if (first) first(pb);
    for (const Travel& t : list) {
      auto row = std::make_unique<S::LayoutTravelT>();
      row->node = t.node;
      row->start = t.start;
      row->end = t.end;
      row->until = t.until;
      row->from = std::make_unique<S::Vec2>(t.fx, t.fy);
      row->to = std::make_unique<S::Vec2>(t.tx, t.ty);
      row->rate = t.rate;
      pb.object().baked->layout_travel.push_back(std::move(row));
    }
  };
}
/// A typeset result for a Text node: its outlines (the typeset stage's stand-in).
Later typeset(std::uint32_t node, std::vector<std::uint8_t> outline) {
  return [node, outline = std::move(outline)](ir::PackageBuild& pb) {
    auto r = std::make_unique<S::TypesetResultT>();
    r->node = node;
    r->outlines = std::make_unique<S::ResourceRef>(pb.add_resource(outline));
    pb.object().baked->typeset.push_back(std::move(r));
  };
}

/// Builds without the bake stage: the package at layout, a Spring unbaked. With
/// `so_far`, closed as the build hands it to layout (PackageBuild::closed_so_far), which
/// does not ask finish()'s question of whether every Morph has its bake. Without
/// `validated`, the validation stage is skipped: for a stage copy of a refusal validation
/// makes first.
std::unique_ptr<Built> build_unbaked(Package& p, const Later& later = {}, bool so_far = false, bool validated = true) {
  ir::Diagnostics d;
  auto out = std::make_unique<Built>();
  const std::vector<std::uint8_t> wire = p.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb || (validated && !ir::validate_stage(*pb, d)) || !ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d) ||
      !ir::entity_stage(*pb, d)) {
    ADD_FAILURE() << messages(d);
    return nullptr;
  }
  if (later) later(*pb);
  auto built = so_far ? pb->closed_so_far(d) : pb->finish(d);
  if (!built) {
    ADD_FAILURE() << messages(d);
    return nullptr;
  }
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  if (!out->container) ADD_FAILURE() << messages(d);
  return out->container ? std::move(out) : nullptr;
}

std::optional<RangeEvaluator> ranges(const Built& b) {
  ir::Diagnostics d;
  auto r = RangeEvaluator::create(*b.container, d);
  EXPECT_TRUE(r) << messages(d);
  return r;
}

// ------------------------------------------------------------------ the oracle

/// What the scene evaluator gives at an instant, kept per instant.
struct Oracle {
  const Built& built;
  const SceneEvaluator& e;
  std::vector<std::vector<std::uint32_t>> children;
  std::map<std::int64_t, EvaluatedScene> scenes;

  // The view group (Composition.view_group) and each node's parent: a node below the group is
  // answered in the group's coordinates (range.h), the locals below it composed top-down as
  // scene.cpp's relative() composes them.
  std::uint32_t view = kWorldFrame;
  std::vector<std::int32_t> parents;
  std::vector<char> in_view;

  Oracle(const Built& b, const SceneEvaluator& ev) : built(b), e(ev) {
    const auto* comp = b.container->package()->composition();
    const auto* nodes = comp->nodes();
    children.resize(nodes->size());
    view = comp->view_group();
    in_view.assign(nodes->size(), 0);
    for (std::uint32_t i = 0; i < nodes->size(); ++i) {
      parents.push_back(nodes->Get(i)->parent());
      if (const std::int32_t p = nodes->Get(i)->parent(); p >= 0) {
        children[std::size_t(p)].push_back(i);
        in_view[i] = std::uint32_t(p) == view || in_view[std::size_t(p)];
      }
    }
  }
  /// scene.cpp's multiply: s = s + (a[k * 4 + r] * b[c * 4 + k]) from s = 0.
  static Mat4 times(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int c = 0; c < 4; ++c)
      for (int r = 0; r < 4; ++r) {
        double sum = 0;
        for (int k = 0; k < 4; ++k) sum = sum + (a[std::size_t(k * 4 + r)] * b[std::size_t(c * 4 + k)]);
        out[std::size_t(c * 4 + r)] = sum;
      }
    return out;
  }
  /// `m`'s transform in the coordinates its answers are in: its world, or below the view group.
  Mat4 placed(const EvaluatedScene& sc, std::uint32_t m) const {
    if (!in_view[m]) return sc.nodes[m].world;
    const std::int32_t p = parents[m];
    return std::uint32_t(p) == view ? sc.nodes[m].local : times(placed(sc, std::uint32_t(p)), sc.nodes[m].local);
  }
  /// The factor a length on screen is divided by in the answer's units for `m`: the view
  /// group's magnification below it (a similarity in these tests), else 1.
  double units(const EvaluatedScene& sc, std::uint32_t m) const {
    if (!in_view[m]) return 1;
    const Mat4& g = sc.nodes[view].world;
    return std::sqrt(g[0] * g[0] + g[1] * g[1]);
  }
  const EvaluatedScene& at(std::int64_t t) {
    auto it = scenes.find(t);
    if (it == scenes.end()) it = scenes.emplace(t, e.evaluate(t)).first;
    return it->second;
  }
  std::optional<LocalPath> path(const EvaluatedScene& sc, std::uint32_t m) const {
    const NodeGeometry& g = sc.nodes[m].geometry;
    if (g.kind == NodeGeometry::Kind::Path && g.path) return LocalPath{g.path->verbs, g.path->points};
    if (g.kind != NodeGeometry::Kind::PathResource) return std::nullopt;
    const auto bytes = e.resource(g.resource);
    if (!bytes) return std::nullopt;
    const auto* data = flatbuffers::GetRoot<S::PathData>(bytes->data());
    LocalPath out;
    if (data->verbs()) out.verbs = {data->verbs()->data(), data->verbs()->size()};
    if (data->points()) out.points = {data->points()->data(), data->points()->size()};
    return out;
  }
  /// The PointsBox read of `n` at the instant: subtree_box, as take_reads calls it.
  std::array<double, 6> box(const EvaluatedScene& sc, std::uint32_t n) const {
    if (!in_view[n]) return subtree_box(n, false, sc, children, [&](std::uint32_t m) { return path(sc, m); });
    std::map<std::uint32_t, Mat4> held;
    return subtree_box(n, false, sc, children, [&](std::uint32_t m) { return path(sc, m); },
                       [&](std::uint32_t m) -> const Mat4& { return held[m] = placed(sc, m); });
  }
};

/// Every clip's start and end, and every layout pose's and travel's frames, in Flicks.
std::vector<std::int64_t> boundaries(const Built& b, const SceneEvaluator& e) {
  const S::ScenePackage& pkg = *b.container->package();
  std::set<std::int64_t> out;
  if (const auto* tracks = pkg.composition()->tracks())
    for (const S::Track* tr : *tracks)
      for (const S::Clip* c : *tr->clips()) {
        const S::SolvedInterval& span = *pkg.baked()->solved()->Get(c->interval());
        out.insert(e.grid().frame_start(span.start()));
        out.insert(e.grid().frame_start(span.end()));
      }
  if (pkg.baked() && pkg.baked()->layout())
    for (const S::LayoutBox* box : *pkg.baked()->layout()) out.insert(e.grid().frame_start(box->frame()));
  if (pkg.baked() && pkg.baked()->layout_travel())
    for (const S::LayoutTravel* tr : *pkg.baked()->layout_travel())
      for (std::int64_t f : {tr->start(), tr->until(), tr->end()}) out.insert(e.grid().frame_start(f));
  return {out.begin(), out.end()};
}

/// The ranges asked: the whole scene and a frame past it; each clip's span; around each
/// boundary a frame ending at it, a frame straddling it, a frame and a sixteenth of a
/// frame from it, a sixteenth ending at it; and single frames.
std::vector<std::pair<std::int64_t, std::int64_t>> ranges_of(const Built& b, const SceneEvaluator& e,
                                                             const std::vector<std::int64_t>& bounds) {
  const FrameGrid& g = e.grid();
  const std::int64_t frame = g.frame_start(1) - g.frame_start(0), end = g.frame_start(e.duration() + 1);
  std::set<std::pair<std::int64_t, std::int64_t>> out = {{0, end}};
  const S::ScenePackage& pkg = *b.container->package();
  if (const auto* tracks = pkg.composition()->tracks())
    for (const S::Track* tr : *tracks)
      for (const S::Clip* c : *tr->clips()) {
        const S::SolvedInterval& span = *pkg.baked()->solved()->Get(c->interval());
        if (span.end() > span.start()) out.insert({g.frame_start(span.start()), g.frame_start(span.end())});
      }
  for (std::int64_t x : bounds) {
    for (auto r : {std::pair{x - frame, x}, std::pair{x - frame / 2, x + frame / 2}, std::pair{x, x + frame},
                   std::pair{x, x + frame / 16}, std::pair{x - frame / 16, x}, std::pair{x - 1, x + 1}})
      if (r.first >= 0) out.insert(r);
  }
  for (std::int64_t f : {std::int64_t(0), e.duration() / 2, e.duration()}) out.insert({g.frame_start(f), g.frame_start(f + 1)});
  return {out.begin(), out.end()};
}

/// The instants of [t0, t1) compared: its ends; each frame's start, its 8 shutter steps,
/// a third into it and its last Flick; and the Flick before, at and after each boundary.
std::vector<std::int64_t> instants(const SceneEvaluator& e, std::int64_t t0, std::int64_t t1,
                                   const std::vector<std::int64_t>& bounds) {
  const FrameGrid& g = e.grid();
  std::set<std::int64_t> s = {t0, t1 - 1};
  for (std::int64_t f = g.frame_at(t0); f <= g.frame_at(t1 - 1); ++f) {
    const std::int64_t start = g.frame_start(f), length = g.frame_start(f + 1) - start;
    for (std::int64_t t : e.step_times(f, {8})) s.insert(t);
    s.insert(start + length / 3);
    s.insert(start + length - 1);
  }
  for (std::int64_t x : bounds)
    for (std::int64_t t : {x - 1, x, x + 1}) s.insert(t);
  std::vector<std::int64_t> out;
  for (std::int64_t t : s)
    if (t0 <= t && t < t1) out.push_back(t);
  return out;
}

struct Tally {
  std::size_t packages = 0, ranges = 0, instants = 0, checks = 0, answers = 0, refused = 0;
  std::size_t ends = 0, own_ends = 0;  // held ends compared with clip_memo; of them, computed without it
  std::map<std::string, std::size_t> codes;
};

std::string show(const Interval& v) {
  std::ostringstream o;
  o.precision(17);
  o << "[" << v.lo << ", " << v.hi << "]" << (v.may_be_nan ? " nan?" : "");
  return o.str();
}

/// The differential test on one package: every property and component of every node,
/// every node's box and presence, over every range, at every instant. A node in `must`
/// may not be refused anything.
void contain(const Built& b, const SceneEvaluator& e, const RangeEvaluator& r, const std::string& label, Tally& tally,
             const std::set<std::uint32_t>& must = {}) {
  Oracle o(b, e);
  const std::vector<std::int64_t> bounds = boundaries(b, e);
  const std::uint32_t count = std::uint32_t(o.children.size());
  ++tally.packages;
  // Every end clip_memo gives (the memos a frame state needs) is the range's held end
  // where the range answers it, bit for bit: a read-free one computed without it too.
  if (const auto* tracks = b.container->package()->composition()->tracks())
    for (std::uint32_t k = 0; k < tracks->size(); ++k)
      for (std::uint32_t c = 0; c < tracks->Get(k)->clips()->size(); ++c) {
        ir::Diagnostics dm, dr;
        const auto memo = e.clip_memo(Memo{Memo::Kind::End, k, c}, dm);
        if (!memo || memo->values.empty()) continue;
        const std::uint64_t own = r.work().own_ends;
        const auto held = RangeProbe::held_end(r, k, c, dr);
        if (!held) continue;
        ++tally.ends;
        tally.own_ends += r.work().own_ends - own;
        bool same = held->size() == memo->values.size();
        for (std::size_t j = 0; same && j < held->size(); ++j)
          same = std::bit_cast<std::uint64_t>((*held)[j]) == std::bit_cast<std::uint64_t>(memo->values[j]);
        if (!same)
          ADD_FAILURE() << label << ": track " << k << " clip " << c << "'s held end differs from clip_memo's";
      }
  for (const auto& [t0, t1] : ranges_of(b, e, bounds)) {
    ++tally.ranges;
    const std::vector<std::int64_t> ts = instants(e, t0, t1, bounds);
    tally.instants += ts.size();
    auto where = [&](std::uint32_t n, std::int64_t t) {
      return label + ": node " + std::to_string(n) + " over [" + std::to_string(t0) + ", " + std::to_string(t1) +
             ") at " + std::to_string(t);
    };
    auto refused = [&](std::uint32_t n, const ir::Diagnostics& d, const std::string& what) {
      ++tally.refused;
      for (const ir::Diagnostic& x : d.items()) {
        ++tally.codes[std::string(x.code->code)];
        // The range follows the selection frames follow: it never asks for a memo no
        // frame state needs.
        if (x.message.find("no frame state needs it") != std::string::npos)
          ADD_FAILURE() << label << ": node " << n << "'s " << what << " asked for a memo no frame needs:\n"
                        << x.message;
      }
      if (must.count(n))
        ADD_FAILURE() << label << ": node " << n << "'s " << what << " over [" << t0 << ", " << t1
                      << ") must be enclosed, and was refused:\n"
                      << messages(d);
    };
    for (std::uint32_t n = 0; n < count; ++n) {
      for (const PropertyInfo& info : properties()) {
        if (info.components == 0) continue;
        for (std::uint32_t j = 0; j < info.components; ++j) {
          ir::Diagnostics d;
          const auto v = r.property(n, info.id, j, t0, t1, d);
          if (!v) {
            refused(n, d, std::string(info.name));
            break;
          }
          ++tally.answers;
          for (std::int64_t t : ts) {
            const double x = o.at(t).nodes[n][info.id][j];
            ++tally.checks;
            if (!v->contains(x))
              ADD_FAILURE() << where(n, t) << ": " << info.name << "[" << j << "] = " << x << " (bits "
                            << std::bit_cast<std::uint64_t>(x) << ") outside " << show(*v);
          }
        }
      }
      {
        ir::Diagnostics d;
        const auto bx = r.box(n, t0, t1, d);
        if (!bx) {
          refused(n, d, "box");
        } else {
          ++tally.answers;
          for (std::int64_t t : ts) {
            const std::array<double, 6> want = o.box(o.at(t), n);
            for (std::size_t k = 0; k < 6; ++k) {
              ++tally.checks;
              if (!bx->components[k].contains(want[k]))
                ADD_FAILURE() << where(n, t) << ": box component " << k << " = " << want[k] << " outside "
                              << show(bx->components[k]);
            }
          }
        }
      }
      {
        ir::Diagnostics d;
        const auto pr = r.visible(n, t0, t1, d);
        if (!pr) {
          refused(n, d, "presence");
        } else {
          ++tally.answers;
          for (std::int64_t t : ts) {
            const bool shown = o.at(t).nodes[n].visible;
            ++tally.checks;
            if (shown && !pr->may) ADD_FAILURE() << where(n, t) << ": visible where it may not be";
            if (!shown && pr->always) ADD_FAILURE() << where(n, t) << ": hidden where it always is visible";
          }
        }
      }
      // Footprints (whole where a fill may show, by segment or run otherwise): every node
      // of the subtree the evaluator draws a point of (a realized curve's included) has
      // a box, and each drawn point, grown by half the width its stroke is drawn at where
      // one draws (scene.h stroke_width: StrokeWidth times the inherited StrokeScale, as
      // f32), lies in one of its node's boxes.
      {
        ir::Diagnostics d;
        const auto fp = r.footprint(n, t0, t1, d);
        if (!fp) {
          refused(n, d, "footprint");
          continue;
        }
        ++tally.answers;
        std::vector<std::uint32_t> sub = {n};
        for (std::size_t k = 0; k < sub.size(); ++k)
          for (std::uint32_t c : o.children[sub[k]]) sub.push_back(c);
        for (std::uint32_t m : sub)
          for (std::int64_t t : ts) {
            const EvaluatedScene& sc = o.at(t);
            const EvaluatedNode& en = sc.nodes[m];
            // What the snapshot draws there (its draw tests; a curve whose sampling did
            // not complete is not drawn).
            const bool strokes = stroke_shows(stroke_width(en), en[P::StrokeOpacity][0]);
            if (!opacity_shows(en.opacity) || !(fill_shows(en[P::FillOpacity][0]) || strokes)) continue;
            // On screen; in the group's units below the view group (its magnification divided out).
            const double half = strokes ? std::abs(double(float(stroke_width(en)))) / 2 / o.units(sc, n) : 0;
            if (en.geometry.path && !en.geometry.path->complete) continue;
            auto p = o.path(sc, m);
            if (!p) continue;
            // Of a curve, the points its verbs end at, which are its own: between them it is within its
            // tolerance, and its cubics' control points are not drawn.
            EvaluatedPath ends;
            if (impl_of(o.e).nodes[m].curve) p->points = (ends = in_chords(*en.geometry.path)).points;
            const Mat4 w = o.in_view[n] ? o.placed(sc, m) : sc.nodes[m].world;  // n's frame, for all of it
            for (std::size_t k = 0; 2 * k + 1 < p->points.size(); ++k) {
              const double x = p->points[2 * k], y = p->points[2 * k + 1];
              if (!std::isfinite(x) || !std::isfinite(y)) continue;
              const double wx = w[0] * x + w[4] * y + w[12], wy = w[1] * x + w[5] * y + w[13];
              ++tally.checks;
              bool inside = false;
              for (const FootprintBox& f : *fp)
                inside = inside || (f.node == m && f.min[0] <= wx - half && wx + half <= f.max[0] &&
                                    f.min[1] <= wy - half && wy + half <= f.max[1]);
              if (!inside)
                ADD_FAILURE() << where(m, t) << ": a drawn point (" << wx << ", " << wy << ") with its stroke's half "
                              << "width " << half << " in no box of its node";
            }
          }
      }
    }
  }
}

/// Builds, creates both evaluators and runs the differential test.
struct Subject {
  std::unique_ptr<Built> built;
  std::optional<SceneEvaluator> e;
  std::optional<RangeEvaluator> r;
  explicit Subject(Package& s, const Later& later = {}) {
    built = build(s, later);
    if (!built) return;
    e = evaluator(*built);
    r = ranges(*built);
  }
  bool ok() const { return built && e && r; }
  void check(const std::string& label, Tally& tally, const std::set<std::uint32_t>& must = {}) const {
    contain(*built, *e, *r, label, tally, must);
  }
};

Tally& corpus_tally() {
  static Tally t;
  return t;
}

// ------------------------------------------------------------------ the corpus

// Each builds the package of a test of scene_test.cpp, captures_test.cpp or
// reads_test.cpp (named in its label), or one this file adds.
using Maker = std::function<Later(Package&)>;

std::vector<std::pair<std::string, Maker>> corpus() {
  std::vector<std::pair<std::string, Maker>> out;
  out.push_back({"scene: transforms, opacity and visibility down the tree", [](Package& s) -> Later {
                   const auto parent = s.group();
                   s.base(parent, P::Translation, constant({1, 2, 0}));
                   s.base(parent, P::Opacity, constant({0.5}));
                   const auto child = s.path(parent, unit_square());
                   s.base(child, P::Angle, constant({std::numbers::pi / 2}));
                   s.base(child, P::Scale, constant({2, 3, 1}));
                   const auto hidden = s.group(parent);
                   s.base(hidden, P::Visible, constant({0}));
                   s.path(hidden, unit_square());
                   s.t().root = s.frames(10);
                   return {};
                 }});
  out.push_back({"scene: layout boxes at key poses", [](Package& s) -> Later {
                   S::NodeKindUnion flex;
                   flex.Set(S::FlexContainerT{});
                   const auto row = s.add(std::move(flex), 0, "Row");
                   s.base(row, P::Translation, constant({1, 2, 0}));
                   const auto plain = s.path(row, unit_square());
                   const auto offset = s.path(row, unit_square());
                   s.base(offset, P::Translation, constant({0.25, 0.5, 0}));
                   s.base(offset, P::Angle, constant({std::numbers::pi / 2}));
                   const auto free = s.path(row, unit_square());
                   s.base(free, P::Translation, constant({5, 5, 0}));
                   s.t().root = s.frames(60);
                   return poses({{plain, 10, 1, 0}, {offset, 10, 4, 0}, {plain, 40, 1, 0}, {offset, 40, 4.5, 0}});
                 }});
  out.push_back({"scene: tracks on solved spans (tween, additive, expression clip)", [](Package& s) -> Later {
                   const auto shape = s.path(0, unit_square());
                   s.base(shape, P::Opacity, constant({0.2}));
                   const auto a = s.frames(10), gap = s.frames(5), c = s.frames(10);
                   s.t().root = s.seq({s.frames(3), a, gap, c, s.frames(5)});
                   s.tween(shape, P::Opacity, a, constant({0}), constant({0.8}));
                   s.tween(shape, P::Opacity, gap, constant({0}), constant({0.1}), S::ClipMode::Additive);
                   const E p = s.b.param(0);
                   s.tween(shape, P::Opacity, c, from_current(), constant({0.5}), S::ClipMode::Absolute, 0,
                           (p * p).id);
                   s.expr_clip(shape, P::Translation, a,
                               {(3.0 * s.b.param(0)).id, s.b.constant(0).id, s.b.constant(0).id});
                   return {};
                 }});
  out.push_back({"scene: a sampled curve and a path of every verb", [](Package& s) -> Later {
                   const auto g = s.group();
                   s.sampled(g, -1, 1, 1, {1, 0.25, 0, 0.25, 1});
                   s.sampled(0, 0, 4, 1, {0, 1, std::nan(""), 3, 4});
                   const auto v = s.path(g, every_verb());
                   const auto iv = s.frames(20);
                   s.t().root = s.seq({iv, s.frames(5)});
                   s.tween(g, P::Translation, iv, constant({0, 0, 0}), constant({2, -1, 0}));
                   s.tween(v, P::Angle, iv, constant({0}), constant({1.5}));
                   return {};
                 }});
  out.push_back({"scene: a typeset text's outlines under a moving group", [](Package& s) -> Later {
                   const auto g = s.group();
                   const auto t = text(s, g);
                   const auto iv = s.frames(12);
                   s.t().root = s.seq({iv, s.frames(3)});
                   s.tween(g, P::Scale, iv, constant({1, 1, 1}), constant({2, 0.5, 1}));
                   return typeset(t, every_verb());
                 }});
  out.push_back({"reads: a tracker drives a translation", [](Package& s) -> Later {
                   const auto t = tracker(s);
                   const auto iv = s.frames(30);
                   s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
                   s.base(t, P::Value, constant({0, 0}));
                   s.tween(t, P::Value, iv, from_current(), constant({3, 0}));
                   const auto b = s.path(0, unit_square());
                   s.base(b, P::Translation, expr({(read(s, t, C::Property, 0, P::Value) * 2.0).id,
                                                   s.b.constant(1).id, s.b.constant(0).id}));
                   return {};
                 }});
  out.push_back({"reads: world and box reads see the ancestor's layout origin", [](Package& s) -> Later {
                   S::NodeKindUnion flex;
                   flex.Set(S::FlexContainerT{});
                   const auto row = s.add(std::move(flex), 0, "Row");
                   s.base(row, P::Translation, constant({1, 0, 0}));
                   const auto sq = s.path(row, unit_square());
                   const auto iv = s.frames(20);
                   s.t().root = s.seq({iv, s.frames(5)});
                   s.tween(row, P::Translation, iv, from_current(), constant({2, 1, 0}));
                   const auto b = s.group();
                   s.base(b, P::Translation, expr({read(s, sq, C::World, 12).id, read(s, sq, C::AnchorBox, 4).id,
                                                   read(s, row, C::PointsBox, 3).id}));
                   s.path(b, unit_square());
                   return poses({{sq, 0, 3, 0}, {sq, 8, 4, 0.5}});
                 }});
  out.push_back({"reads: read-dependent clip ends", [](Package& s) -> Later {
                   const auto t = tracker(s);
                   const auto a = s.frames(12), b = s.frames(12), c = s.frames(12);
                   s.t().root = s.seq({a, b, c});
                   s.base(t, P::Value, constant({0, 0}));
                   s.tween(t, P::Value, b, from_current(), constant({3, 0}));
                   const auto n = s.path(0, unit_square());
                   s.tween(n, P::Translation, b, from_current(),
                           expr({(read(s, t, C::Property, 0, P::Value) * 2.0).id, s.b.constant(1).id,
                                 s.b.constant(0).id}));
                   s.tween(n, P::Translation, c, from_current(), constant({0, 0, 0}));
                   s.tween(n, P::Opacity, c, expr({(read(s, t, C::Property, 0, P::Value) / 6.0).id}), constant({0}));
                   return {};
                 }});
  out.push_back({"captures: relative clips compose", [](Package& s) -> Later {
                   const auto a = s.path(0, unit_square());
                   const auto one = s.frames(10), two = s.frames(10);
                   s.t().root = s.seq({one, two, s.frames(5)});
                   for (auto [iv, k] : {std::pair{one, 2.0}, std::pair{two, 3.0}}) {
                     const E f = 1.0 + (k - 1.0) * s.b.param(0);
                     progress(s, a, P::Scale, iv, {s.b.param(1) * f, s.b.param(2) * f, s.b.param(3) * f});
                   }
                   return {};
                 }});
  out.push_back({"captures: a turn about a point", [](Package& s) -> Later {
                   const auto pivot = s.group();
                   const auto dot = s.path(0, unit_square());
                   const auto move = s.frames(20), turn = s.frames(30);
                   s.t().root = s.seq({move, turn, s.frames(5)});
                   s.base(dot, P::Translation, constant({3, 1, 0}));
                   s.tween(pivot, P::Translation, move, from_current(), constant({1, 1, 0}));
                   s.tween(pivot, P::Translation, turn, constant({5, 5, 0}), constant({5, 5, 0}));
                   const E cx = captured(s, pivot, C::Property, 0), cy = captured(s, pivot, C::Property, 1);
                   const E angle = s.b.param(0) * (std::numbers::pi / 2);
                   const E dx = s.b.param(1) - cx, dy = s.b.param(2) - cy;
                   progress(s, dot, P::Translation, turn,
                            {cx + dx * cos(angle) - dy * sin(angle), cy + dx * sin(angle) + dy * cos(angle),
                             s.b.param(3)});
                   return {};
                 }});
  out.push_back({"captures: a group scales about its centre at the start", [](Package& s) -> Later {
                   const auto g = s.group();
                   const auto a = s.path(g, unit_square());
                   const auto b = s.path(g, unit_square());
                   const auto move = s.frames(30), grow = s.frames(30);
                   s.t().root = s.seq({move, grow, s.frames(5)});
                   s.base(b, P::Translation, constant({4, 0, 0}));
                   s.tween(a, P::Translation, move, from_current(), constant({0, 2, 0}));
                   s.tween(b, P::Translation, grow, constant({10, 0, 0}), constant({10, 0, 0}));
                   const E cx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
                   const E cy = (captured(s, g, C::AnchorBox, 1) + captured(s, g, C::AnchorBox, 4)) * 0.5;
                   const E f = 1.0 + s.b.param(0);
                   progress(s, g, P::Scale, grow, {s.b.param(1) * f, s.b.param(2) * f, s.b.param(3) * f});
                   progress(s, g, P::Translation, grow,
                            {cx + (s.b.param(1) - cx) * f, cy + (s.b.param(2) - cy) * f, s.b.param(3)});
                   return {};
                 }});
  for (bool step : {true, false})
    out.push_back({std::string("captures: an end reads the left limit of its instant, ") + (step ? "step" : "clip"),
                   [step](Package& s) -> Later {
                     const auto y = tracker(s);
                     const auto a = s.path(0, unit_square());
                     s.base(y, P::Value, constant({2, 0}));
                     const auto p = s.frames(10), after = step ? s.elastic(0) : s.frames(10);
                     s.t().root = s.seq({p, after, s.frames(10)});
                     s.tween(a, P::Translation, p, constant({0, 0, 0}),
                             expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
                     s.tween(y, P::Value, after, constant({7, 0}), constant({7, 0}));
                     return {};
                   }});
  out.push_back({"captures: a step reads the steps it reads", [](Package& s) -> Later {
                   const auto y = tracker(s);
                   const auto n = s.path(0, unit_square());
                   s.base(y, P::Value, constant({2, 0}));
                   const auto z1 = s.elastic(0), z2 = s.elastic(0);
                   s.t().root = s.seq({s.frames(5), s.par({z1, z2}), s.frames(5)});
                   s.tween(y, P::Value, z1, constant({7, 0}), constant({7, 0}));
                   s.tween(n, P::Translation, z2, constant({0, 0, 0}),
                           expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
                   return {};
                 }});
  out.push_back({"captures: a clip starting at an end captures what the end holds", [](Package& s) -> Later {
                   const auto a = s.path(0, unit_square());
                   const auto b = s.path(0, unit_square());
                   const auto one = s.frames(10), two = s.frames(10);
                   s.t().root = s.seq({one, two, s.frames(5)});
                   s.base(b, P::Translation, constant({3, 0, 0}));
                   s.tween(a, P::Translation, one, constant({0, 0, 0}),
                           expr({read(s, b, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
                   progress(s, b, P::Translation, two,
                            {captured(s, a, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
                   return {};
                 }});
  out.push_back({"captures: clips starting together share their instant", [](Package& s) -> Later {
                   const auto g = s.group();
                   std::uint32_t m[3];
                   for (auto& x : m) x = s.path(g, unit_square());
                   s.base(m[1], P::Translation, constant({4, 0, 0}));
                   s.base(m[2], P::Translation, constant({0, 2, 0}));
                   const auto lift = s.elastic(0), grow = s.frames(10);
                   s.t().root = s.seq({s.frames(10), lift, grow, s.frames(3)});
                   s.tween(m[2], P::Translation, lift, constant({0, 4, 0}), constant({0, 4, 0}));
                   const E cx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
                   const E cy = (captured(s, g, C::AnchorBox, 1) + captured(s, g, C::AnchorBox, 4)) * 0.5;
                   for (auto x : m)
                     progress(s, x, P::Translation, grow,
                              {cx + (s.b.param(1) - cx) * (1.0 + s.b.param(0)),
                               cy + (s.b.param(2) - cy) * (1.0 + s.b.param(0)), s.b.param(3)});
                   return {};
                 }});
  out.push_back({"captures: an end at a layout change reads the pose before", [](Package& s) -> Later {
                   S::NodeKindUnion flex;
                   flex.Set(S::FlexContainerT{});
                   const auto row = s.add(std::move(flex), 0, "Row");
                   const auto sq = s.path(row, unit_square());
                   const auto a = s.path(0, unit_square()), b = s.path(0, unit_square());
                   const auto one = s.frames(10), two = s.frames(10);
                   s.t().root = s.seq({one, two, s.frames(5)});
                   s.tween(a, P::Translation, one, constant({0, 0, 0}),
                           expr({read(s, sq, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
                   progress(s, b, P::Translation, two, {captured(s, sq, C::World, 12), s.b.param(2), s.b.param(3)});
                   return poses({{sq, 0, 1, 0}, {sq, 10, 7, 0}});
                 }});
  out.push_back({"captures: seconds since a progress clip's start", [](Package& s) -> Later {
                   const auto y = tracker(s);
                   s.base(y, P::Value, constant({2, 0}));
                   const auto iv = s.frames(20);
                   s.t().root = s.seq({s.frames(3), iv, s.frames(5)});
                   progress(s, y, P::Value, iv, {s.b.param(1) + s.b.param(3), s.b.param(2)});
                   const auto n = s.path(0, unit_square());
                   s.base(n, P::Translation, expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id,
                                                   s.b.constant(0).id}));
                   return {};
                 }});
  for (bool released : {true, false})
    out.push_back({std::string("release: absolute and additive clips, ") + (released ? "released" : "held"),
                   [released](Package& s) -> Later {
                     const auto a = s.path(0, unit_square()), b = s.path(0, unit_square());
                     s.base(a, P::Opacity, expr({(s.b.time() * 0.1).id}));
                     s.base(b, P::Opacity, constant({0.8}));
                     s.base(b, P::Translation, constant({1, 0, 0}));
                     const auto before = s.frames(10), move = s.frames(10);
                     s.t().root = s.seq({before, move, s.frames(10)});
                     s.tween(b, P::Opacity, before, constant({0.8}), constant({0.3}));
                     s.tween(a, P::Opacity, move, from_current(), constant({1}));
                     s.tween(b, P::Opacity, move, from_current(), constant({1}));
                     s.tween(b, P::Translation, before, constant({0, 0, 0}), constant({2, 0, 0}),
                             S::ClipMode::Additive);
                     if (released) {
                       s.track(a, P::Opacity).clips[0]->release = true;
                       s.track(b, P::Opacity).clips[1]->release = true;
                       s.track(b, P::Translation).clips[0]->release = true;
                     }
                     return {};
                   }});
  out.push_back({"added: trim held constant, then animated", [](Package& s) -> Later {
                   const auto a = s.path(0, every_verb());
                   s.base(a, P::TrimEnd, constant({0.5}));
                   const auto b = s.path(0, unit_square());
                   const auto hold = s.frames(10), trim = s.frames(10);
                   s.t().root = s.seq({hold, trim, s.frames(5)});
                   s.tween(b, P::TrimEnd, trim, constant({0.25}), constant({1}));
                   s.tween(a, P::Translation, hold, constant({0, 0, 0}), constant({1, 1, 0}));
                   const auto r = s.group();
                   s.base(r, P::Translation, expr({read(s, a, C::PointsBox, 3).id, s.b.constant(0).id,
                                                   s.b.constant(0).id}));
                   return {};
                 }});
  out.push_back({"added: stroke scales down the tree (constant, zero and negative, tweened, an expression)",
                 [](Package& s) -> Later {
                   const auto g = s.group();
                   s.base(g, P::StrokeScale, constant({3}));
                   const auto inner = s.group(g);
                   const auto a = s.path(g, unit_square());
                   s.base(a, P::StrokeWidth, constant({0.2}));
                   const auto b = s.path(inner, every_verb());
                   s.base(b, P::Translation, constant({2, 0, 0}));
                   s.sampled(inner, -1, 1, 1, {1, 0.25, 0, 0.25, 1});
                   const auto flip = s.group();
                   s.base(flip, P::StrokeScale, constant({-1}));
                   const auto back = s.path(flip, unit_square());  // -1 * -2: drawn
                   s.base(back, P::StrokeScale, constant({-2}));
                   const auto gone = s.path(flip, unit_square());  // -1: not drawn
                   s.base(gone, P::Translation, constant({0, 3, 0}));
                   const auto off = s.group();
                   s.base(off, P::StrokeScale, constant({0}));
                   s.path(off, unit_square());
                   const auto waving = s.path(0, every_verb());
                   s.base(waving, P::StrokeScale, expr({(2.0 + sin(s.b.time() * 3.0)).id}));
                   const auto iv = s.frames(10), dip = s.frames(10);
                   s.t().root = s.seq({s.frames(3), iv, dip, s.frames(5)});
                   s.tween(inner, P::StrokeScale, iv, constant({0.5}), constant({4}));
                   s.tween(g, P::StrokeScale, dip, from_current(), constant({-1}));
                   return {};
                 }});
  return out;
}

TEST(RangeEvaluator, TheEvaluatorsTestPackagesAreContained) {
  for (auto& [label, make] : corpus()) {
    Package s;
    const Later later = make(s);
    Subject x(s, later);
    ASSERT_TRUE(x.ok()) << label;
    x.check(label, corpus_tally());
  }
}

// ------------------------------------------------------------------ generated packages

/// A seeded small scene: a tree of groups, paths, sampled curves and trackers; tweens
/// (constant, from the current value, to an expression of time, with a rate), expression
/// and progress clips, additive clips, zero-length steps, released clips; live reads of
/// properties, worlds and boxes, reads of reads, captures; layout poses.
std::unique_ptr<Package> generate(std::uint32_t seed, Later& later) {
  std::mt19937 rng(seed);
  auto pick = [&](std::uint32_t n) { return std::uint32_t(rng() % n); };
  auto real = [&](double lo, double hi) { return lo + (hi - lo) * (double(rng() % 10000) / 10000.0); };
  auto out = std::make_unique<Package>();
  Package& s = *out;
  std::vector<std::uint32_t> ivs;
  for (int k = 0; k < 5; ++k) ivs.push_back(pick(4) == 0 ? s.elastic(0) : s.frames(3 + std::int64_t(pick(12))));
  std::vector<std::uint32_t> seq = ivs;
  seq.push_back(s.frames(4));
  s.t().root = s.seq(seq);
  std::vector<std::uint32_t> groups = {0}, nodes, paths, trackers;
  const std::uint32_t count = 4 + pick(4);
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t parent = groups[pick(std::uint32_t(groups.size()))];
    std::uint32_t n = 0;
    switch (pick(6)) {
      case 0:
      case 1:
        n = s.group(parent);
        groups.push_back(n);
        break;
      case 2:
        n = s.path(parent, unit_square());
        paths.push_back(n);
        break;
      case 3:
        n = s.path(parent, every_verb());
        paths.push_back(n);
        break;
      case 4:
        n = s.sampled(parent, -1, 1, 1, {real(-1, 1), real(-1, 1), real(-1, 1), real(-1, 1)});
        break;
      default:
        n = tracker(s);
        trackers.push_back(n);
        s.base(n, P::Value, constant({real(-2, 2), 0}));
        nodes.push_back(n);
        continue;
    }
    nodes.push_back(n);
    s.base(n, P::Translation, constant({real(-3, 3), real(-3, 3), 0}));
    if (pick(2)) s.base(n, P::Angle, constant({real(-1, 1)}));
    if (pick(2)) s.base(n, P::Scale, constant({real(0.5, 2), real(0.5, 2), 1}));
  }
  // A value of a node other than `self`: a property, a world element or a box component.
  auto some_read = [&](std::uint32_t self, bool capture) -> std::optional<E> {
    const std::uint32_t target = nodes[pick(std::uint32_t(nodes.size()))];
    if (target == self) return std::nullopt;
    const bool is_tracker = std::count(trackers.begin(), trackers.end(), target) != 0;
    switch (is_tracker ? 0 : pick(4)) {
      case 0:
        return is_tracker ? read(s, target, C::Property, 0, P::Value, capture)
                          : read(s, target, C::Property, pick(2), P::Translation, capture);
      case 1:
        return read(s, target, C::World, pick(2) ? 12 : 13, P::Translation, capture);
      case 2:
        return read(s, target, C::AnchorBox, pick(6), P::Translation, capture);
      default:
        return read(s, target, C::PointsBox, pick(6), P::Translation, capture);
    }
  };
  std::set<std::tuple<std::uint32_t, P, std::uint32_t>> used;
  const std::uint32_t clips = 3 + pick(6);
  for (std::uint32_t k = 0; k < clips; ++k) {
    const std::uint32_t n = nodes[pick(std::uint32_t(nodes.size()))];
    const bool is_tracker = std::count(trackers.begin(), trackers.end(), n) != 0;
    const P property = is_tracker ? P::Value
                                  : std::array{P::Translation, P::Translation, P::Angle, P::Scale, P::Opacity,
                                               P::Visible}[pick(6)];
    const std::uint32_t comps = property_info(property)->components;
    const std::uint32_t iv = ivs[pick(std::uint32_t(ivs.size()))];
    const bool additive = property != P::Visible && pick(4) == 0;
    if (!additive && !used.insert({n, property, iv}).second) continue;
    auto values = [&](double lo, double hi) {
      std::vector<double> v(comps, 0.0);
      for (std::uint32_t j = 0; j < comps; ++j) v[j] = real(lo, hi);
      if (property == P::Scale) v[2] = 1;
      if (property == P::Visible) v[0] = double(pick(2));
      if (property == P::Translation) v[2] = 0;
      return v;
    };
    const double lo = property == P::Scale ? 0.5 : property == P::Opacity ? 0 : -3;
    const double hi = property == P::Scale ? 2 : property == P::Opacity ? 1 : 3;
    const S::ClipMode mode = additive ? S::ClipMode::Additive : S::ClipMode::Absolute;
    switch (property == P::Visible ? 0 : pick(7)) {
      case 0:
        s.tween(n, property, iv, constant(values(lo, hi)), constant(values(lo, hi)), mode);
        break;
      case 1:
        if (additive) continue;
        s.tween(n, property, iv, from_current(), constant(values(lo, hi)), mode, 0,
                pick(2) ? (s.b.param(0) * s.b.param(0)).id : kNone);
        break;
      case 2: {
        std::vector<std::uint32_t> to;
        for (double v : values(lo, hi)) to.push_back((v + 0.25 * sin(s.b.time() * real(1, 4))).id);
        s.tween(n, property, iv, constant(values(lo, hi)), expr(to), mode);
        break;
      }
      case 3: {
        std::vector<std::uint32_t> e;
        for (double v : values(lo, hi)) e.push_back((v + 0.5 * sin(s.b.param(0) * real(1, 6))).id);
        s.expr_clip(n, property, iv, e, mode);
        break;
      }
      case 4: {
        if (additive) continue;
        std::vector<E> e;
        const std::vector<double> d = values(-1, 1);
        for (std::uint32_t j = 0; j < comps; ++j)
          e.push_back(s.b.param(1 + j) + (property == P::Scale ? 0.0 : d[j]) * s.b.param(0));
        progress(s, n, property, iv, e);
        break;
      }
      case 5: {  // a progress clip that captures another node, plus a live read
        if (additive) continue;
        auto c = some_read(n, true);
        auto l = some_read(n, false);
        if (!c || !l) continue;
        std::vector<E> e;
        for (std::uint32_t j = 0; j < comps; ++j)
          e.push_back(j == 0 && property != P::Scale ? s.b.param(1) + (*c - s.b.param(1)) * s.b.param(0) +
                                                           0.1 * (*l) * s.b.param(0)
                                                     : s.b.param(1 + j));
        progress(s, n, property, iv, e);
        break;
      }
      default: {  // a tween to a live read
        auto l = some_read(n, false);
        if (!l) continue;
        std::vector<std::uint32_t> to;
        const std::vector<double> v = values(lo, hi);
        for (std::uint32_t j = 0; j < comps; ++j)
          to.push_back(j == 0 && property != P::Scale ? (0.5 * (*l) + v[j]).id : s.b.constant(v[j]).id);
        s.tween(n, property, iv, constant(values(lo, hi)), expr(to), mode);
        break;
      }
    }
    if (!additive && pick(6) == 0) {
      auto& list = s.track(n, property).clips;
      list.back()->release = true;
    }
  }
  // A base value that reads another node, live.
  if (pick(2)) {
    const std::uint32_t n = nodes[pick(std::uint32_t(nodes.size()))];
    if (!std::count(trackers.begin(), trackers.end(), n))
      if (auto l = some_read(n, false))
        for (auto& p : s.pkg->composition->nodes[n]->properties)
          if (p->id == P::Translation) p->value = expr({(*l * 0.5).id, s.b.constant(real(-1, 1)).id, s.b.constant(0).id});
  }
  // Stroke scales down the tree (scene.cpp's paint step: a footprint's stroke test and reach
  // take StrokeWidth times their product), from a stream of their own so that each seed's scene
  // is otherwise what it was: constant (0 and negative among them), tweened, an expression
  // of time, an expression clip; and some wider strokes.
  std::mt19937 style(seed ^ 0x9e3779b9u);
  auto spick = [&](std::uint32_t n) { return std::uint32_t(style() % n); };
  auto sreal = [&](double lo, double hi) { return lo + (hi - lo) * (double(style() % 10000) / 10000.0); };
  std::vector<std::uint32_t> drawn = groups;
  for (std::uint32_t n : nodes)
    if (!std::count(trackers.begin(), trackers.end(), n) && !std::count(groups.begin(), groups.end(), n))
      drawn.push_back(n);
  for (std::uint32_t n : drawn) {
    const std::uint32_t iv = ivs[spick(std::uint32_t(ivs.size()))];
    switch (spick(7)) {
      case 0: s.base(n, P::StrokeScale, constant({sreal(0.25, 4)})); break;
      case 1: s.base(n, P::StrokeScale, constant({spick(2) ? 0.0 : -sreal(0.5, 2)})); break;
      case 2: s.tween(n, P::StrokeScale, iv, constant({sreal(-1, 3)}), constant({sreal(0.25, 4)})); break;
      case 3: s.base(n, P::StrokeScale, expr({(sreal(1, 3) + sin(s.b.time() * sreal(1, 4))).id})); break;
      case 4: s.expr_clip(n, P::StrokeScale, iv, {(sreal(0.5, 2) + sin(s.b.param(0) * sreal(1, 6))).id}); break;
      default: break;
    }
    if (!std::count(groups.begin(), groups.end(), n) && spick(3) == 0)
      s.base(n, P::StrokeWidth, constant({sreal(0.05, 0.5)}));
  }
  // Skews, from a stream of their own too: constant, tweened, an expression of time, an expression clip.
  std::mt19937 slant(seed ^ 0x51ed270bu);
  auto kpick = [&](std::uint32_t n) { return std::uint32_t(slant() % n); };
  auto kreal = [&](double lo, double hi) { return lo + (hi - lo) * (double(slant() % 10000) / 10000.0); };
  for (std::uint32_t n : drawn) {
    const std::uint32_t iv = ivs[kpick(std::uint32_t(ivs.size()))];
    switch (kpick(6)) {
      case 0: s.base(n, P::Skew, constant({kreal(-2, 2), kreal(-1, 1), kreal(-1, 1)})); break;
      case 1: s.tween(n, P::Skew, iv, constant({kreal(-2, 2), 0, 0}), constant({kreal(-2, 2), 0, 0})); break;
      case 2: s.base(n, P::Skew, expr({sin(s.b.time() * kreal(1, 4)).id, s.b.constant(0).id, s.b.constant(0).id})); break;
      case 3:
        s.expr_clip(n, P::Skew, iv, {(kreal(-1, 1) + sin(s.b.param(0) * kreal(1, 6))).id, s.b.constant(0).id, s.b.constant(0).id});
        break;
      default: break;
    }
  }
  std::vector<Pose> list;
  for (std::uint32_t n : paths)
    if (pick(3) == 0) {
      list.push_back({n, 0, real(-2, 2), real(-2, 2)});
      list.push_back({n, std::int64_t(1 + pick(30)), real(-2, 2), real(-2, 2)});
    }
  if (!list.empty()) later = poses(std::move(list));
  return out;
}

TEST(RangeEvaluator, GeneratedPackagesAreContained) {
  Tally& tally = corpus_tally();
  std::size_t built = 0;
  for (std::uint32_t seed = 1; seed <= 60; ++seed) {
    Later later;
    auto s = generate(seed, later);
    // A seed whose scene the build refuses (a read cycle, a tie of steps) is skipped:
    // the build decides it, deterministically.
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = s->wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    if (!pb || !ir::validate_stage(*pb, d) || !ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d) ||
        !ir::bake_stage(*pb, d) || !ir::entity_stage(*pb, d))
      continue;
    if (later) later(*pb);
    auto bp = pb->finish(d);
    if (!bp) continue;
    Built b;
    b.file = std::move(bp->file);
    b.container = ir::parse_container(b.file, ir::Verify::Full, d);
    ASSERT_TRUE(b.container);
    ir::Diagnostics ed;
    auto e = SceneEvaluator::create(*b.container, ed);
    if (!e) continue;
    auto r = ranges(b);
    ASSERT_TRUE(r) << seed;
    ++built;
    contain(b, *e, *r, "seed " + std::to_string(seed), tally);
  }
  EXPECT_GE(built, 30u);
}

TEST(RangeEvaluator, DISABLED_Figures) {
  // The differential test's counts, for the report: run after the two tests above.
  const Tally& t = corpus_tally();
  std::printf("packages %zu, ranges %zu, instants %zu, answers %zu, refused %zu, checks %zu\n", t.packages, t.ranges,
              t.instants, t.answers, t.refused, t.checks);
  for (const auto& [code, n] : t.codes) std::printf("  %s %zu\n", code.c_str(), n);
  std::printf("held ends equal to clip_memo's %zu, of them computed without it %zu\n", t.ends, t.own_ends);
}

// ------------------------------------------------------------------ must accept

TEST(RangeEvaluator, BoundaryStatesMixedAtOneFrame) {
  // At frame 10: a step on a tracker (2 -> 5), a tween on it from an explicit 7, and a
  // clip on another node that captures it: the capture takes the step applied and the
  // tween left out (state 2), 5; the frame shows the tween's 7.
  Package s;
  const auto y = tracker(s);
  const auto x = s.path(0, unit_square());
  s.base(y, P::Value, constant({2, 0}));
  const auto step = s.elastic(0), tw = s.frames(20), pc = s.frames(20);
  s.t().root = s.seq({s.frames(10), s.par({step, tw, pc}), s.frames(10)});
  s.tween(y, P::Value, step, constant({5, 0}), constant({5, 0}));
  s.tween(y, P::Value, tw, constant({7, 0}), constant({9, 0}));
  progress(s, x, P::Translation, pc,
           {captured(s, y, C::Property, 0, P::Value) + s.b.param(0), s.b.param(2), s.b.param(3)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("mixed boundary states", tally, {0, y, x});
  ir::Diagnostics d;
  const std::int64_t f = s.frame;
  // From the capture, 5, to 6 at the clip's end: exactly where the evaluator puts it.
  const auto v = t.r->property(x, P::Translation, 0, 10 * f, 30 * f, d);
  ASSERT_TRUE(v) << messages(d);
  EXPECT_EQ(t.e->evaluate(10 * f).nodes[x][P::Translation][0], 5);
  EXPECT_LE(v->lo, 5);
  EXPECT_GE(v->hi, 6);
  EXPECT_LT(v->hi, 6 + 1e-12);
}

TEST(RangeEvaluator, CapturedReadsDifferFromTheLiveValues) {
  // b captures a's x at its start while a keeps moving through b's clip.
  Package s;
  const auto a = s.path(0, unit_square()), b = s.path(0, unit_square());
  const auto move = s.frames(30), follow = s.frames(20);
  s.t().root = s.seq({s.frames(5), s.par({move, s.seq({s.frames(5), follow})}), s.frames(5)});
  s.tween(a, P::Translation, move, constant({0, 0, 0}), constant({6, 0, 0}));
  progress(s, b, P::Translation, follow,
           {captured(s, a, C::Property, 0) + s.b.param(0), read(s, a, C::Property, 0) * 0.5, s.b.param(3)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("captured and live reads", tally, {0, a, b});
}

TEST(RangeEvaluator, ALiveReadOfAMovingBoxTwoReadsDeep) {
  // a moves; b sits at a's box's right edge, read live; c at b's box's top.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(30);
  s.t().root = s.seq({s.frames(3), iv, s.frames(3)});
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({4, 2, 0}));
  const auto b = s.path(0, unit_square());
  s.base(b, P::Translation, expr({(read(s, a, C::PointsBox, 3) + 1.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto c = s.path(0, unit_square());
  s.base(c, P::Translation, expr({s.b.constant(0).id, (read(s, b, C::AnchorBox, 4) + 1.0).id, s.b.constant(0).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("a live read two deep", tally, {0, a, b, c});
}

TEST(RangeEvaluator, AdditiveClipsOverATween) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto move = s.frames(20), wobble = s.frames(10);
  s.t().root = s.seq({s.par({move, s.seq({s.frames(5), wobble})}), s.frames(5)});
  s.tween(a, P::Translation, move, constant({0, 0, 0}), constant({4, 0, 0}));
  s.tween(a, P::Translation, wobble, constant({0, 0, 0}), constant({0, 1, 0}), S::ClipMode::Additive);
  s.expr_clip(a, P::Translation, wobble, {(0.25 * sin(s.b.param(0) * 7.0)).id, s.b.constant(0).id, s.b.constant(0).id},
              S::ClipMode::Additive);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("additive clips over a tween", tally, {0, a});
}

TEST(RangeEvaluator, UnderAnAnimatedAncestorWithALayoutStep) {
  Package s;
  const auto g = s.group();
  const auto a = s.path(g, unit_square());
  const auto iv = s.frames(30);
  s.t().root = s.seq({iv, s.frames(5)});
  s.tween(g, P::Translation, iv, constant({0, 0, 0}), constant({3, 1, 0}));
  s.tween(g, P::Angle, iv, constant({0}), constant({1}));
  Subject t(s, poses({{a, 0, 1, 0}, {a, 12, 2, -1}}));
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("an animated ancestor and a layout step", tally, {0, g, a});
}

// ------------------------------------------------------------------ tightening

double width(const Interval& v) { return v.hi - v.lo; }
/// One ulp at |v|'s magnitude, at least 1's.
double ulp(double v) {
  const double m = std::max(1.0, std::abs(v));
  return std::nextafter(m, 2 * m) - m;
}

TEST(RangeEvaluator, ConstantOverTheRangeIsThePointValue) {
  // A held tween end, a constant transform and an unturned square: the evaluator's
  // values themselves (width 0). A constant turn: within 2 ulps per entry of the turn's
  // cosine and sine (a library's sincos and cos may differ by one), stated below.
  Package s;
  const auto g = s.group();
  s.base(g, P::Translation, constant({1.25, -2, 0}));
  s.base(g, P::Scale, constant({2, 3, 1}));
  const auto a = s.path(g, every_verb());
  const auto turned = s.path(0, unit_square());
  s.base(turned, P::Angle, constant({0.7}));
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(20)});
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({0.1, 0.3, 0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  const EvaluatedScene at = t.e->evaluate(15 * f);
  Oracle o(*t.built, *t.e);
  ir::Diagnostics d;
  for (auto [t0, t1] : {std::pair{12 * f, 13 * f}, std::pair{12 * f, 12 * f + 1}, std::pair{11 * f, 29 * f}}) {
    const auto x = t.r->property(a, P::Translation, 0, t0, t1, d);
    ASSERT_TRUE(x) << messages(d);
    EXPECT_TRUE(x->is_point());
    EXPECT_EQ(x->lo, at.nodes[a][P::Translation][0]);
    const auto bx = t.r->box(g, t0, t1, d);
    ASSERT_TRUE(bx) << messages(d);
    const auto want = o.box(at, g);
    for (std::size_t k = 0; k < 6; ++k) {
      EXPECT_TRUE(bx->components[k].is_point()) << k << show(bx->components[k]);
      EXPECT_EQ(bx->components[k].lo, want[k]) << k;
    }
    const auto tb = t.r->box(turned, t0, t1, d);
    ASSERT_TRUE(tb) << messages(d);
    const auto tw = o.box(at, turned);
    for (std::size_t k = 0; k < 6; ++k) {
      EXPECT_TRUE(tb->components[k].contains(tw[k]));
      // A corner is cos +- sin, each from a cosine and sine one ulp wide: within 8 ulps.
      EXPECT_LE(width(tb->components[k]), 8 * ulp(tw[k])) << k << show(tb->components[k]);
    }
  }
}

struct Halving {
  std::vector<std::pair<std::int64_t, double>> widths;  // range length, enclosure width
};

/// A tween of x from 0 to 10 over 60 frames: the enclosure over [t0, t0 + L) for L
/// halving from 32 frames to one Flick, of the property and of the square's box.
Halving halving(bool expression) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(60);
  s.t().root = s.seq({iv, s.frames(5)});
  if (expression)
    s.expr_clip(a, P::Translation, iv, {(10.0 * sin(s.b.param(0) * 1.3)).id, s.b.constant(0).id, s.b.constant(0).id});
  else
    s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({10, 0, 0}));
  Subject t(s);
  Halving out;
  if (!t.ok()) return out;
  const std::int64_t t0 = 13 * s.frame + 12345;
  ir::Diagnostics d;
  for (std::int64_t length = 32 * s.frame; length >= 1; length /= 2) {
    const auto v = t.r->property(a, P::Translation, 0, t0, t0 + length, d);
    const auto b = t.r->box(a, t0, t0 + length, d);
    if (!v || !b) {
      ADD_FAILURE() << messages(d);
      return out;
    }
    EXPECT_LE(width(b->components[0]), width(*v) + 4 * ulp(10)) << length;  // the box's min x moves with x
    out.widths.push_back({length, width(*v)});
  }
  return out;
}

TEST(RangeEvaluator, ALinearTweenTightensWithTheRange) {
  // Exact for a linear tween: 10 L / length of the clip, up to the ulps the progress and
  // the mix are widened by. The excess over that stays within 16 ulps of 10 at every
  // length down to one Flick, so it halves with the range until it reaches them.
  const Halving h = halving(false);
  ASSERT_FALSE(h.widths.empty());
  const double clip = double(60 * (kFlicksPerSecond / 60));
  const double ulp10 = std::nextafter(10.0, 20.0) - 10.0;
  for (auto [length, w] : h.widths) {
    const double truth = 10 * double(length) / clip;
    EXPECT_GE(w, truth * (1 - 1e-12)) << length;
    EXPECT_LE(w - truth, 16 * ulp10) << length;
  }
}

TEST(RangeEvaluator, AnExpressionClipTightensWithTheRange) {
  // 10 sin(1.3 s), increasing over every range asked: the true range is its values at
  // the ends, and the enclosure exceeds it by rounding only (1e-13), at every length
  // down to one Flick, where the width is 1.8e-8.
  const Halving h = halving(true);
  ASSERT_GE(h.widths.size(), 2u);
  const double s0 = double(13 * (kFlicksPerSecond / 60) + 12345) / double(kFlicksPerSecond);
  for (auto [length, w] : h.widths) {
    const double s1 = s0 + double(length) / double(kFlicksPerSecond);
    const double truth = 10 * (std::sin(1.3 * s1) - std::sin(1.3 * s0));
    EXPECT_GE(w, truth - 1e-14) << length;
    EXPECT_LE(w - truth, 1e-13) << length;
  }
}

TEST(RangeEvaluator, DISABLED_TighteningFigures) {
  for (bool expression : {false, true}) {
    const Halving h = halving(expression);
    std::printf("%s\n", expression ? "ExprClip 10 sin(1.3 s)" : "Tween 0 -> 10 over 60 frames");
    for (auto [length, w] : h.widths) std::printf("  L = %lld Flicks: width %.17g\n", (long long)length, w);
  }
}

// ------------------------------------------------------------------ half-open

TEST(RangeEvaluator, AStepAtTheRangesEndBelongsToTheNext) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(10), step, s.frames(10)});
  s.tween(a, P::Translation, step, constant({5, 0, 0}), constant({5, 0, 0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto before = t.r->property(a, P::Translation, 0, 0, 10 * f, d);
  const auto last = t.r->property(a, P::Translation, 0, 10 * f - 1, 10 * f, d);
  const auto after = t.r->property(a, P::Translation, 0, 10 * f, 20 * f, d);
  const auto across = t.r->property(a, P::Translation, 0, 10 * f - 1, 10 * f + 1, d);
  ASSERT_TRUE(before && last && after && across) << messages(d);
  EXPECT_TRUE(before->is_point() && before->lo == 0);
  EXPECT_TRUE(last->is_point() && last->lo == 0);
  EXPECT_TRUE(after->is_point() && after->lo == 5);
  EXPECT_EQ(across->lo, 0);
  EXPECT_EQ(across->hi, 5);
  EXPECT_TRUE(across->may_jump);
  const auto box_before = t.r->box(a, 0, 10 * f, d);
  ASSERT_TRUE(box_before);
  EXPECT_EQ(box_before->components[3].hi, 1);
}

// ------------------------------------------------------------------ refusals

/// The diagnostics of a query expected to be refused.
template <class F>
ir::Diagnostics refusal(F&& ask) {
  ir::Diagnostics d;
  EXPECT_FALSE(ask(d));
  return d;
}
bool says(const ir::Diagnostics& d, std::string_view code, std::initializer_list<std::string_view> parts) {
  for (const ir::Diagnostic& x : d.items()) {
    if (x.code->code != code) continue;
    bool all = true;
    for (std::string_view p : parts) all = all && x.message.find(p) != std::string::npos;
    if (all) return true;
  }
  return false;
}

TEST(RangeRefusals, ASpringInTheChainIsNamedWithTheChain) {
  // b reads a's x; a's x follows a spring. The spring's bake is the bake stage's, after layout.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(30);
  s.t().root = s.seq({iv, s.frames(5)});
  s.spring(a, P::Translation, iv, constant({3, 0, 0}), 40, 6);
  const auto b = s.group();
  s.base(b, P::Translation, expr({read(s, a, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->property(b, P::Translation, 0, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE",
                   {"Path (node 1)", "Spring", "Group (node 2).translation", "read 0 (the property of Path (node 1))"}))
      << messages(d);
}

TEST(RangeRefusals, AStepClipInTheChainIsNamedWithTheChain) {
  // C3 AD13: b reads a's x; a's translation is stepped. A step clip's samples are the bake
  // stage's, after layout: refused by its kind (not as a clip kind the file does not know).
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(30);
  s.t().root = s.seq({iv, s.frames(5)});
  s.step(a, P::Translation, iv,
         {(s.b.param(1) + s.b.param(5)).id, s.b.param(2).id, s.b.param(3).id});
  const auto b = s.group();
  s.base(b, P::Translation, expr({read(s, a, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  auto built = build_unbaked(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(r->property(b, P::Translation, 0, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE",
                   {"Path (node 1)", "is a StepClip, whose values are its bake", "Group (node 2).translation",
                    "read 0 (the property of Path (node 1))"}))
      << messages(d);
  EXPECT_EQ(messages(d).find("a clip kind this file does not know"), std::string::npos) << messages(d);
}

TEST(RangeRefusals, WhatIsCopiedForTheRowsOfATableIsNamed) {
  // The rows place the copies where no range says yet: the Copies' own box and a group's over it are refused, not answered
  // with the copied path's own place. The copied path, and a neighbour, are answered.
  Rows s;
  const auto g = s.group();
  const auto table = s.table(3);
  s.formula(table, "at", {s.b.param(0) + s.b.time(), s.b.constant(0)}, Kind::Place);
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const auto copies = s.add(std::move(k), g, "Copies");
  const auto mark = s.path(copies, unit_square()), beside = s.path(0, unit_square());
  s.t().root = s.seq({s.frames(5)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  for (const auto n : {copies, g}) {
    const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(n, 0, s.frame, d)); });
    EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Copies (node", "a copy for each row of a table"})) << messages(d);
  }
  ir::Diagnostics d;
  EXPECT_TRUE(t.r->box(mark, 0, s.frame, d) && t.r->box(beside, 0, s.frame, d)) << messages(d);
}

TEST(RangeRefusals, AMorphIsALaterStagesOutput) {
  // At layout no morph is baked: the bake stage runs after it (C3 AD8), and a morph's
  // geometry is its bake. An obstacle that is or holds a morph is refused by name,
  // BAKE_INPUT_UNAVAILABLE, one message with the chain that reached it: the morph's box
  // and footprint, a group's and the scene's over it, a live read of its box or of its
  // group's, and a value a clip takes once from its box. Its endpoints, its own
  // properties and what reads nothing of it are answered.
  Package s;
  const auto iv = s.frames(20), after = s.frames(5);
  s.t().root = s.seq({s.frames(5), iv, after});
  const auto g = s.group();
  const auto a = s.path(0, unit_square()), z = s.path(0, every_verb());
  const auto m = morph(s, g, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  const auto by_morph = s.path(0, unit_square()), by_group = s.path(0, unit_square());
  s.base(by_morph, P::Translation,
         expr({read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.base(by_group, P::Translation,
         expr({read(s, g, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto by_style = s.path(0, unit_square());
  s.base(by_style, P::Translation,
         expr({read(s, m, C::Property, 0, P::FillOpacity).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto taker = s.path(0, unit_square());  // takes the morph's box once, at its clip's start
  progress(s, taker, P::Translation, after,
           {captured(s, m, C::PointsBox, 3) + s.b.param(0), s.b.param(2), s.b.param(3)});
  const auto seer = s.path(0, unit_square());  // takes the morph's opacity once
  progress(s, seer, P::Translation, after,
           {captured(s, m, C::Property, 0, P::Opacity) + s.b.param(0), s.b.param(2), s.b.param(3)});
  const auto free = s.path(0, unit_square());
  s.tween(free, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  auto built = build_unbaked(s, {}, true);
  ASSERT_TRUE(built);
  ASSERT_FALSE(built->container->package()->baked() && built->container->package()->baked()->morphs() &&
               built->container->package()->baked()->morphs()->size());
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame;
  const std::string morph_node = "Morph (node " + std::to_string(m) + ")";
  const std::string geometry = morph_node + ": a Morph's geometry is the morph stage's output";
  auto once = [&](const ir::Diagnostics& d, std::initializer_list<std::string_view> parts) {
    EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE", parts)) << messages(d);
    EXPECT_EQ(d.items().size(), 1u) << messages(d);
  };
  const auto box_of = [&](std::uint32_t n) {
    return refusal([&](ir::Diagnostics& d) { return bool(r->box(n, 10 * f, 11 * f, d)); });
  };
  once(box_of(m), {geometry, "reached through the box of " + morph_node});
  once(box_of(g), {geometry, "the box of Group (node " + std::to_string(g) + ")"});
  once(box_of(0), {geometry, "the box of Scene (node 0)"});
  for (const std::uint32_t n : {m, g})
    once(refusal([&](ir::Diagnostics& d) { return bool(r->footprint(n, 10 * f, 11 * f, d)); }), {geometry});
  // A live read of the morph's box, and of the group's that holds it.
  const auto read_of = [&](std::uint32_t n) {
    return refusal([&](ir::Diagnostics& d) { return bool(r->property(n, P::Translation, 0, 10 * f, 11 * f, d)); });
  };
  once(read_of(by_morph), {geometry, "Path (node " + std::to_string(by_morph) + ").translation",
                           "(the points box of " + morph_node + ")"});
  once(read_of(by_group), {geometry, "Path (node " + std::to_string(by_group) + ").translation",
                           "(the points box of Group (node " + std::to_string(g) + "))"});
  // Its fill and stroke are its bake's at its progress (scene.cpp's morph_style), not what
  // the node sets: refused alike, asked directly or read.
  once(refusal([&](ir::Diagnostics& d) { return bool(r->property(m, P::StrokeWidth, 0, 10 * f, 11 * f, d)); }),
       {morph_node + ": its stroke_width is a Morph's style"});
  once(read_of(by_style), {morph_node + ": its fill_opacity is a Morph's style",
                           "(the property of " + morph_node + ")"});
  // A capture of the morph's box, over the clip that takes it and after it (its end):
  // this file's refusal, before the evaluator is asked for the value.
  for (const auto& [t0, t1] : {std::pair{25 * f, 26 * f}, std::pair{30 * f, 31 * f}})
    once(refusal([&](ir::Diagnostics& d) { return bool(r->property(taker, P::Translation, 0, t0, t1, d)); }),
         {geometry, "Path (node " + std::to_string(taker) + ").translation", "the captures of",
          "(the points box of " + morph_node + ")"});
  // A capture of a value of the morph that is not its bake's (its opacity): this file
  // encloses it, and the evaluator, which masks every value of a node without its bake,
  // refuses it (clip_memo): its message, the one, with this answer's chain.
  once(refusal([&](ir::Diagnostics& d) { return bool(r->property(seer, P::Translation, 0, 25 * f, 26 * f, d)); }),
       {morph_node + " draws a Morph (its Path2D source) that is not baked yet",
        "reached through Path (node " + std::to_string(seer) + ").translation"});
  // Answered: the endpoints, the morph's own progress and presence, what reads nothing of it.
  ir::Diagnostics d;
  for (const std::uint32_t n : {a, z, free}) {
    EXPECT_TRUE(r->box(n, 10 * f, 11 * f, d)) << n;
    EXPECT_TRUE(r->footprint(n, 10 * f, 11 * f, d)) << n;
  }
  const auto progress_of = r->property(m, P::MorphProgress, 0, 5 * f, 25 * f, d);
  ASSERT_TRUE(progress_of) << messages(d);
  EXPECT_LE(progress_of->lo, 0);
  EXPECT_GE(progress_of->hi, 1);
  EXPECT_TRUE(r->visible(m, 10 * f, 11 * f, d));
  EXPECT_TRUE(r->property(free, P::Translation, 0, 10 * f, 11 * f, d));
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

TEST(RangeExprPath, ATrackerShearsAFillBetweenFramesAndItsBoxDrivesOtherPoints) {
  using V = S::PathVerb;
  Package s;
  const auto slope = tracker(s), sweep = s.frames(1), step = s.elastic(0);
  s.t().root = s.seq({sweep, s.frames(1), step, s.frames(1)});
  s.tween(slope, P::Value, sweep, constant({0, 0}), constant({1, 0}));
  s.tween(slope, P::Value, step, constant({-0.5, 0}), constant({-0.5, 0}));
  const E zero = s.b.constant(0), one = s.b.constant(1);
  // Both frame starts have dx near zero, but halfway across the shutter the right edge reaches 3.
  const E dx = 3.0 * sin(std::numbers::pi * read(s, slope, C::Property, 0, P::Value));
  const auto panel = s.expr_path(0, path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}),
                                 {-one, -one, zero, -one, dx, one, dx - 1.0, one});
  s.base(panel, P::FillOpacity, constant({1}));
  s.base(panel, P::StrokeWidth, constant({0}));
  const E right = read(s, panel, C::PointsBox, 3);
  const auto arc = s.expr_path(0, path_verbs({V::MoveTo, V::QuadTo, V::LineTo}),
                               {zero, zero, right + 8.0, s.b.time(), right, one, -one, -one});
  s.base(arc, P::FillOpacity, constant({0}));
  s.base(arc, P::StrokeWidth, constant({0.25}));
  s.base(arc, P::Translation, constant({1, 0, 0}));
  const auto follow = s.group();
  s.base(follow, P::Translation,
         expr({read(s, arc, C::AnchorBox, 3).id, read(s, arc, C::PointsBox, 3).id, zero.id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto full = t.r->footprint(panel, 0, f, d);
  ASSERT_TRUE(full) << messages(d);
  ASSERT_EQ(full->size(), 1u);
  EXPECT_GE(full->front().max[0], 3);
  EXPECT_LT(full->front().max[0], 3.01);
  const auto early = t.r->footprint(panel, 0, f / 16, d);
  ASSERT_TRUE(early && !early->empty()) << messages(d);
  EXPECT_LT(early->front().max[0], 0.6);
  const auto edges = t.r->footprint(arc, 0, f, d);
  ASSERT_TRUE(edges) << messages(d);
  ASSERT_EQ(edges->size(), 2u);
  EXPECT_GE(edges->front().max[0], 12.125);
  EXPECT_LT(edges->back().max[0], 4.13);
  const auto anchor = t.r->property(follow, P::Translation, 0, 0, f, d);
  ASSERT_TRUE(anchor) << messages(d);
  EXPECT_TRUE(anchor->contains(1) && anchor->contains(4)) << show(*anchor);
  EXPECT_LT(anchor->hi, 4.01);  // not the handle, and not the outer maximum as a point
  const auto jump = t.r->footprint(panel, f, 3 * f, d);
  ASSERT_TRUE(jump && !jump->empty()) << messages(d);
  EXPECT_TRUE(jump->front().may_jump);
  Tally tally;
  t.check("expression points, live boxes and a shutter sweep", tally, {0, slope, panel, arc, follow});
}

TEST(RangeExprPath, ATrimOrDashKeepsTheFootprintButCannotFreezeMovingPointsForABox) {
  using V = S::PathVerb;
  Package s;
  const auto source = tracker(s), sweep = s.frames(4);
  s.t().root = s.seq({sweep, s.frames(2)});
  s.tween(source, P::Value, sweep, constant({2, 0}), constant({6, 0}));
  const E x = read(s, source, C::Property, 0, P::Value), zero = s.b.constant(0);
  auto line = [&]() {
    const auto n = s.expr_path(0, path_verbs({V::MoveTo, V::LineTo}), {zero, zero, x, zero});
    s.base(n, P::StrokeWidth, constant({0.25}));
    return n;
  };
  const auto trim = line(), dash = line(), mode_only = line(), empty_track = line();
  s.pkg->composition->nodes[mode_only]->kind.AsPath2D()->trim_mode = S::TrimMode::ArcLength;
  s.track(empty_track, P::TrimEnd);
  s.base(trim, P::TrimEnd, constant({0.5}));
  s.pkg->composition->nodes[dash]->kind.AsPath2D()->dash = std::make_unique<S::DashT>();
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  Oracle o(*t.built, *t.e);
  for (auto n : {mode_only, empty_track}) {
    ir::Diagnostics d;
    const auto box = t.r->box(n, 0, 4 * f, d);
    ASSERT_TRUE(box) << messages(d);
    EXPECT_TRUE(box->components[3].contains(2) && box->components[3].contains(6));
  }
  for (auto n : {trim, dash}) {
    ir::Diagnostics d;
    const auto fp = t.r->footprint(n, 0, 4 * f, d);
    ASSERT_TRUE(fp && !fp->empty()) << messages(d);
    EXPECT_GE(fp->front().max[0], 6.125);
    const auto why = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(n, 0, 4 * f, d)); });
    EXPECT_TRUE(says(why, "LAYOUT_UNSUPPORTED", {"ExprPath", "trim"})) << messages(why);
    const auto held = t.r->box(n, 4 * f, 6 * f, d);
    ASSERT_TRUE(held) << messages(d);
    const double right = o.box(o.at(5 * f), n)[3];
    EXPECT_TRUE(held->components[3].is_point());
    EXPECT_EQ(held->components[3].lo, right);
    if (n == trim) EXPECT_EQ(right, 3);
  }
}

TEST(RangeExprPath, AStrokeReachesByTheWidestOfItsWidths) {
  using V = S::PathVerb;
  Package s;
  const auto source = tracker(s), sweep = s.frames(4);
  s.t().root = sweep;
  s.tween(source, P::Value, sweep, constant({2, 0}), constant({6, 0}));
  const E x = read(s, source, C::Property, 0, P::Value), zero = s.b.constant(0);
  const auto verbs = verbs_with_widths({V::MoveTo, V::LineTo}, {1, 4});
  const auto each = s.expr_path(0, verbs, {zero, zero, x, zero}), sum = s.linear_path(0, verbs, {{linear_data(2, {0, 1}), {x, zero}}});
  for (const auto n : {each, sum}) s.base(n, P::StrokeWidth, constant({0.25}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  for (const auto n : {each, sum}) {
    ir::Diagnostics d;
    const auto fp = t.r->footprint(n, 0, 4 * s.frame, d);
    ASSERT_TRUE(fp && !fp->empty()) << messages(d);
    EXPECT_GE(fp->front().max[0], 6.5);
    EXPECT_GE(fp->front().max[1], 0.5);
    EXPECT_LT(fp->front().max[1], 0.51);
  }
}

TEST(RangeExprPath, AWorldReadInThePointsSeesTrialsAndInvalidatesCachedFootprintsOnPlacement) {
  using V = S::PathVerb;
  Package s;
  const auto g = s.group();
  const E x = read(s, g, C::World, 12), zero = s.b.constant(0);
  const auto line = s.expr_path(g, path_verbs({V::MoveTo, V::LineTo}), {zero, zero, x + 1.0, zero});
  s.base(line, P::StrokeWidth, constant({0.25}));
  s.t().root = s.frames(2);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto before = t.r->footprint(line, 0, s.frame, d);
  ASSERT_TRUE(before && !before->empty()) << messages(d);
  EXPECT_LT(before->front().max[0], 1.13);
  const std::array<Interval, 2> trial{Interval::point(2), Interval::point(0)};
  const auto tried = t.r->box(g, 0, s.frame, d, &trial);
  ASSERT_TRUE(tried) << messages(d);
  EXPECT_EQ(tried->max()[0], 5);
  const PlacedPose pose[] = {{0, {4, 0}}};
  ASSERT_TRUE(t.r->place(g, pose, d)) << messages(d);
  const auto after = t.r->footprint(line, 0, s.frame, d);
  ASSERT_TRUE(after && !after->empty()) << messages(d);
  EXPECT_GE(after->front().max[0], 9.125);
  EXPECT_LT(after->front().max[0], 9.13);
}

TEST(RangeExprPath, APointCannotBorrowAnUnbakedSpringOrSkipAPossiblePole) {
  using V = S::PathVerb;
  Package s;
  const auto spring = s.path(0, unit_square()), bounce = s.frames(4), after = s.frames(2);
  s.t().root = s.seq({bounce, after});
  s.spring(spring, P::Translation, bounce, constant({3, 0, 0}), 40, 6);
  const E zero = s.b.constant(0);
  auto line = [&](E x) {
    const auto n = s.expr_path(0, path_verbs({V::MoveTo, V::LineTo}), {zero, zero, x, zero});
    s.base(n, P::StrokeWidth, constant({0.25}));
    return n;
  };
  const auto bounced = line(read(s, spring, C::Property, 0));
  const auto pole = line(1.0 / (s.b.time() * 60.0 - 0.5));
  const auto follow = s.group();
  progress(s, follow, P::Translation, after, {captured(s, bounced, C::PointsBox, 3), s.b.param(2), s.b.param(3)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(bounced, 0, f, d)); });
  EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE", {"Spring", "ExprPath", "read 0"})) << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(t.r->property(follow, P::Translation, 0, 4 * f, 5 * f, d)); });
  EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE", {"Spring", "ExprPath", "the captures of"})) << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(pole, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ExprPath", "finite"})) << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(pole, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ExprPath", "finite"})) << messages(d);
  ir::Diagnostics ok;
  EXPECT_TRUE(t.r->box(pole, f, 2 * f, ok)) << messages(ok);
}

TEST(RangeRefusals, AWarpMovingPointsIsRefused) {
  // A warp moves points over its clip.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(3)});
  // Warps are not evaluated on this base: the clip is written after validation.
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto tr = std::make_unique<S::TrackT>();
    tr->node = a;
    tr->property = P::Geometry;
    auto c = std::make_unique<S::ClipT>();
    c->interval = iv;
    c->content.Set(S::WarpClipT{});
    tr->clips.push_back(std::move(c));
    pb.object().composition->tracks.push_back(std::move(tr));
  });
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(r->box(a, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Path (node 1)", "WarpClip"})) << messages(d);
}

TEST(RangeRefusals, AFunctionCurveHasAFootprintAndNoBox) {
  // Its realization's tolerance follows its transform: a box read of it, and box(),
  // are refused by name; its footprint is answered (FunctionCurveFootprint below).
  Package s;
  const E t = s.b.param(0);
  const auto c = s.curve(0, t, t * t, -1, 1);
  s.t().root = s.frames(10);
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(x.r->box(c, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 1)", "function curve", "box read"}))
      << messages(d);
  ir::Diagnostics ok;
  EXPECT_TRUE(x.r->footprint(c, 0, s.frame, ok)) << messages(ok);
}

TEST(RangeRefusals, InWorldAnd3DContentIsRefused) {
  Package s;
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.path(card, unit_square());
  const E u = s.b.param(0), v = s.b.param(1);
  const auto surface = s.surface(0, u, v, u * v);
  s.camera();
  s.t().root = s.frames(10);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(card, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Group (node 1)", "PlanarInWorld"})) << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(surface, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Surface (node 3)", "3D"})) << messages(d);
}

TEST(RangeRefusals, ATrimThatVariesIsRefusedAndAHeldOneIsExact) {
  Package s;
  const auto a = s.path(0, every_verb());
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(10)});
  s.tween(a, P::TrimEnd, iv, constant({0.25}), constant({0.75}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(a, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Path (node 1)", "trim_end varies"})) << messages(d);
  ir::Diagnostics ok;
  const auto held = t.r->box(a, 12 * f, 15 * f, ok);
  ASSERT_TRUE(held) << messages(ok);
  Oracle o(*t.built, *t.e);
  const auto want = o.box(o.at(13 * f), a);
  for (std::size_t k = 0; k < 6; ++k) {
    EXPECT_TRUE(held->components[k].is_point());
    EXPECT_EQ(held->components[k].lo, want[k]);
  }
}

TEST(RangeRefusals, ARotationTrackIsRefused) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto iv = s.frames(10);
  s.t().root = iv;
  s.tween(a, P::Rotation, iv, constant({0, 0, 0, 1}), constant({0, 0, 1, 0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->box(a, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Path (node 1)", "Rotation track"})) << messages(d);
}

TEST(RangeEvaluator, AStepThatCapturesWhatItWritesTakesTheEvaluatorsValue) {
  // A zero-length progress clip on a tracker capturing its own value: clip_memo takes
  // the capture in the state that leaves the reading clip out, so the step lands on
  // 2 + 1 and the answer is contained.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({2, 0}));
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(5), step, s.frames(5)});
  progress(s, y, P::Value, step, {captured(s, y, C::Property, 0, P::Value) + 1.0, s.b.param(2)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto v = t.r->property(y, P::Value, 0, 5 * s.frame, 6 * s.frame, d);
  ASSERT_TRUE(v) << messages(d);
  EXPECT_TRUE(v->is_point()) << show(*v);
  EXPECT_EQ(v->lo, 3);
  Tally tally;
  t.check("a step that captures what it writes", tally, {y});
}

// ------------------------------------------------------------------ no enumerator falls through

TEST(RangeEnums, EveryKindIsEnclosedOrRefusedByName) {
  // Enclosed, in the corpus's differential test: the clip kinds Tween, ExprClip and
  // ProgressClip; the path sources PathResource, ExprPath and SampledCurve; the read channels
  // Property, World, AnchorBox and PointsBox; the values Constant, ExprRef and
  // FromCurrent; both clip modes; every path verb; the node kinds Group, Path2D, Text,
  // FlexContainer and Tracker, and Camera, Light, GridContainer and Equation here; LatticeLines in
  // RangeLattice (its box enclosed, its footprint under a view refused). Refused, above: Spring,
  // WarpClip, ParametricCurve, Morph, PlanarInWorld, Surface. The rest here, each
  // written into a package at layout after validation, as a later stage's output or a
  // member the schema appends would arrive. (A value past an enum's members, such as a
  // clip mode of 7, is refused by parse_container before anything evaluates it.)
  struct Case {
    std::string label, code;
    std::vector<std::string> parts;
    std::function<void(Package&, std::uint32_t)> build;
    std::function<void(S::ScenePackageT&, std::uint32_t)> edit;
    bool at_creation = false;  // refused by create(), not by a query
  };
  std::vector<Case> cases;
  cases.push_back({"ExprPath without verbs", "PACKAGE_INVALID", {"verbs resource"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t n) {
                     p.composition->nodes[n]->kind.AsPath2D()->source.Set(S::ExprPathT{});
                   }});
  cases.push_back({"a path with no source", "PACKAGE_INVALID", {"no source"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t n) { p.composition->nodes[n]->kind.AsPath2D()->source.Reset(); }});
  cases.push_back({"Glyph", "LAYOUT_UNSUPPORTED", {"Glyph"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t n) { p.composition->nodes[n]->kind.Set(S::GlyphT{}); }});
  cases.push_back({"Curve3D", "LAYOUT_UNSUPPORTED", {"Curve3D"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t n) { p.composition->nodes[n]->embedding = S::Embedding::Curve3D; }});
  cases.push_back({"a node with no kind", "PACKAGE_INVALID", {"no kind"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t n) { p.composition->nodes[n]->kind.Reset(); }});
  for (auto [name, set] : std::initializer_list<std::pair<const char*, std::function<void(S::NodeKindUnion&)>>>{
           {"SubdivMesh", [](S::NodeKindUnion& k) { k.Set(S::SubdivMeshT{}); }},
           {"VolumeField", [](S::NodeKindUnion& k) { k.Set(S::VolumeFieldT{}); }},
           {"PointSplatCloud", [](S::NodeKindUnion& k) { k.Set(S::PointSplatCloudT{}); }},
           {"ImplicitExpr", [](S::NodeKindUnion& k) { k.Set(S::ImplicitExprT{}); }},
           {"Sliced4D", [](S::NodeKindUnion& k) { k.Set(S::Sliced4DT{}); }},
           {"SpaceDescriptor", [](S::NodeKindUnion& k) { k.Set(S::SpaceDescriptorT{}); }},
           {"AudioStemNode", [](S::NodeKindUnion& k) { k.Set(S::AudioStemNodeT{}); }}})
    cases.push_back({name, "LAYOUT_UNSUPPORTED", {name, "reserved"}, nullptr,
                     [set](S::ScenePackageT& p, std::uint32_t n) { set(p.composition->nodes[n]->kind); }});
  cases.push_back({"a clip with no content", "PACKAGE_INVALID", {"no content"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t) { p.composition->tracks[0]->clips[0]->content.Reset(); },
                   true});
  cases.push_back({"a tween to no value", "PACKAGE_INVALID", {"not a constant or an expression"}, nullptr,
                   [](S::ScenePackageT& p, std::uint32_t) {
                     p.composition->tracks[0]->clips[0]->content.AsTween()->to.Reset();
                   },
                   true});
  for (const Case& c : cases) {
    Package s;
    const auto a = s.path(0, unit_square());
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    s.tween(a, P::Opacity, iv, constant({0}), constant({1}));
    auto built = build(s, [&](ir::PackageBuild& pb) { c.edit(pb.object(), a); });
    ASSERT_TRUE(built) << c.label;
    ir::Diagnostics d;
    auto r = RangeEvaluator::create(*built->container, d);
    if (c.at_creation) {
      EXPECT_FALSE(r) << c.label;
    } else {
      ASSERT_TRUE(r) << c.label << messages(d);
      EXPECT_FALSE(r->box(0, 0, s.frame, d)) << c.label;
    }
    std::vector<std::string_view> parts(c.parts.begin(), c.parts.end());
    bool found = false;
    for (const ir::Diagnostic& x : d.items()) {
      bool all = x.code->code == c.code;
      for (std::string_view p : parts) all = all && x.message.find(p) != std::string::npos;
      found = found || all;
    }
    EXPECT_TRUE(found) << c.label << ":\n" << messages(d);
  }
  // A camera and a light hold no points: a box over them is its other nodes', and a
  // camera's 3D turn (a Rotation track, not enclosed) does not stop it. A grid
  // container holds its child; an equation draws its typeset outlines.
  Package s;
  const auto g = s.group();
  const auto cam = s.camera(g);
  s.light(g);
  s.path(g, unit_square());
  S::NodeKindUnion grid;
  grid.Set(S::GridContainerT{});
  const auto gc = s.add(std::move(grid), g, "Grid");
  const auto in_grid = s.path(gc, unit_square());
  s.base(in_grid, P::Translation, constant({3, 0, 0}));
  S::EquationT eq;
  eq.source = "x";
  S::NodeKindUnion ek;
  ek.Set(std::move(eq));
  const auto en = s.add(std::move(ek), g, "Equation");
  s.base(en, P::Translation, constant({0, -4, 0}));
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  s.tween(cam, P::Rotation, iv, constant({0, 0, 0, 1}), constant({0, 1, 0, 1}));
  s.tween(gc, P::Translation, iv, constant({0, 0, 0}), constant({1, 1, 0}));
  Subject t(s, typeset(en, every_verb()));
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("a camera, a light, a grid and an equation", tally, {0, g, gc, in_grid, en});
  ir::Diagnostics d;
  const auto eb = t.r->box(en, 0, s.frame, d);
  ASSERT_TRUE(eb) << messages(d);
  EXPECT_FALSE(eb->empty);  // its outlines, not the glyphs it has none of
}

// ------------------------------------------------------------------ an unrelated spring

TEST(RangeEvaluator, AnUnrelatedSpringDoesNotStopAQueryThatReachesNone) {
  // At layout the spring is not baked: the scene evaluator defers it, and a query is
  // refused only when a value it takes at an instant reaches the spring (its chain
  // named); a capture of another node, a sampled curve's box and the rest are answered.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto spring = s.path(0, unit_square());
  const auto curve = s.sampled(0, -1, 1, 1, {0, 1, 0});
  const auto b = s.path(0, unit_square());
  const auto c = s.path(0, unit_square());
  const auto iv = s.frames(20), later = s.frames(5);
  s.t().root = s.seq({iv, later});
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({2, 0, 0}));
  s.spring(spring, P::Translation, iv, constant({3, 0, 0}), 40, 6);
  progress(s, b, P::Translation, iv, {captured(s, a, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  progress(s, c, P::Translation, later,
           {captured(s, spring, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  // A capture of a node under the spring: the bake check is by node and its
  // ancestors (reads.h NodeReach), so it is refused too, by the scene evaluator.
  const auto kid = s.path(spring, unit_square());
  const auto e = s.path(0, unit_square());
  progress(s, e, P::Translation, later, {captured(s, kid, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  auto built = build_unbaked(s);
  ASSERT_TRUE(built);
  ir::Diagnostics none;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, none));
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  ir::Diagnostics d;
  const std::int64_t f = s.frame;
  const auto box = r->box(a, 5 * f, 6 * f, d);
  ASSERT_TRUE(box) << messages(d);
  EXPECT_LE(box->components[0].lo, -1 + 2.0 * 5 / 20);
  EXPECT_GE(box->components[3].hi, 1 + 2.0 * 6 / 20);
  const auto cb = r->box(curve, 0, f, d);
  ASSERT_TRUE(cb) << messages(d);
  EXPECT_EQ(cb->components[0].lo, -1);
  EXPECT_EQ(cb->components[4].hi, 1);
  // A capture of a node that reaches no spring: the evaluator's value, its start.
  const auto bx = r->property(b, P::Translation, 0, 0, 20 * f, d);
  ASSERT_TRUE(bx) << messages(d);
  EXPECT_EQ(bx->lo, 0);
  EXPECT_GE(bx->hi, 0.9);
  EXPECT_TRUE(r->footprint(b, 0, 20 * f, d)) << messages(d);
  // The spring itself is refused by name; so is a capture of it, with its chain, and
  // the scene's footprint, which reaches both.
  auto refused = refusal([&](ir::Diagnostics& d) { return bool(r->box(spring, 0, f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Spring"})) << messages(refused);
  refused = refusal([&](ir::Diagnostics& d) { return bool(r->property(c, P::Translation, 0, 20 * f, 21 * f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Spring", "reached through Path (node 5)"}))
      << messages(refused);
  EXPECT_EQ(refused.items().size(), 1u) << "one message per cause:\n" << messages(refused);
  refused = refusal([&](ir::Diagnostics& d) { return bool(r->property(e, P::Translation, 0, 20 * f, 21 * f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE",
                   {"Path (node 6)", "Path (node 7)", "Path (node 2)", "not baked yet", "reached through"}))
      << messages(refused);
  EXPECT_EQ(refused.items().size(), 1u) << "one message per cause:\n" << messages(refused);
  refused = refusal([&](ir::Diagnostics& d) { return bool(r->footprint(0, 0, f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Spring"})) << messages(refused);
  // Before the capture's clip starts, c holds its base: answered.
  EXPECT_TRUE(r->property(c, P::Translation, 0, 0, f, d)) << messages(d);
}

// ------------------------------------------------------------------ placement and trials

/// Every property component, the box and presence of every node over `spans`, equal in
/// both evaluators to the bit (refused alike), and the footprints alike.
void same_answers(const RangeEvaluator& x, const RangeEvaluator& y, std::uint32_t count,
                  std::initializer_list<std::pair<std::int64_t, std::int64_t>> spans, const std::string& label) {
  for (auto [t0, t1] : spans)
    for (std::uint32_t n = 0; n < count; ++n) {
      const std::string at = label + ": node " + std::to_string(n) + " over [" + std::to_string(t0) + ", " +
                             std::to_string(t1) + ")";
      for (const PropertyInfo& info : properties())
        for (std::uint32_t j = 0; j < info.components; ++j) {
          ir::Diagnostics dx, dy;
          const auto vx = x.property(n, info.id, j, t0, t1, dx), vy = y.property(n, info.id, j, t0, t1, dy);
          ASSERT_EQ(bool(vx), bool(vy)) << at << " " << info.name << messages(dx) << messages(dy);
          if (vx) {
            EXPECT_EQ(std::bit_cast<std::uint64_t>(vx->lo), std::bit_cast<std::uint64_t>(vy->lo)) << at << info.name;
            EXPECT_EQ(std::bit_cast<std::uint64_t>(vx->hi), std::bit_cast<std::uint64_t>(vy->hi)) << at << info.name;
          }
        }
      ir::Diagnostics dx, dy;
      const auto bx = x.box(n, t0, t1, dx), by = y.box(n, t0, t1, dy);
      ASSERT_EQ(bool(bx), bool(by)) << at << messages(dx) << messages(dy);
      if (bx)
        for (std::size_t k = 0; k < 6; ++k) {
          EXPECT_EQ(bx->components[k].lo, by->components[k].lo) << at << " box " << k;
          EXPECT_EQ(bx->components[k].hi, by->components[k].hi) << at << " box " << k;
        }
      const auto fx = x.footprint(n, t0, t1, dx), fy = y.footprint(n, t0, t1, dy);
      ASSERT_EQ(bool(fx), bool(fy)) << at;
      if (fx) {
        ASSERT_EQ(fx->size(), fy->size()) << at;
        for (std::size_t k = 0; k < fx->size(); ++k) {
          EXPECT_EQ((*fx)[k].node, (*fy)[k].node) << at;
          EXPECT_EQ((*fx)[k].min, (*fy)[k].min) << at;
          EXPECT_EQ((*fx)[k].max, (*fy)[k].max) << at;
          EXPECT_EQ((*fx)[k].may_jump, (*fy)[k].may_jump) << at;
        }
      }
      const auto vx = x.visible(n, t0, t1, dx), vy = y.visible(n, t0, t1, dy);
      ASSERT_EQ(bool(vx), bool(vy)) << at;
      if (vx) {
        EXPECT_EQ(vx->may, vy->may) << at;
        EXPECT_EQ(vx->always, vy->always) << at;
        EXPECT_EQ(vx->may_jump, vy->may_jump) << at;
        EXPECT_EQ(vx->may_be_nan, vy->may_be_nan) << at;
      }
    }
}

/// a, a square the layout stage places; b captures a's box when its clip starts at
/// frame 5; c tweens to a's world x over frames 0-5 and holds that end, read at the
/// left limit of frame 5; d's base reads a's world x live.
std::uint32_t placed_scene(Package& s) {
  const auto a = s.path(0, unit_square());
  const auto b = s.path(0, unit_square());
  const auto c = s.path(0, unit_square());
  const auto d = s.group();
  const auto lead = s.frames(5), iv = s.frames(10);
  s.t().root = s.seq({lead, iv, s.frames(15)});
  progress(s, b, P::Translation, iv, {captured(s, a, C::PointsBox, 3) + s.b.param(0), s.b.param(2), s.b.param(3)});
  s.tween(c, P::Translation, lead, constant({0, 0, 0}),
          expr({read(s, a, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.base(d, P::Translation, expr({(read(s, a, C::World, 12) * 0.5).id, s.b.constant(0).id, s.b.constant(0).id}));
  return a;
}

TEST(RangeEvaluator, APlacedPoseIsAnsweredAsABakedOne) {
  // Rows placed after creation give every answer a package with the same rows baked
  // gives, the values clips take once included (b's capture, c's held end); a batch
  // with a bad row places none of it.
  Package plain, baked;
  const auto a = placed_scene(plain);
  placed_scene(baked);
  Subject p(plain),
      b(baked, travels({{a, 13, 22, 18, 2, 2, 8, 4}}, poses({{a, 0, 5, 0}, {a, 3, 6, 1}, {a, 12, 2, 2}})));
  ASSERT_TRUE(p.ok() && b.ok());
  const std::int64_t f = plain.frame;
  const std::uint32_t count = 5;
  ir::Diagnostics d;
  // Answers before placement, cached, must not survive it.
  ASSERT_TRUE(p.r->property(1, P::Translation, 0, 6 * f, 7 * f, d)) << messages(d);
  const PlacedPose first[2] = {{0, {5, 0}}, {3, {6, 1}}}, second[1] = {{12, {2, 2}}};
  ASSERT_TRUE(p.r->place(a, first, d)) << messages(d);
  const PlacedTravel moving[1] = {{13, 22, 18, {2, 2}, {8, 4}}};
  ASSERT_TRUE(p.r->place(a, second, d, moving)) << messages(d);
  const auto spans = {std::pair{0 * f, 5 * f}, std::pair{4 * f, 6 * f}, std::pair{5 * f, 15 * f},
                      std::pair{11 * f, 13 * f}, std::pair{15 * f, 30 * f}, std::pair{0 * f, 30 * f}};
  same_answers(*p.r, *b.r, count, spans, "placed");
  // All or nothing: a good row and a frame that has a pose, then a good row and a
  // non-finite origin; neither batch changes an answer.
  const PlacedPose dup[2] = {{20, {9, 9}}, {3, {1, 1}}}, nan[2] = {{20, {9, 9}}, {21, {std::nan(""), 0}}};
  EXPECT_FALSE(p.r->place(a, dup, d));
  EXPECT_FALSE(p.r->place(a, nan, d));
  const PlacedTravel over[1] = {{16, 25, 25, {0, 0}, {1, 1}}};
  const PlacedPose fine[1] = {{20, {9, 9}}};
  EXPECT_FALSE(p.r->place(a, fine, d, over));
  EXPECT_TRUE(says(d, "PACKAGE_INVALID", {"two layout travels overlap at frame 16"})) << messages(d);
  EXPECT_TRUE(says(d, "PACKAGE_INVALID", {"two layout boxes at frame 3"})) << messages(d);
  EXPECT_TRUE(says(d, "PACKAGE_INVALID", {"not finite"})) << messages(d);
  same_answers(*p.r, *b.r, count, spans, "after refused batches");
  // And the scene evaluator's own values agree: c's held end is a's world x at frame 4.
  EXPECT_EQ(b.e->evaluate(20 * f).nodes[3][P::Translation][0], 6);
}

/// a and b, squares the layout stage places in turn; under a, a trimmed path; `live`
/// follows a's world x; `once` captures a's box when its clip starts at frame 5; `both`
/// captures a's and b's world x there; `start` starts a clip from a base that reads a's
/// world x (a clip start cached per track); `cut` trims itself by a's world x (points
/// from the evaluator); `seen` shows by b's world x; `kid` shows through its parent,
/// which shows by a's world x; `apart` reads nothing placed.
struct ForgetScene {
  std::uint32_t a = 0, b = 0, under = 0, count = 0;
};
ForgetScene forget_scene(Package& s) {
  ForgetScene x;
  const auto a = x.a = s.path(0, unit_square());
  x.under = s.path(a, every_verb());
  s.base(x.under, P::TrimEnd, constant({0.5}));
  const auto live = s.group();
  s.base(live, P::Translation, expr({(read(s, a, C::World, 12) * 0.5).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto once = s.path(0, unit_square());
  const auto cut = s.path(0, every_verb());
  s.base(cut, P::TrimEnd, expr({(read(s, a, C::World, 12) * 0.05 + 0.3).id}));
  const auto b = x.b = s.path(0, unit_square());
  const auto seen = s.path(0, unit_square());
  s.base(seen, P::Visible, expr({lt(s.b.constant(-3.5), read(s, b, C::World, 12)).id}));
  const auto both = s.path(0, unit_square());
  const auto start = s.path(0, unit_square());
  s.base(start, P::Translation, expr({read(s, a, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto parent = s.group();
  s.base(parent, P::Visible, expr({lt(s.b.constant(4), read(s, a, C::World, 12)).id}));
  s.path(parent, unit_square());
  const auto apart = s.path(0, unit_square());
  const auto lead = s.frames(5), iv = s.frames(10), rest = s.frames(15);
  s.t().root = s.seq({lead, iv, rest});
  progress(s, once, P::Translation, iv, {captured(s, a, C::PointsBox, 3) + s.b.param(0), s.b.param(2), s.b.param(3)});
  progress(s, both, P::Translation, iv,
           {captured(s, a, C::World, 12) + captured(s, b, C::World, 12) + s.b.param(0), s.b.param(2), s.b.param(3)});
  progress(s, start, P::Translation, iv, {s.b.param(1) + s.b.param(0), s.b.param(2), s.b.param(3)});
  s.tween(apart, P::Translation, iv, constant({0, 0, 0}), constant({4, 1, 0}));
  x.count = std::uint32_t(s.pkg->composition->nodes.size());
  return x;
}

Later a_rows(const ForgetScene& x) {
  return travels({{x.a, 13, 22, 18, 2, 2, 8, 4}}, poses({{x.a, 0, 5, 0}, {x.a, 3, 6, 1}, {x.a, 12, 2, 2}}));
}
Later ab_rows(const ForgetScene& x) {
  return [x](ir::PackageBuild& pb) {
    a_rows(x)(pb);
    travels({{x.b, 5, 10, 10, -3, 1, -4, 2}}, poses({{x.b, 0, -3, 1}}))(pb);
  };
}
const PlacedPose kAPoses[3] = {{0, {5, 0}}, {3, {6, 1}}, {12, {2, 2}}};
const PlacedTravel kATravel[1] = {{13, 22, 18, {2, 2}, {8, 4}}};
const PlacedPose kBPoses[1] = {{0, {-3, 1}}};
const PlacedTravel kBTravel[1] = {{5, 10, 10, {-3, 1}, {-4, 2}}};

/// A trial answer for `node` at `origin` over each span: x's and y's bit for bit.
void same_trial(const RangeEvaluator& x, const RangeEvaluator& y, std::uint32_t node,
                const std::array<Interval, 2>& origin, std::initializer_list<std::pair<std::int64_t, std::int64_t>> spans,
                const std::string& label) {
  for (auto [t0, t1] : spans) {
    const std::string at = label + ": trial of node " + std::to_string(node) + " over [" + std::to_string(t0) + ", " +
                           std::to_string(t1) + ")";
    ir::Diagnostics dx, dy;
    const auto bx = x.box(node, t0, t1, dx, &origin), by = y.box(node, t0, t1, dy, &origin);
    ASSERT_EQ(bool(bx), bool(by)) << at << messages(dx) << messages(dy);
    if (bx)
      for (std::size_t k = 0; k < 6; ++k) {
        EXPECT_EQ(bx->components[k].lo, by->components[k].lo) << at << " box " << k;
        EXPECT_EQ(bx->components[k].hi, by->components[k].hi) << at << " box " << k;
      }
    const auto vx = x.visible(node, t0, t1, dx, &origin), vy = y.visible(node, t0, t1, dy, &origin);
    ASSERT_EQ(bool(vx), bool(vy)) << at;
    if (vx) {
      EXPECT_EQ(vx->may, vy->may) << at;
      EXPECT_EQ(vx->always, vy->always) << at;
    }
  }
}

TEST(RangeEvaluator, PlacingKeepsOnlyAnswersThePlacedNodeCannotChange) {
  // place() forgets the answers of what reaches the placed node and keeps the rest: with
  // every answer cached before each place(), the answers after it are bit for bit those
  // of a fresh evaluator on the package with the rows baked, for every node (a live
  // read of a's world, values taken once from a's box and from a's and b's world, a
  // clip started from a base that reads a, a trimmed path under a and one trimmed by
  // a's place, a presence read from b's place and one through a parent that reads a, a
  // node that reads neither), and for a trial of the node under a, asked before and
  // after.
  Package plain, zero, one, two;
  const ForgetScene x = forget_scene(plain);
  for (Package* s : {&zero, &one, &two}) forget_scene(*s);
  Subject p(plain), fresh0(zero), fresh1(one, a_rows(x)), fresh2(two, ab_rows(x));
  ASSERT_TRUE(p.ok() && fresh0.ok() && fresh1.ok() && fresh2.ok());
  const std::int64_t f = plain.frame;
  const auto spans = {std::pair{0 * f, 5 * f}, std::pair{4 * f, 6 * f}, std::pair{5 * f, 15 * f},
                      std::pair{11 * f, 13 * f}, std::pair{15 * f, 30 * f}, std::pair{0 * f, 30 * f},
                      std::pair{6 * f, 6 * f + 1}};
  const std::array<Interval, 2> origin = {Interval::point(1), Interval::of(0, 0.5)};
  same_answers(*p.r, *fresh0.r, x.count, spans, "before placing");  // every answer cached
  same_trial(*p.r, *fresh0.r, x.under, origin, spans, "before placing");
  ir::Diagnostics d;
  ASSERT_TRUE(p.r->place(x.a, kAPoses, d, kATravel)) << messages(d);
  same_answers(*p.r, *fresh1.r, x.count, spans, "a placed");
  same_trial(*p.r, *fresh1.r, x.under, origin, spans, "a placed");
  ASSERT_TRUE(p.r->place(x.b, kBPoses, d, kBTravel)) << messages(d);
  same_answers(*p.r, *fresh2.r, x.count, spans, "b placed");
  same_trial(*p.r, *fresh2.r, x.under, origin, spans, "b placed");
  EXPECT_EQ(p.r->work().scenes, 1u) << "the trimmed paths' points need the scene, and place() keeps it";
}

/// Every value of the scene evaluators `x` and `y` bit for bit: what each clip takes once, and each
/// node in the states of every frame's start (what a frame shows, and the two before it).
void same_scenes(const SceneEvaluator& x, const SceneEvaluator& y, std::int64_t frames, const std::string& label) {
  const auto bits = [](const auto& a, const auto& b) { return std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0; };
  ASSERT_EQ(impl_of(x).tracks.size(), impl_of(y).tracks.size());
  for (std::uint32_t t = 0; t < impl_of(x).tracks.size(); ++t)
    for (std::uint32_t c = 0; c < impl_of(x).tracks[t].clips.size(); ++c)
      for (const Memo::Kind kind : {Memo::Kind::Start, Memo::Kind::End, Memo::Kind::Capture}) {
        ir::Diagnostics d;
        const auto vx = x.clip_memo({kind, t, c}, d), vy = y.clip_memo({kind, t, c}, d);
        ASSERT_EQ(bool(vx), bool(vy)) << label;
        if (!vx) continue;
        ASSERT_EQ(vx->values.size(), vy->values.size()) << label;
        EXPECT_TRUE(bits(vx->values, vy->values)) << label << ": track " << t << " clip " << c << " kind " << int(kind);
      }
  for (std::int64_t f = 0; f < frames; ++f)
    for (int state = 0; state < 3; ++state) {
      const std::int64_t t = x.grid().frame_start(f);
      ir::Diagnostics d;
      const auto at = [&](const SceneEvaluator& e) {
        return state == 2 ? e.evaluate(t) : e.evaluate_in(t, state ? InstantState::StepsApplied : InstantState::LeftLimit, d);
      };
      const EvaluatedScene sx = at(x), sy = at(y);
      ASSERT_EQ(sx.nodes.size(), sy.nodes.size());
      for (std::size_t n = 0; n < sx.nodes.size(); ++n) {
        const EvaluatedNode &a = sx.nodes[n], &b = sy.nodes[n];
        bool same = bits(a.world, b.world) && bits(a.local, b.local) && bits(a.bounds.min, b.bounds.min) &&
                    bits(a.bounds.max, b.bounds.max);
        for (std::size_t k = 0; k < a.properties.size(); ++k) same = same && bits(a.properties[k], b.properties[k]);
        EXPECT_TRUE(same) << label << ": node " << n << " at frame " << f << ", state " << state;
      }
    }
}

TEST(RangeEvaluator, ASceneGivenANodesRowsIsAFreshOneOnThePackageThatHoldsThem) {
  // set_layout under place(): with every value computed and kept first (each clip's, the instants'
  // states), the one evaluator then given a's rows, and then b's, is bit for bit a fresh one on the
  // package with those rows baked. a's travel follows a rate. A value kept from before a placement
  // that the placement changes (b's capture of a's place, a clip's start from a base that reads a)
  // differs here.
  Package plain, one, two;
  const ForgetScene x = forget_scene(plain);
  forget_scene(one), forget_scene(two);
  std::uint32_t rate = 0;
  for (Package* s : {&plain, &one, &two}) rate = (s->b.param(0) * s->b.param(0)).id;
  const auto rated = [rate, x](const Later& rows) {
    return [rows, rate, x](ir::PackageBuild& pb) {
      rows(pb);
      for (auto& t : pb.object().baked->layout_travel)
        if (t->node == x.a) t->rate = rate;
    };
  };
  Subject p(plain), fresh1(one, rated(a_rows(x))), fresh2(two, rated(ab_rows(x)));
  ASSERT_TRUE(p.ok() && fresh1.ok() && fresh2.ok());
  Package again;
  forget_scene(again);
  (void)(again.b.param(0) * again.b.param(0));
  Subject fresh0(again);
  ASSERT_TRUE(fresh0.ok());
  same_scenes(*p.e, *fresh0.e, 30, "nothing placed");  // every value computed
  const auto give = [&](const Subject& from, std::uint32_t node) {
    const NodePrep& rows = impl_of(*from.e).nodes[node];
    ASSERT_FALSE(rows.layout.empty() || rows.travels.empty());
    set_layout(*p.e, node, rows.layout, rows.travels);
  };
  give(fresh1, x.a);
  same_scenes(*p.e, *fresh1.e, 30, "a placed");
  give(fresh2, x.b);
  same_scenes(*p.e, *fresh2.e, 30, "b placed");
  // And through place(), which makes the rows itself.
  ir::Diagnostics d;
  const PlacedTravel moving[1] = {{13, 22, 18, {2, 2}, {8, 4}, rate}};
  const std::int64_t f = plain.frame;
  const auto spans = {std::pair{0 * f, 30 * f}, std::pair{5 * f, 15 * f}, std::pair{15 * f, 17 * f}};
  same_answers(*p.r, *fresh0.r, x.count, spans, "nothing placed");
  ASSERT_TRUE(p.r->place(x.a, kAPoses, d, moving)) << messages(d);
  same_answers(*p.r, *fresh1.r, x.count, spans, "a placed");
  ASSERT_TRUE(p.r->place(x.b, kBPoses, d, kBTravel)) << messages(d);
  same_answers(*p.r, *fresh2.r, x.count, spans, "b placed");
  EXPECT_EQ(p.r->work().scenes, 1u);
}

TEST(RangeEvaluator, APlacementCostsWhatWasTakenSinceTheLast) {
  // Dropping what a placement can change visits what was made since the last one, not the scene's
  // clips: with `count` clips that each took a capture, all are dropped once, and later placements,
  // each after one more value is asked, drop one's worth however many clips there are.
  const auto dropped = [](int count) {
    Package s;
    const auto a = s.path(0, unit_square());
    const auto span = s.frames(10);
    s.t().root = s.seq({span});
    for (int k = 0; k < count; ++k)
      progress(s, s.path(0, unit_square()), P::Translation, span,
               {captured(s, a, C::World, 12) + s.b.param(0), s.b.param(2), s.b.param(3)});
    Subject x(s);
    EXPECT_TRUE(x.ok());
    ir::Diagnostics d;
    const auto take = [&](std::uint32_t track) { EXPECT_TRUE(x.e->clip_memo({Memo::Kind::Capture, track, 0}, d)); };
    for (int k = 0; k < count; ++k) take(std::uint32_t(k));
    set_layout(*x.e, a, {{0, {1, 0}}}, {});
    const std::uint64_t before = instants_dropped();
    for (int k = 0; k < 4; ++k) {
      take(0);
      set_layout(*x.e, a, {{0, {double(k), 0}}}, {});
    }
    return instants_dropped() - before;
  };
  const std::uint64_t few = dropped(3), many = dropped(48);
  EXPECT_GT(few, 0u);
  EXPECT_EQ(many, few);
}

TEST(RangeEvaluator, APlacementIsRefusedWhereAPackageHoldingItWouldBe) {
  // On the view group, and on a package whose bytes were verified in structure alone and are not
  // what its hash says: PACKAGE_INVALID, with no row placed.
  Package s;
  const auto g = s.group();
  s.pkg->composition->view_group = g;
  const auto a = s.path(g, unit_square());
  s.t().root = s.frames(10);
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const PlacedPose pose[1] = {{0, {3, 0}}};
  ir::Diagnostics d;
  EXPECT_FALSE(x.r->place(g, pose, d));
  EXPECT_TRUE(says(d, "PACKAGE_INVALID", {"view group"})) << messages(d);
  EXPECT_TRUE(x.r->place(a, pose, d)) << messages(d);

  Package t;
  const auto c = t.path(0, unit_square());
  t.t().root = t.frames(10);
  auto built = build(t);
  ASSERT_TRUE(built);
  std::vector<std::uint8_t> file = built->file;
  const auto& hash = built->container->package_hash.bytes;
  const auto at = std::search(file.begin(), file.end(), hash.begin(), hash.end());
  ASSERT_NE(at, file.end());
  *at ^= 1;
  ir::Diagnostics why;
  auto loose = ir::parse_container(file, ir::Verify::Structure, why);
  ASSERT_TRUE(loose) << messages(why);
  auto r = RangeEvaluator::create(*loose, why);
  ASSERT_TRUE(r) << messages(why);
  const auto before = r->box(c, 0, t.frame, why);
  EXPECT_FALSE(r->place(c, pose, why));
  const auto after = r->box(c, 0, t.frame, why);
  ASSERT_TRUE(before && after);
  EXPECT_EQ(before->components[0].lo, after->components[0].lo);
}

TEST(RangeEvaluator, APlacementReachesTheInstantAskedLast) {
  // The one evaluated frame kept is the last asked: asked again there, after a is placed, for a trim
  // that reads a's place, the answer is the placed package's.
  Package plain, one;
  const ForgetScene x = forget_scene(plain);
  forget_scene(one);
  Subject p(plain), fresh1(one, a_rows(x));
  ASSERT_TRUE(p.ok() && fresh1.ok());
  const std::uint32_t cut = x.b - 1;  // forget_scene's order
  ir::Diagnostics d;
  const auto ask = [&](const RangeEvaluator& r) { return r.box(cut, 0, plain.frame, d); };
  const auto before = ask(*p.r);
  ASSERT_TRUE(p.r->place(x.a, kAPoses, d, kATravel)) << messages(d);
  const auto after = ask(*p.r), want = ask(*fresh1.r);
  ASSERT_TRUE(before && after && want) << messages(d);
  bool moved = false;
  for (std::size_t k = 0; k < 6; ++k) {
    EXPECT_EQ(after->components[k].lo, want->components[k].lo) << k;
    EXPECT_EQ(after->components[k].hi, want->components[k].hi) << k;
    moved = moved || before->components[k].lo != want->components[k].lo || before->components[k].hi != want->components[k].hi;
  }
  EXPECT_TRUE(moved) << "the placement changes the answer";
}

TEST(RangeEvaluator, APlacementMakesAgainWhatAnEndNeedsInItsOwnState) {
  // p moves to a's place and q to p's over one interval, so q's end reads p's in the left limit of
  // the instant where both are taken: one state holds both, and p's end is made before that state is
  // held for q's. After a placement both are made again, in that order; asked for from inside the
  // state, p's would wait for it for ever.
  const auto scene = [](Package& s) {
    const auto a = s.path(0, unit_square()), p = s.path(0, unit_square()), q = s.path(0, unit_square());
    const auto span = s.frames(10);
    s.t().root = s.seq({span, s.frames(5)});
    for (const auto& [node, from] : {std::pair{p, a}, std::pair{q, p}})
      s.tween(node, P::Translation, span, constant({0, 0, 0}),
              expr({read(s, from, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
    return a;
  };
  Package plain, baked;
  const auto a = scene(plain);
  scene(baked);
  Subject x(plain), want(baked, poses({{a, 0, 3, 0}}));
  ASSERT_TRUE(x.ok() && want.ok());
  same_scenes(*x.e, *x.e, 15, "nothing placed");
  set_layout(*x.e, a, {{0, {3, 0}}}, {});
  ir::Diagnostics d;
  const auto end = x.e->clip_memo({Memo::Kind::End, 1, 0}, d);  // q's, before anything asks for p's
  ASSERT_TRUE(end) << messages(d);
  EXPECT_EQ(end->values, (std::vector<double>{3, 0, 0}));
  same_scenes(*x.e, *want.e, 15, "a placed");
}

TEST(RangeEvaluator, TwoPlacementsBeforeAPointQueryKeepBothRows) {
  // a and b placed with no query between: the scene evaluator, made after them, holds both
  // batches, so the value `both` takes once from a's and b's world x is the baked package's.
  Package plain, two;
  const ForgetScene x = forget_scene(plain);
  forget_scene(two);
  Subject p(plain), fresh2(two, ab_rows(x));
  ASSERT_TRUE(p.ok() && fresh2.ok());
  ir::Diagnostics d;
  ASSERT_TRUE(p.r->place(x.a, kAPoses, d, kATravel)) << messages(d);
  ASSERT_TRUE(p.r->place(x.b, kBPoses, d, kBTravel)) << messages(d);
  EXPECT_EQ(p.r->work().scenes, 0u);
  const std::int64_t f = plain.frame;
  same_answers(*p.r, *fresh2.r, x.count, {std::pair{5 * f, 15 * f}, std::pair{0 * f, 30 * f}}, "both placed");
  EXPECT_EQ(p.r->work().scenes, 1u);
}

TEST(RangeEvaluator, PlacingHoldsNoReachSetsOfItsOwn) {
  // place() makes the sets of what its node reaches for its own call and drops them; a
  // trial keeps its node's, which a later place() of that node reuses.
  Package s;
  std::vector<std::uint32_t> squares;
  for (int k = 0; k < 3; ++k) squares.push_back(s.path(0, unit_square()));
  s.t().root = s.frames(10);
  Subject x(s);
  ASSERT_TRUE(x.ok());
  ir::Diagnostics d;
  for (std::size_t k = 0; k < 2; ++k) {
    const PlacedPose pose[1] = {{0, {double(k), 0}}};
    ASSERT_TRUE(x.r->place(squares[k], pose, d)) << messages(d);
  }
  EXPECT_EQ(x.r->work().reach_sets_held, 0u);
  const std::array<Interval, 2> origin = {Interval::point(2), Interval::point(0)};
  ASSERT_TRUE(x.r->box(squares[2], 0, s.frame, d, &origin)) << messages(d);
  EXPECT_EQ(x.r->work().reach_sets_held, 1u);
  const PlacedPose pose[1] = {{0, {2, 0}}};
  ASSERT_TRUE(x.r->place(squares[2], pose, d)) << messages(d);
  EXPECT_EQ(x.r->work().reach_sets_held, 1u);
}

TEST(RangeEvaluator, ATravelWhoseSpanOverflowsFlicksIsRefusedAsTheSceneRefusesIt) {
  // Frames -5e11 and 5e11 each start in int64 Flicks at 60 fps, but their difference does
  // not: the scene evaluator refuses such a row ("its span does not fit in int64
  // Flicks"), and so does place(), before publishing any row.
  Package s;
  const auto a = s.path(0, unit_square());
  s.t().root = s.frames(10);
  Subject x(s);
  ASSERT_TRUE(x.ok());
  ir::Diagnostics d;
  const auto before = x.r->box(a, 0, s.frame, d);
  ASSERT_TRUE(before) << messages(d);
  const std::int64_t far = 500'000'000'000;
  const PlacedPose pose[1] = {{0, {3, 0}}};
  const PlacedTravel huge[1] = {{-far, far, far, {0, 0}, {1, 1}}};
  EXPECT_FALSE(x.r->place(a, pose, d, huge));
  EXPECT_TRUE(says(d, "PACKAGE_INVALID", {"does not fit in int64 Flicks"})) << messages(d);
  const auto after = x.r->box(a, 0, s.frame, d);
  ASSERT_TRUE(after) << messages(d);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_EQ(after->components[k].lo, before->components[k].lo) << k;
}

TEST(RangeEvaluator, PlacingMakesOneSceneOnlyWhenAValueAtAnInstantIsNeeded) {
  // Boxes and presence of plain squares need no point value: three place() calls make no
  // scene evaluator. A trimmed path's box needs its frame: one is made, and serves every
  // later place() too.
  Package s;
  const auto a = s.path(0, unit_square()), c = s.path(0, unit_square());
  const auto cut = s.path(0, every_verb());
  s.base(cut, P::TrimEnd, constant({0.5}));
  s.t().root = s.frames(20);
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  for (std::int64_t k = 0; k < 3; ++k) {
    const PlacedPose pose[1] = {{k, {double(k), 0}}};
    ASSERT_TRUE(x.r->place(a, pose, d)) << messages(d);
    ASSERT_TRUE(x.r->box(c, 0, 20 * f, d) && x.r->box(a, 0, 20 * f, d) && x.r->visible(a, 0, 20 * f, d))
        << messages(d);
  }
  EXPECT_EQ(x.r->work().scenes, 0u);
  ASSERT_TRUE(x.r->box(cut, 0, f, d)) << messages(d);
  ASSERT_TRUE(x.r->box(cut, f, 2 * f, d)) << messages(d);
  EXPECT_EQ(x.r->work().scenes, 1u);
  // Placing c keeps cut's answers (cut does not reach c); a range not asked before
  // needs the scene again, which has taken c's row.
  const PlacedPose later[1] = {{5, {9, 9}}};
  ASSERT_TRUE(x.r->place(c, later, d)) << messages(d);
  ASSERT_TRUE(x.r->box(cut, 0, f, d)) << messages(d);
  EXPECT_EQ(x.r->work().scenes, 1u);
  ASSERT_TRUE(x.r->box(cut, 2 * f, 3 * f, d)) << messages(d);
  EXPECT_EQ(x.r->work().scenes, 1u);
}

/// p, a square the layout stage tries at candidate origins; q, outside p's subtree,
/// follows p's world x; c, inside it, reads p's world x and q's x; k, inside it,
/// holds a box of its own.
struct TrialScene {
  std::uint32_t p, q, c, k;
};
TrialScene trial_scene(Package& s) {
  TrialScene t;
  t.p = s.path(0, unit_square());
  t.q = s.group();
  s.base(t.q, P::Translation, expr({(read(s, t.p, C::World, 12) + 2.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  t.c = s.path(t.p, unit_square());
  s.base(t.c, P::Translation,
         expr({(read(s, t.p, C::World, 12) * 0.5).id, (read(s, t.q, C::Property, 0) * 0.25).id, s.b.constant(0).id}));
  t.k = s.path(t.p, unit_square());
  s.base(t.k, P::Translation, constant({0, 3, 0}));
  return t;
}

TEST(RangeEvaluator, ATrialOriginReachesEveryReadOfTheNode) {
  // The box of p's subtree with p tried at an origin is the box of a package with that
  // origin baked: c moves by its own read of p's world and through q's.
  const std::int64_t f = Package().frame;
  Package plain;
  const TrialScene t = trial_scene(plain);
  plain.t().root = plain.frames(20);
  Subject x(plain);
  ASSERT_TRUE(x.ok());
  ir::Diagnostics d;
  const auto before = x.r->box(t.p, 0, f, d);
  ASSERT_TRUE(before) << messages(d);
  for (double at : {5.0, -3.0}) {
    Package baked;
    trial_scene(baked);
    baked.t().root = baked.frames(20);
    Subject y(baked, poses({{t.p, 0, at, 1}}));
    ASSERT_TRUE(y.ok());
    const std::array<Interval, 2> point = {Interval::point(at), Interval::point(1)};
    const auto tried = x.r->box(t.p, 0, f, d, &point), want = y.r->box(t.p, 0, f, d);
    ASSERT_TRUE(tried && want) << messages(d);
    for (std::size_t k = 0; k < 6; ++k) {
      EXPECT_EQ(tried->components[k].lo, want->components[k].lo) << at << " " << k;
      EXPECT_EQ(tried->components[k].hi, want->components[k].hi) << at << " " << k;
    }
    // The evaluator's box at that origin lies in a trial around it.
    const std::array<Interval, 2> around = {Interval::of(at - 1, at + 1), Interval::of(0, 2)};
    const auto wide = x.r->box(t.p, 0, f, d, &around);
    ASSERT_TRUE(wide) << messages(d);
    Oracle o(*y.built, *y.e);
    const auto truth = o.box(o.at(f / 2), t.p);
    for (std::size_t k = 0; k < 6; ++k) EXPECT_TRUE(wide->components[k].contains(truth[k])) << at << " " << k;
  }
  // A trial leaves the answers without one as they were.
  const auto after = x.r->box(t.p, 0, f, d);
  ASSERT_TRUE(after) << messages(d);
  for (std::size_t k = 0; k < 6; ++k) {
    EXPECT_EQ(after->components[k].lo, before->components[k].lo) << k;
    EXPECT_EQ(after->components[k].hi, before->components[k].hi) << k;
  }
}

TEST(RangeEvaluator, AValueTakenOnceThatReadsATrialIsRefused) {
  // m, in p's subtree, captures q's x when its clip starts; q follows p's world: no
  // scene holds p at a trial origin, so the capture is refused by name, and the box
  // without a trial is answered.
  Package s;
  const TrialScene t = trial_scene(s);
  const auto m = s.path(t.p, unit_square());
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  progress(s, m, P::Translation, iv, {captured(s, t.q, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const std::int64_t f = s.frame;
  const std::array<Interval, 2> trial = {Interval::point(4), Interval::point(0)};
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(x.r->box(t.p, 6 * f, 7 * f, d, &trial)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"on trial", "the captures of"})) << messages(d);
  ir::Diagnostics ok;
  EXPECT_TRUE(x.r->box(t.p, 6 * f, 7 * f, ok)) << messages(ok);
  EXPECT_TRUE(x.r->box(t.p, 0, f, ok, &trial)) << messages(ok);  // before the clip: nothing taken once
}

// ------------------------------------------------------------------ what a clip takes once

TEST(RangeRefusals, AValueTakenOnceIsRefusedWhereARangeIs) {
  // b captures a function curve's box, c a spring's held end: each value
  // the scene evaluator would give is refused as the range over it is.
  Package s;
  const E u = s.b.param(0);
  const auto curve = s.curve(0, u, u * u, -1, 1);
  const auto spring = s.path(0, unit_square());
  const auto b = s.path(0, unit_square()), c = s.path(0, unit_square());
  const auto bounce = s.frames(5), iv = s.frames(10);
  s.t().root = s.seq({bounce, iv, s.frames(5)});
  s.spring(spring, P::Translation, bounce, constant({3, 0, 0}), 40, 6);
  progress(s, b, P::Translation, iv, {captured(s, curve, C::PointsBox, 3) + s.b.param(0), s.b.param(2), s.b.param(3)});
  progress(s, c, P::Translation, iv, {captured(s, spring, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const std::int64_t f = s.frame;
  auto d = refusal([&](ir::Diagnostics& d) { return bool(x.r->property(b, P::Translation, 0, 6 * f, 7 * f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 1)", "function curve", "the captures of"}))
      << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(x.r->property(c, P::Translation, 0, 6 * f, 7 * f, d)); });
  EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Spring", "the captures of"})) << messages(d);
}

TEST(RangeEvaluator, AReadInAFrameComposesBelowItsFrame) {
  // A parent at x = 10 holds a child square at x = 2. The child's World x read in the parent's
  // frame (Read.frame) is 2, its world read 12; its points box's right edge in that frame is 3.
  // A framed read is enclosed as the product of the locals below its frame (scene.cpp's
  // relative()), live over a range or taken once at a clip's start, never as its world read; the
  // same values written through world reads (the parent only translates) are enclosed too.
  struct Nodes {
    std::uint32_t live = 0, once = 0, boxed = 0;
  };
  auto scene = [](Package& s, bool framed_form, Nodes& n) {
    const auto parent = s.group();
    s.base(parent, P::Translation, constant({10, 0, 0}));
    const auto child = s.path(parent, unit_square());
    s.base(child, P::Translation, constant({2, 0, 0}));
    auto in_parent = [&](C channel, std::uint32_t component, bool capture) {
      if (!framed_form) return read(s, child, channel, component, P::Translation, capture) -
                               read(s, parent, C::World, 12, P::Translation, capture);
      const E leaf = read(s, child, channel, component, P::Translation, capture);
      s.pkg->composition->reads.back()->frame = parent;
      return leaf;
    };
    n.live = s.path(0, unit_square());
    s.base(n.live, P::Translation, expr({in_parent(C::World, 12, false).id, s.b.constant(0).id, s.b.constant(0).id}));
    n.once = s.path(0, unit_square());
    const auto iv = s.frames(10);
    s.t().root = s.seq({s.frames(2), iv, s.frames(2)});
    progress(s, n.once, P::Translation, iv, {in_parent(C::World, 12, true) + s.b.param(0), s.b.param(2), s.b.param(3)});
    n.boxed = s.path(0, unit_square());
    s.base(n.boxed, P::Translation,
           expr({in_parent(C::PointsBox, 3, false).id, s.b.constant(0).id, s.b.constant(0).id}));
  };
  for (const bool framed : {true, false}) {
    SCOPED_TRACE(framed ? "framed" : "through world reads");
    Nodes n;
    Package s;
    scene(s, framed, n);
    Subject x(s);
    ASSERT_TRUE(x.ok());
    const std::int64_t f = s.frame;
    ir::Diagnostics d;
    const auto got = x.r->property(n.live, P::Translation, 0, 0, 4 * f, d);
    ASSERT_TRUE(got) << messages(d);
    EXPECT_TRUE(got->contains(2)) << got->lo << " " << got->hi;
    EXPECT_LT(got->hi, 12);
    if (framed) EXPECT_TRUE(got->is_point());  // a constant: the evaluator's value itself
    // Taken at the clip's start (frame 2) plus its progress, (t - 2) / 10 frames: over [4, 6)
    // from 2.2 at frame 4 to its last Flick's value, within [2, 3].
    const auto caught = x.r->property(n.once, P::Translation, 0, 4 * f, 6 * f, d);
    ASSERT_TRUE(caught) << messages(d);
    EXPECT_TRUE(caught->contains(2.0 + 0.2)) << caught->lo << " " << caught->hi;
    EXPECT_TRUE(caught->contains(2.0 + double(4 * f - 1) / double(10 * f))) << caught->lo << " " << caught->hi;
    EXPECT_GE(caught->lo, 2);
    EXPECT_LE(caught->hi, 3);
    const auto boxed = x.r->property(n.boxed, P::Translation, 0, 0, 4 * f, d);
    ASSERT_TRUE(boxed) << messages(d);
    EXPECT_TRUE(boxed->contains(3)) << boxed->lo << " " << boxed->hi;
    if (framed) EXPECT_TRUE(boxed->is_point());
    EXPECT_TRUE(d.items().empty()) << messages(d);
  }
}

TEST(RangeEvaluator, ABoxInItsParentsFrameOfASquarePlacedByItsOwnBoxIsNoCycle) {
  // A square placed by its own PointsBox in its own frame (playback's ReadFrame
  // ABoxInItsOwnFrameReadsNothingOfItsOwnTransform), under a group that scales by 2; a reader
  // takes the square's PointsBox in the group's frame, asked cold. That box's transform reads the
  // square's own-frame box: the same node over the same range, another frame (another answer),
  // and no cycle. Contained, as the evaluator gives it.
  Package s;
  s.t().root = s.frames(4);
  const auto g = s.group();
  s.base(g, P::Scale, constant({2, 2, 1}));
  const auto sq = s.path(g, unit_square());
  auto in = [&](std::uint32_t frame) {
    const E leaf = read(s, sq, C::PointsBox, 3);
    s.pkg->composition->reads.back()->frame = frame;
    return leaf;
  };
  s.base(sq, P::Translation, expr({in(sq).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({in(g).id, s.b.constant(0).id, s.b.constant(0).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto v = t.r->property(reader, P::Translation, 0, 0, s.frame, d);
  ASSERT_TRUE(v) << messages(d);
  const double want = t.e->evaluate(0).nodes[reader][P::Translation][0];
  EXPECT_TRUE(v->contains(want)) << want << " " << show(*v);
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

TEST(RangeEvaluator, ABoxReadInItsOwnFrameByItsOwnPlaceIsAnsweredWithAndWithoutATrial) {
  // N, under a moving group, has an untracked Translation that reads its own PointsBox in its own
  // frame; its scale tweens. RangeEvaluator::box(N) asks N's box in the header's frame, whose
  // transform reads N's own-frame box: another answer of the same node, no cycle. Answered asked
  // cold; then over every range of the row, without a trial origin and with one about N's origin
  // (0, 0), each holding playback's box at the row's instants.
  Package s;
  const auto iv = s.frames(8);
  s.t().root = s.seq({iv, s.frames(4)});
  const auto p = s.group();
  s.tween(p, P::Translation, iv, constant({0, 0, 0}), constant({1, -0.5, 0}));
  const auto n = s.path(p, unit_square());
  s.tween(n, P::Scale, iv, constant({1, 1, 1}), constant({0.5, 2, 1}));
  const E own = read(s, n, C::PointsBox, 3);
  s.pkg->composition->reads.back()->frame = n;
  s.base(n, P::Translation, expr({own.id, s.b.constant(0).id, s.b.constant(0).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  {  // Cold, without a trial: no answer of N's own-frame box held yet, as contain() would warm it.
    auto cold = ranges(*t.built);
    ASSERT_TRUE(cold);
    ir::Diagnostics d;
    EXPECT_TRUE(cold->box(n, 0, 12 * s.frame, d)) << messages(d);
  }
  Tally tally;
  t.check("a box read in its own frame by its own place", tally, {p, n});
  Oracle o(*t.built, *t.e);
  const std::vector<std::int64_t> bounds = boundaries(*t.built, *t.e);
  const std::array<Interval, 2> origin = {Interval{-0.25, 0.25}, Interval{-0.25, 0.25}};
  for (const auto& [t0, t1] : ranges_of(*t.built, *t.e, bounds)) {
    ir::Diagnostics d;
    const auto bx = t.r->box(n, t0, t1, d, &origin);
    ASSERT_TRUE(bx) << "[" << t0 << ", " << t1 << ") " << messages(d);
    for (const std::int64_t x : instants(*t.e, t0, t1, bounds)) {
      const std::array<double, 6> want = o.box(o.at(x), n);
      for (std::size_t k = 0; k < 6; ++k)
        EXPECT_TRUE(bx->components[k].contains(want[k]))
            << "at " << x << ": component " << k << " = " << want[k] << " outside " << show(bx->components[k]);
    }
  }
}

TEST(RangeEvaluator, AnAncestorPlacedByItsDescendantsBoxInItsFrameIsAnswered) {
  // X's Translation reads its descendant N's PointsBox in X's frame; X sits under A, and a reader
  // at the root takes N's PointsBox in A's frame. N's box in A's frame (and in the header's, asked
  // of every node) runs through X's transform, which reads N's box in X's frame: another answer,
  // no cycle. Answered asked cold, each way, and contained over the row.
  Package s;
  const auto iv = s.frames(8);
  s.t().root = s.seq({iv, s.frames(4)});
  const auto a = s.group();
  s.base(a, P::Scale, constant({2, 2, 1}));
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({-1, 0.5, 0}));
  const auto x = s.group(a);
  const auto n = s.path(x, unit_square());
  s.tween(n, P::Translation, iv, constant({0.25, 0, 0}), constant({0.75, 0.5, 0}));
  auto in = [&](std::uint32_t frame) {
    const E leaf = read(s, n, C::PointsBox, 3);
    s.pkg->composition->reads.back()->frame = frame;
    return leaf;
  };
  s.base(x, P::Translation, expr({(-in(x)).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({in(a).id, s.b.constant(0).id, s.b.constant(0).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  // Cold: no answer of X's transform held yet, as contain() would warm it asking node by node.
  for (const bool through_box : {false, true}) {
    auto cold = ranges(*t.built);
    ASSERT_TRUE(cold);
    ir::Diagnostics d;
    const std::int64_t end = 12 * s.frame;
    if (through_box)
      EXPECT_TRUE(cold->box(n, 0, end, d)) << messages(d);
    else
      EXPECT_TRUE(cold->property(reader, P::Translation, 0, 0, end, d)) << messages(d);
  }
  Tally tally;
  t.check("an ancestor placed by its descendant's box in its frame", tally, {a, x, n, reader});
  EXPECT_GT(tally.checks, 0u);
}

TEST(RangeRefusals, AFramedCaptureUnderATrialOriginMeetsTheTrialsRefusal) {
  // p is tried at an origin; m, in p's subtree, captures its sibling k's World x in p's frame
  // when its clip starts. A framed read is enclosed now; a value a clip takes once that may read
  // a node whose origin is on trial is refused as such (no scene holds a trial), with the chain.
  Package s;
  const TrialScene t = trial_scene(s);
  const auto m = s.path(t.p, unit_square());
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  const E x_of_k = captured(s, t.k, C::World, 12);
  s.pkg->composition->reads.back()->frame = t.p;
  progress(s, m, P::Translation, iv, {x_of_k + s.b.param(0), s.b.param(2), s.b.param(3)});
  Subject x(s);
  ASSERT_TRUE(x.ok());
  const std::int64_t f = s.frame;
  const std::array<Interval, 2> trial = {Interval::point(4), Interval::point(0)};
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(x.r->box(t.p, 6 * f, 7 * f, d, &trial)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"on trial", "the captures of"})) << messages(d);
  // Without a trial the capture is the evaluator's: k's x in p's frame, 0.
  ir::Diagnostics plain;
  EXPECT_TRUE(x.r->box(t.p, 6 * f, 7 * f, plain)) << messages(plain);
}

// ------------------------------------------------------------------ progress at a clip's ends

TEST(RangeEvaluator, ARateDefinedOnlyInsideTheClipIsAnsweredAtItsEnds) {
  // sqrt(p) is defined at a clip's start, sqrt(1 - p) at its end, sqrt of the clip's
  // seconds at its start and sqrt of time at 0: a range touching either end is answered,
  // with no NaN, and contains the evaluator's values.
  Package s;
  const auto a = s.path(0, unit_square()), b = s.path(0, unit_square()), c = s.path(0, unit_square());
  const auto g = s.group();
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(5)});
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({4, 0, 0}), S::ClipMode::Absolute, 0,
          sqrt(s.b.param(0)).id);
  s.tween(b, P::Translation, iv, constant({0, 0, 0}), constant({4, 0, 0}), S::ClipMode::Absolute, 0,
          (1.0 - sqrt(1.0 - s.b.param(0))).id);
  s.expr_clip(c, P::Translation, iv, {sqrt(s.b.param(0)).id, s.b.constant(0).id, s.b.constant(0).id});
  s.base(g, P::Opacity, expr({sqrt(s.b.time()).id}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  const std::array<std::pair<std::int64_t, std::int64_t>, 4> spans = {
      {{0, f}, {9 * f, 10 * f}, {10 * f - 1, 10 * f}, {0, 1}}};
  for (auto [t0, t1] : spans)
    for (std::uint32_t n : {a, b, c, g}) {
      ir::Diagnostics d;
      const auto v = t.r->property(n, n == g ? P::Opacity : P::Translation, 0, t0, t1, d);
      ASSERT_TRUE(v) << messages(d);
      EXPECT_FALSE(v->may_be_nan) << n << " over [" << t0 << ", " << t1 << ")" << show(*v);
      if (n != g) EXPECT_TRUE(t.r->box(n, t0, t1, d)) << messages(d);
    }
  Tally tally;
  t.check("a rate defined inside its clip", tally, {0, a, b, c, g});
}

// ------------------------------------------------------------------ footprints

TEST(RangeEvaluator, AFootprintTakesTheDrawTestsAndHalfTheStroke) {
  // The engine's draw tests (scene.h opacity_shows, fill_shows, stroke_shows), asked of
  // upper bounds. A V of two chords whose half angle has sine 1/3.5: the snapshot's
  // mitred tip reaches 3.5 half widths past the vertex (inside the miter limit of 4),
  // past the footprint's half width: the named limit the caller's clearance margin
  // covers.
  Package s;
  const double half = std::asin(1 / 3.5);  // half the corner's angle
  const double dx = std::cos(half), dy = std::sin(half);
  using V = S::PathVerb;
  const auto v = s.path(0, path_data({V::MoveTo, V::LineTo, V::LineTo}, {-2 * dx, 2 * dy, 0, 0, -2 * dx, -2 * dy}));
  s.base(v, P::StrokeWidth, constant({0.5}));  // the default fill opacity, 0: no fill
  const auto sq = s.path(0, unit_square());
  s.base(sq, P::Translation, constant({5, 0, 0}));
  s.base(sq, P::StrokeWidth, constant({0.2}));
  const auto curve = s.sampled(0, 0, 20, 1, std::vector<double>(21, 0.0));
  s.base(curve, P::Translation, constant({0, 10, 0}));
  const auto filled = s.path(0, unit_square());  // fill shows, a stroke too
  s.base(filled, P::Translation, constant({5, 0, 0}));
  s.base(filled, P::StrokeWidth, constant({0.2}));
  s.base(filled, P::FillOpacity, constant({1}));
  const auto fill_only = s.path(0, unit_square());  // fill shows, no stroke
  s.base(fill_only, P::Translation, constant({5, 0, 0}));
  s.base(fill_only, P::FillOpacity, constant({1}));
  s.base(fill_only, P::StrokeOpacity, constant({0}));
  const auto bare = s.path(0, unit_square());  // neither fill nor stroke
  s.base(bare, P::StrokeWidth, constant({0}));
  const auto hidden = s.path(0, unit_square());  // the node itself does not draw
  s.base(hidden, P::FillOpacity, constant({1}));
  s.base(hidden, P::Opacity, constant({0}));
  const auto mover = s.path(0, unit_square());
  const auto huge = s.path(0, unit_square());
  s.base(huge, P::StrokeWidth, constant({1e308}));
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(5), step, s.frames(5)});
  s.tween(mover, P::Translation, step, constant({0, -9, 0}), constant({0, -9, 0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  const auto tip_x = 0.25 * 3.5;  // the tip, along the bisector (+x) from the vertex at 0
  ir::Diagnostics d;
  // No fill shows: a box per segment (the V's two chords, the square's three and its
  // close), a box per run of 8 chords of the sampled curve (20 chords: 3 runs), each
  // inflated by half its stroke's width.
  for (auto [n, want] : {std::pair{v, 2u}, std::pair{sq, 4u}, std::pair{curve, 3u}}) {
    const auto one = t.r->footprint(n, 0, f, d);
    ASSERT_TRUE(one) << messages(d);
    EXPECT_EQ(one->size(), want) << n;
  }
  {
    const auto vb = t.r->footprint(v, 0, f, d);
    ASSERT_TRUE(vb) << messages(d);
    for (const FootprintBox& b : *vb) {
      EXPECT_GE(b.max[0], 0.25);
      EXPECT_LT(b.max[0], 0.25 + 1e-12);
      EXPECT_LT(b.max[0], tip_x);  // the named limit
    }
    const auto runs = *t.r->footprint(curve, 0, f, d);
    ASSERT_FALSE(runs.empty());
    EXPECT_LE(runs.front().min[0], 0);
    EXPECT_GE(runs.back().max[0], 20);
  }
  // A fill that shows: the whole box, inflated by half the stroke; without a stroke,
  // not inflated.
  {
    const auto fb = t.r->footprint(filled, 0, f, d);
    ASSERT_TRUE(fb && fb->size() == 1) << messages(d);
    EXPECT_LE((*fb)[0].min[0], 3.9);
    EXPECT_GT((*fb)[0].min[0], 3.9 - 1e-8);  // the width as the snapshot narrows it
    const auto fo = t.r->footprint(fill_only, 0, f, d);
    ASSERT_TRUE(fo && fo->size() == 1) << messages(d);
    EXPECT_EQ((*fo)[0].min[0], 4);
    EXPECT_EQ((*fo)[0].max[0], 6);
  }
  // No stroke draws either: nothing; the node itself does not draw: nothing.
  for (std::uint32_t n : {bare, hidden}) {
    const auto e = t.r->footprint(n, 0, f, d);
    ASSERT_TRUE(e) << messages(d);
    EXPECT_TRUE(e->empty()) << n;
  }
  // A huge stroke's reach is not finite: refused by name, and so is the scene's.
  auto refused = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(huge, 0, f, d)); });
  EXPECT_TRUE(says(refused, "LAYOUT_UNSUPPORTED", {"not finite"})) << messages(refused);
  EXPECT_FALSE(t.r->footprint(0, 0, f, d)) << "the huge stroke is in the scene";
  // A step inside the range: its box may jump.
  const auto moved = t.r->footprint(mover, 4 * f, 6 * f, d);
  ASSERT_TRUE(moved && !moved->empty()) << messages(d);
  for (const FootprintBox& x : *moved) EXPECT_TRUE(x.may_jump);
  const auto still = t.r->footprint(mover, 0, f, d);
  ASSERT_TRUE(still && !still->empty());
  for (const FootprintBox& x : *still) EXPECT_FALSE(x.may_jump);
  // The node test is asked of the effective opacity: 1e-30 under 1e-30 rounds to 0 in
  // f32 and draws nothing, though each alone would show.
  Package o;
  const auto g = o.group();
  o.base(g, P::Opacity, constant({1e-30}));
  const auto in = o.path(g, unit_square());
  o.base(in, P::Opacity, constant({1e-30}));
  o.base(in, P::FillOpacity, constant({1}));
  const auto alone = o.path(0, unit_square());
  o.base(alone, P::Opacity, constant({1e-30}));
  o.base(alone, P::FillOpacity, constant({1}));
  o.t().root = o.frames(5);
  Subject u(o);
  ASSERT_TRUE(u.ok());
  const auto under = u.r->footprint(in, 0, o.frame, d), one = u.r->footprint(alone, 0, o.frame, d);
  ASSERT_TRUE(under && one) << messages(d);
  EXPECT_TRUE(under->empty());
  EXPECT_EQ(one->size(), 1u);
}

TEST(RangeEvaluator, WhatDecidesAFootprintCarriesItsJump) {
  // A fill that shows from frame 5 (a FillOpacity step from 0 to 1), no stroke: no box
  // before, the whole box after, and a range across the step has the box marked as one
  // that may jump; so does a step of the node's opacity or its stroke opacity under the
  // node and stroke tests.
  Package s;
  const auto a = s.path(0, unit_square()), b = s.path(0, unit_square()), c = s.path(0, unit_square());
  s.base(a, P::FillOpacity, constant({0}));
  s.base(a, P::StrokeWidth, constant({0}));
  s.base(b, P::Opacity, constant({0}));
  s.base(b, P::FillOpacity, constant({1}));
  s.base(c, P::FillOpacity, constant({0}));
  s.base(c, P::StrokeOpacity, constant({0}));
  s.base(c, P::StrokeWidth, constant({0.1}));
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(5), step, s.frames(5)});
  s.tween(a, P::FillOpacity, step, constant({1}), constant({1}));
  s.tween(b, P::Opacity, step, constant({1}), constant({1}));
  s.tween(c, P::StrokeOpacity, step, constant({1}), constant({1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  for (std::uint32_t n : {a, b, c}) {
    const auto before = t.r->footprint(n, 0, 4 * f, d), across = t.r->footprint(n, 4 * f, 6 * f, d),
               after = t.r->footprint(n, 6 * f, 8 * f, d);
    ASSERT_TRUE(before && across && after) << messages(d);
    EXPECT_TRUE(before->empty()) << n;
    ASSERT_FALSE(across->empty()) << n;
    ASSERT_FALSE(after->empty()) << n;
    for (const FootprintBox& x : *across) EXPECT_TRUE(x.may_jump) << n;
    for (const FootprintBox& x : *after) EXPECT_FALSE(x.may_jump) << n;
  }
  // A tween of the fill opacity from 0 to 1 over the range: its upper bound shows, the
  // whole box.
  Package q;
  const auto e = q.path(0, unit_square());
  q.base(e, P::StrokeWidth, constant({0}));
  const auto iv = q.frames(10);
  q.t().root = iv;
  q.tween(e, P::FillOpacity, iv, constant({0}), constant({1}));
  Subject w(q);
  ASSERT_TRUE(w.ok());
  const auto fade = w.r->footprint(e, 0, 2 * q.frame, d);
  ASSERT_TRUE(fade) << messages(d);
  EXPECT_EQ(fade->size(), 1u);
}

TEST(RangeEvaluator, AFootprintReachesTheStrokeAsDrawnUnderAnInheritedScale) {
  // The snapshot draws a stroke at its StrokeWidth times the StrokeScale inherited down
  // the tree (scene.h stroke_width), and asks its stroke test of that product: so do the
  // footprint's stroke test and reach. Unit squares, no fill, stroke 0.2: under 2 * 1.5
  // drawn 0.6 wide; under 0.25, 0.05; under 0 or a negative product, no stroke; under
  // two negatives, 0.2; under a tween to 4 and an expression of time, what each frame
  // draws.
  Package s;
  std::vector<std::uint32_t> drawn, none;
  const auto square = [&](std::uint32_t parent, std::vector<std::uint32_t>& into, double width = 0.2) {
    const auto n = s.path(parent, unit_square());
    s.base(n, P::StrokeWidth, constant({width}));
    into.push_back(n);
    return n;
  };
  const auto scaled = [&](std::uint32_t parent, double k) {
    const auto g = s.group(parent);
    s.base(g, P::StrokeScale, constant({k}));
    return g;
  };
  const auto wide = square(scaled(scaled(0, 2), 1.5), drawn);
  square(scaled(0, 0.25), drawn);
  square(scaled(0, 0), none);
  square(scaled(0, -1), none);
  const auto twice = square(scaled(0, -1), drawn);
  s.base(twice, P::StrokeScale, constant({-1}));
  const auto grown = scaled(0, 1);
  square(grown, drawn);
  const auto waving = s.group();
  s.base(waving, P::StrokeScale, expr({(2.0 + sin(s.b.time() * 3.0)).id}));
  square(waving, drawn);
  const auto huge = square(scaled(0, 1e10), none, 1e30);  // 1e30 is finite in f32; 1e40 is not
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(5)});
  s.tween(grown, P::StrokeScale, iv, constant({1}), constant({4}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Oracle o(*t.built, *t.e);
  const std::int64_t f = s.frame;
  for (std::int64_t k = 0; k < 15; ++k) {
    for (std::uint32_t n : drawn) {
      ir::Diagnostics d;
      const auto fp = t.r->footprint(n, k * f, (k + 1) * f, d);
      ASSERT_TRUE(fp) << n << ": " << messages(d);
      ASSERT_FALSE(fp->empty()) << n;
      double lo = std::numeric_limits<double>::infinity(), hi = -lo;
      for (const FootprintBox& b : *fp) lo = std::min(lo, b.min[0]), hi = std::max(hi, b.max[0]);
      double most = 0;  // the largest half width the snapshot draws over the frame
      for (std::int64_t at : {k * f, k * f + f / 3, k * f + f / 2, (k + 1) * f - 1}) {
        const EvaluatedNode& en = o.at(at).nodes[n];
        ASSERT_TRUE(stroke_shows(stroke_width(en), en[P::StrokeOpacity][0])) << n << " at " << at;
        const double half = double(float(stroke_width(en))) / 2;
        most = std::max(most, half);
        EXPECT_LE(lo, -1 - half) << n << " at " << at;
        EXPECT_GE(hi, 1 + half) << n << " at " << at;
      }
      if (n == wide) {  // a constant product: the reach is the drawn half width itself
        EXPECT_NEAR(most, 0.3, 1e-7);
        EXPECT_GT(lo, -1 - most - 1e-12);
      }
    }
    for (std::uint32_t n : none) {
      if (n == huge) continue;
      ir::Diagnostics d;
      const auto fp = t.r->footprint(n, k * f, (k + 1) * f, d);
      ASSERT_TRUE(fp) << n << ": " << messages(d);
      EXPECT_TRUE(fp->empty()) << n;
      EXPECT_FALSE(stroke_shows(stroke_width(o.at(k * f).nodes[n]), 1)) << n;
    }
  }
  // A product the snapshot narrows to an infinite f32: refused by name; with a scale
  // whose product is finite, answered.
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(huge, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"stroke's drawn width", "inherited stroke_scale", "not finite"}))
      << messages(d);
  Package q;
  const auto g = q.group();
  q.base(g, P::StrokeScale, constant({1e-10}));
  const auto fine = q.path(g, unit_square());
  q.base(fine, P::StrokeWidth, constant({1e30}));
  q.t().root = q.frames(5);
  Subject u(q);
  ASSERT_TRUE(u.ok());
  ir::Diagnostics ok;
  const auto answered = u.r->footprint(fine, 0, q.frame, ok);
  ASSERT_TRUE(answered) << messages(ok);
  EXPECT_FALSE(answered->empty());
}

/// Each segment of the evaluator's realized path of `n` (a cubic in 16) at instants inside each
/// frame (at its ends and 3 points between) lies in a box of the node's footprint over
/// that frame; returns the path's point count at each frame start.
std::vector<std::size_t> realized_inside(Subject& t, std::uint32_t n, std::int64_t f, std::int64_t frames,
                                         std::size_t& checks) {
  Oracle o(*t.built, *t.e);
  std::vector<std::size_t> counts;
  for (std::int64_t k = 0; k < frames; ++k) {
    ir::Diagnostics d;
    const auto fp = t.r->footprint(n, k * f, (k + 1) * f, d);
    if (!fp) {
      ADD_FAILURE() << "node " << n << " frame " << k << ": " << messages(d);
      return counts;
    }
    for (std::int64_t t0 : {k * f, k * f + f / 3, (k + 1) * f - 1}) {
      const EvaluatedNode& en = o.at(t0).nodes[n];
      if (!en.geometry.path || !en.geometry.path->complete) {
        ADD_FAILURE() << "node " << n << " at " << t0 << ": no realized curve";
        continue;
      }
      if (t0 == k * f) counts.push_back(en.geometry.path->points.size() / 2);
      const EvaluatedPath chords = in_chords(*en.geometry.path, 16);
      const auto& pts = chords.points;
      const auto& verbs = chords.verbs;
      const Mat4& w = en.world;
      auto inside = [&](double x, double y) {
        const double wx = w[0] * x + w[4] * y + w[12], wy = w[1] * x + w[5] * y + w[13];
        ++checks;
        for (const FootprintBox& b : *fp)
          if (b.node == n && b.min[0] <= wx && wx <= b.max[0] && b.min[1] <= wy && wy <= b.max[1]) return true;
        ADD_FAILURE() << "node " << n << " at " << t0 << ": (" << wx << ", " << wy << ") in no box";
        return false;
      };
      bool ok = true;
      for (std::size_t j = 0; ok && j < verbs.size(); ++j) {
        const double x1 = pts[2 * j], y1 = pts[2 * j + 1];
        if (verbs[j] == std::uint8_t(S::PathVerb::LineTo) && j > 0) {
          const double x0 = pts[2 * j - 2], y0 = pts[2 * j - 1];
          for (int q = 1; ok && q < 4; ++q) ok = inside(x0 + (x1 - x0) * q / 4, y0 + (y1 - y0) * q / 4);
        }
        if (ok) ok = inside(x1, y1);
      }
    }
  }
  return counts;
}

TEST(RangeEvaluator, FunctionCurveFootprint) {
  // Curves of their parameter alone under a scale that grows 0.02 to 60 (the evaluator
  // realizes each at a tolerance its world's stretch sets) and under a still scale of
  // 37: a wave stroked a nanometre wide (its chords in runs, with nothing but the
  // slack between the realized curve and the boxes), a parabola at the default
  // stroke, a filled circle (the whole box). Every realized segment, at instants of
  // every frame, lies in the footprint over that frame.
  Package s;
  const E u = s.b.param(0);
  const auto grow = s.group(), still = s.group();
  s.base(still, P::Scale, constant({37, 37, 1}));
  const auto wave = s.curve(grow, u, sin(u * 20.0) * 0.5, -1, 1);
  s.base(wave, P::StrokeWidth, constant({1e-9}));
  const auto parabola = s.curve(grow, u, u * u, -1, 1);
  const auto circle = s.curve(grow, cos(u), sin(u), 0, 2 * std::numbers::pi);
  s.base(circle, P::FillOpacity, constant({1}));
  const auto fixed = s.curve(still, u * 0.1, sin(u * 20.0) * 0.05, -1, 1);
  s.base(fixed, P::StrokeWidth, constant({1e-9}));
  // Turned and stretched unevenly (Angle 0 to 3 rad, Scale (3, 0.5) to (0.5, 3)); and
  // grown from a scale of 0, where playback's stretch is 0 and takes its fallback
  // (the unscaled tolerance), through scales below 2^-500.
  const auto turn = s.group(), from_zero = s.group();
  const auto turned = s.curve(turn, u, sin(u * 20.0) * 0.5, -1, 1);
  s.base(turned, P::StrokeWidth, constant({1e-9}));
  const auto grown = s.curve(from_zero, u, sin(u * 20.0) * 0.5, -1, 1);
  s.base(grown, P::StrokeWidth, constant({1e-9}));
  const auto iv = s.frames(20);
  s.t().root = s.seq({iv, s.frames(3)});
  s.tween(grow, P::Scale, iv, constant({0.02, 0.02, 1}), constant({60, 60, 1}));
  s.tween(turn, P::Angle, iv, constant({0}), constant({3}));
  s.tween(turn, P::Scale, iv, constant({3, 0.5, 1}), constant({0.5, 3, 1}));
  s.tween(from_zero, P::Scale, iv, constant({0, 0, 1}), constant({2, 2, 1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  std::size_t checks = 0;
  for (std::uint32_t n : {wave, parabola, circle, fixed, turned, grown}) {
    const auto counts = realized_inside(t, n, s.frame, 23, checks);
    ASSERT_FALSE(counts.empty());
    if (n != fixed && n != turned && n != parabola)  // a parabola is one cubic at every scale
      EXPECT_LT(counts.front(), counts.back()) << n << ": realized at one scale only";
  }
  EXPECT_GT(checks, 100000u);
  ir::Diagnostics d;
  const auto runs = t.r->footprint(wave, 21 * s.frame, 22 * s.frame, d);
  ASSERT_TRUE(runs) << messages(d);
  EXPECT_GT(runs->size(), 1u);  // runs of chords, not the whole box
  const auto disc = t.r->footprint(circle, 21 * s.frame, 22 * s.frame, d);
  ASSERT_TRUE(disc && disc->size() == 1) << messages(d);
}

TEST(RangeEvaluator, CurveCutsExcludeThePoleFromBothChordsAndTheZeroScaleBound) {
  Package s;
  const auto iv = s.frames(4);
  s.t().root = s.seq({iv, s.frames(1)});
  const E u = s.b.param(0);
  const auto plot = s.curve(0, u, 1.0 / u, 1, -1, {-0.5, 0.5});
  s.tween(plot, P::Scale, iv, constant({0, 0, 1}), constant({1, 1, 1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto fixed = t.r->footprint(plot, 4 * s.frame, 5 * s.frame, d);
  ASSERT_TRUE(fixed && !fixed->empty()) << messages(d);
  bool left = false, right = false, gap = false;
  for (const auto& box : *fixed) {
    left |= box.max[0] < -0.4;
    right |= box.min[0] > 0.4;
    gap |= box.max[0] >= -0.4 && box.min[0] <= 0.4;
  }
  EXPECT_TRUE(left && right);
  EXPECT_FALSE(gap);
  const auto growing = t.r->footprint(plot, 0, 4 * s.frame, d);
  ASSERT_TRUE(growing && !growing->empty()) << messages(d);
  for (const auto& box : *growing) {
    EXPECT_GE(box.min[1], -2.1);
    EXPECT_LE(box.max[1], 2.1);
  }
}

TEST(RangeRefusals, AFunctionCurveWhosePointsMoveIsRefused) {
  // Time or a tracker in x or y: refused by name, at the curve.
  Package s;
  const E u = s.b.param(0);
  const auto y = tracker(s);
  const auto timed = s.curve(0, u, u + s.b.time(), -1, 1);
  const auto tracked = s.curve(0, u, u * read(s, y, C::Property, 0, P::Value), -1, 1);
  s.t().root = s.frames(10);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(timed, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 2)", "reads time"})) << messages(d);
  d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(tracked, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 3)", "a tracker"})) << messages(d);
}

TEST(RangeRefusals, ACurveWherePlaybacksToleranceFallsBackIsRefused) {
  // A nearly flat parabola under Scale (1e70, 1e80): playback's tr * tr overflows,
  // its stretch is infinite, and it draws at the unscaled tolerance (a few chords,
  // each far from the curve in frame units): refused by name. Under (1e70, 1e75) tr
  // stays below 2^510 and the footprint holds playback's chords.
  Package s;
  const E u = s.b.param(0);
  const auto far = s.group(), near = s.group();
  s.base(far, P::Scale, constant({1e70, 1e80, 1}));
  s.base(near, P::Scale, constant({1e70, 1e75, 1}));
  const auto flat = s.curve(far, u, u * u * 1e-75, -1, 1);
  const auto held = s.curve(near, u, u * u * 1e-72, -1, 1);
  s.t().root = s.frames(3);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(flat, 0, f, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 3)", "falls back to the unscaled"}))
      << messages(d);
  // Playback did fall back: a handful of chords for a curve 1e5 frame units deep.
  const EvaluatedScene at0 = t.e->evaluate(0);
  const EvaluatedNode& drawn = at0.nodes[flat];
  ASSERT_TRUE(drawn.geometry.path);
  EXPECT_LT(drawn.geometry.path->points.size(), 2000u);
  std::size_t checks = 0;
  realized_inside(t, held, f, 3, checks);
  EXPECT_GT(checks, 0u);
}

TEST(RangeEvaluator, ASampledExpressionIsBoundFromThePackagesResources) {
  // A sampled table of time on one node's opacity, unrelated to the query, and one on
  // another node's x, in the query's own chain: the evaluator is created, the
  // unrelated query answered, the chain's contained.
  Package s;
  const auto lit = s.path(0, unit_square());
  s.base(lit, P::Opacity, expr({sampled(s, 0, 1, {0, 1, 0.25, 1}, s.b.time()).id}));
  const auto slid = s.path(0, unit_square());
  s.base(slid, P::Translation,
         expr({sampled(s, 0, 0.5, {0, 3, -1, 2, 0.5}, s.b.time()).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto other = s.path(0, unit_square());
  const auto iv = s.frames(30);
  s.t().root = s.seq({iv, s.frames(5)});
  s.tween(other, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  EXPECT_TRUE(t.r->box(other, 0, 10 * s.frame, d)) << messages(d);
  const auto x = t.r->property(slid, P::Translation, 0, 0, 35 * s.frame, d);
  ASSERT_TRUE(x) << messages(d);
  EXPECT_LE(x->lo, -1);
  EXPECT_GE(x->hi, 3);
  Tally tally;
  t.check("sampled expressions", tally, {lit, slid, other});
}

TEST(RangeEvaluator, AReadFreeClipNeedsNoSceneEvaluator) {
  // An unrelated Text without its typeset result: the scene evaluator refuses the
  // package. A's ends are read-free (a tween, one from the current value, a progress
  // clip of its start): answered as points; b's capture needs the scene evaluator and
  // is refused, naming why.
  Package s;
  text(s, 0);
  const auto a = s.path(0, unit_square());
  const auto b = s.path(0, unit_square());
  const auto one = s.frames(5), two = s.frames(5), three = s.frames(5);
  s.t().root = s.seq({one, two, three, s.frames(5)});
  s.tween(a, P::Translation, one, constant({0, 0, 0}), constant({2, 0, 0}));
  s.tween(a, P::Translation, two, from_current(), constant({5, 1, 0}));
  progress(s, a, P::Translation, three, {s.b.param(1) + s.b.param(0) * 0.5, s.b.param(2), s.b.param(3)});
  progress(s, b, P::Translation, three, {captured(s, a, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics none;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, none));
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto held = r->property(a, P::Translation, 0, 16 * f, 20 * f, d);
  ASSERT_TRUE(held) << messages(d);
  EXPECT_TRUE(held->is_point()) << show(*held);
  EXPECT_EQ(held->lo, 5.5);
  const auto mid = r->property(a, P::Translation, 1, 11 * f, 15 * f, d);
  ASSERT_TRUE(mid) << messages(d);
  EXPECT_EQ(mid->lo, 1);
  const auto refused =
      refusal([&](ir::Diagnostics& d) { return bool(r->property(b, P::Translation, 0, 11 * f, 12 * f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"scene evaluator refuses this package", "no typeset result"}))
      << messages(refused);
}

TEST(RangeEvaluator, StepsThatCaptureWhatTheyWriteChainTheirValues) {
  // Three steps on one property, each v := 2 * v + k of the value it captures: 1, then
  // 3, 8, 19. Capturing the base each time gives 3, 4, 5; the hold before the previous
  // step, 3, 4, 9.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({1, 0}));
  const auto s1 = s.elastic(0), s2 = s.elastic(0), s3 = s.elastic(0);
  s.t().root = s.seq({s.frames(5), s1, s.frames(5), s2, s.frames(5), s3, s.frames(5)});
  double k = 1;
  for (std::uint32_t step : {s1, s2, s3}) {
    progress(s, y, P::Value, step, {captured(s, y, C::Property, 0, P::Value) * 2.0 + k, s.b.param(2)});
    k += 1;
  }
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  for (auto [t0, want] :
       {std::pair{2 * f, 1.0}, std::pair{6 * f, 3.0}, std::pair{11 * f, 8.0}, std::pair{16 * f, 19.0}}) {
    const auto v = t.r->property(y, P::Value, 0, t0, t0 + 2 * f, d);
    ASSERT_TRUE(v) << messages(d);
    EXPECT_TRUE(v->is_point()) << show(*v);
    EXPECT_EQ(v->lo, want) << t0;
    EXPECT_EQ(t.e->evaluate(t0).nodes[y][P::Value][0], want) << t0;
  }
  Tally tally;
  t.check("a chain of steps that capture what they write", tally, {y});
}

TEST(RangeEvaluator, AStepCapturesWhatAnOverlappingClipWrites) {
  // An additive tween adds 0 to 10 to y's value (base 1) over frames 0 to 10; a step at
  // 5 sets it to 2 * v + 1 of the value it captures: 1 + 5 = 6, so 13, then 13 plus the
  // tween's part. Capturing the base alone gives 3, the tween's part alone 11.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({1, 0}));
  const auto add = s.frames(10), step = s.elastic(0);
  s.t().root = s.seq({s.par({add, s.seq({s.frames(5), step})}), s.frames(5)});
  s.tween(y, P::Value, add, constant({0, 0}), constant({10, 0}), S::ClipMode::Additive);
  progress(s, y, P::Value, step, {captured(s, y, C::Property, 0, P::Value) * 2.0 + 1.0, s.b.param(2)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const double at6 = t.e->evaluate(6 * f).nodes[y][P::Value][0];
  EXPECT_DOUBLE_EQ(at6, 13 + 6);
  const auto v = t.r->property(y, P::Value, 0, 6 * f, 6 * f + 1, d);
  ASSERT_TRUE(v) << messages(d);
  EXPECT_TRUE(v->contains(at6)) << show(*v);
  EXPECT_LT(v->hi, 19.5) << show(*v);
  EXPECT_GT(v->lo, 18.5) << show(*v);
  const auto after = t.r->property(y, P::Value, 0, 11 * f, 13 * f, d);
  ASSERT_TRUE(after) << messages(d);
  EXPECT_TRUE(after->is_point()) << show(*after);
  EXPECT_EQ(after->lo, 23);
  Tally tally;
  t.check("a step capturing an overlapping clip", tally, {y});
}

TEST(RangeEvaluator, StepsThatCaptureWhatTheyWriteBesideAnUnbakedSpring) {
  // The chain of three steps, with a Spring elsewhere left unbaked: answered alike.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({1, 0}));
  const auto spring = s.path(0, unit_square());
  const auto s1 = s.elastic(0), s2 = s.elastic(0), s3 = s.elastic(0);
  const auto bounce = s.frames(20);
  s.t().root = s.par({bounce, s.seq({s.frames(5), s1, s.frames(5), s2, s.frames(5), s3, s.frames(5)})});
  s.spring(spring, P::Translation, bounce, constant({3, 0, 0}), 40, 6);
  double k = 1;
  for (std::uint32_t step : {s1, s2, s3}) {
    progress(s, y, P::Value, step, {captured(s, y, C::Property, 0, P::Value) * 2.0 + k, s.b.param(2)});
    k += 1;
  }
  auto built = build_unbaked(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  for (auto [t0, want] : {std::pair{6 * f, 3.0}, std::pair{11 * f, 8.0}, std::pair{16 * f, 19.0}}) {
    const auto v = r->property(y, P::Value, 0, t0, t0 + 2 * f, d);
    ASSERT_TRUE(v) << messages(d);
    EXPECT_TRUE(v->is_point()) << show(*v);
    EXPECT_EQ(v->lo, want) << t0;
  }
}

TEST(RangeEvaluator, AGroupWhoseChildFollowsAnUnbakedSpring) {
  // g holds a child on an unbaked Spring. g's own property does not reach the spring
  // (NodeReach goes to parents and read targets): a capture of it is the evaluator's
  // number. g's box covers the child, NaN under the option: a capture of it is
  // refused, once, with the chain; so is g's footprint and box (the spring itself).
  Package s;
  const auto g = s.group();
  s.base(g, P::Translation, constant({0.5, 0, 0}));
  const auto kid = s.path(g, unit_square());
  const auto by_value = s.path(0, unit_square()), by_box = s.path(0, unit_square());
  const auto bounce = s.frames(10), later = s.frames(5);
  s.t().root = s.seq({bounce, later, s.frames(5)});
  s.spring(kid, P::Translation, bounce, constant({3, 0, 0}), 40, 6);
  s.tween(g, P::Translation, bounce, constant({0.5, 0, 0}), constant({1.5, 0, 0}));
  progress(s, by_value, P::Translation, later,
           {captured(s, g, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  progress(s, by_box, P::Translation, later,
           {captured(s, g, C::PointsBox, 3) + s.b.param(0), s.b.param(2), s.b.param(3)});
  auto built = build_unbaked(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto v = r->property(by_value, P::Translation, 0, 10 * f, 15 * f, d);
  ASSERT_TRUE(v) << messages(d);
  EXPECT_EQ(v->lo, 1.5);  // the capture, at progress 0
  EXPECT_FALSE(v->may_be_nan);
  EXPECT_GE(v->hi, 2.4);
  auto refused =
      refusal([&](ir::Diagnostics& d) { return bool(r->property(by_box, P::Translation, 0, 10 * f, 11 * f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Spring", "reached through"}))
      << messages(refused);
  EXPECT_EQ(refused.items().size(), 1u) << messages(refused);
  refused = refusal([&](ir::Diagnostics& d) { return bool(r->footprint(g, 0, f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Spring"})) << messages(refused);
}

TEST(RangeEvaluator, ATrimmedPathThatReachesAnUnbakedSpringIsNeverReadAsANumber) {
  // a's trim is held; its opacity reads an unbaked spring's x, so under the option the
  // evaluator holds every value of a NaN, its trimmed points included: a's box, which
  // takes those points, is refused by bakes_available, once, with the chain; b, trimmed
  // alike and reaching nothing, is answered.
  Package s;
  const auto spring = s.path(0, unit_square());
  const auto a = s.path(0, every_verb()), b = s.path(0, every_verb());
  for (auto n : {a, b}) s.base(n, P::TrimEnd, constant({0.5}));
  s.base(a, P::Opacity, expr({(read(s, spring, C::Property, 0) * 0.0 + 1.0).id}));
  const auto bounce = s.frames(10);
  s.t().root = s.seq({bounce, s.frames(5)});
  s.spring(spring, P::Translation, bounce, constant({3, 0, 0}), 40, 6);
  auto built = build_unbaked(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame;
  const auto refused = refusal([&](ir::Diagnostics& d) { return bool(r->box(a, 0, f, d)); });
  EXPECT_TRUE(says(refused, "BAKE_INPUT_UNAVAILABLE", {"Path (node 2)", "Path (node 1)", "not baked yet"}))
      << messages(refused);
  EXPECT_EQ(refused.items().size(), 1u) << messages(refused);
  ir::Diagnostics d;
  const auto bb = r->box(b, 0, f, d);
  ASSERT_TRUE(bb) << messages(d);
  for (const Interval& c : bb->components) EXPECT_TRUE(std::isfinite(c.lo) && std::isfinite(c.hi) && !c.may_be_nan);
}

TEST(RangeRefusals, AFunctionCurveOffScreenIsRefusedBeforeItsChords) {
  // On a card (PlanarInWorld) playback's stretch takes w2 and w6 too: the footprint
  // refuses it as non-Screen content before any chord is bounded.
  Package s;
  const E u = s.b.param(0);
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  const auto c = s.curve(card, u, u * u, -1, 1);
  s.camera();
  s.t().root = s.frames(5);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const auto d = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(c, 0, s.frame, d)); });
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"ParametricCurve (node 2)", "PlanarInWorld"})) << messages(d);
}

TEST(RangeEvaluator, AReadFreeEndThatIsAZeroIsTheEvaluatorsBitForBit) {
  // A zero-length ExprClip's end, min(local, -local) with local 0, -local and 0 * local:
  // zeros an interval point would give with either sign. The held ends, computed
  // without the scene evaluator, are clip_memo's bit for bit (std::bit_cast), and so
  // are a tween's.
  Package s;
  const auto a = s.path(0, unit_square()), b = s.path(0, unit_square());
  const auto step = s.elastic(0), other = s.elastic(0);
  s.t().root = s.seq({s.frames(3), step, s.frames(3), other, s.frames(3)});
  {
    S::ExprClipT ec;
    ec.value = std::make_unique<S::ExprRefT>();
    const E l = s.b.param(0);
    for (const E& e : {min(l, -l), -l, l * 0.0}) ec.value->outputs.push_back(e.id);
    S::ClipContentUnion u;
    u.Set(std::move(ec));
    s.clip(a, P::Translation, step, std::move(u), S::ClipMode::Absolute);
  }
  s.tween(b, P::Translation, other, constant({1, 2, 3}), constant({4, 5, 6}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
  std::size_t compared = 0;
  for (std::uint32_t k = 0; k < 2; ++k) {
    ir::Diagnostics dm, dr;
    const auto memo = t.e->clip_memo(Memo{Memo::Kind::End, k, 0}, dm);
    ASSERT_TRUE(memo) << messages(dm);
    const auto held = RangeProbe::held_end(*t.r, k, 0, dr);
    ASSERT_TRUE(held) << messages(dr);
    ASSERT_EQ(held->size(), memo->values.size());
    for (std::size_t j = 0; j < held->size(); ++j, ++compared)
      EXPECT_EQ(bits((*held)[j]), bits(memo->values[j])) << "track " << k << " component " << j;
  }
  EXPECT_EQ(compared, 6u);
  EXPECT_EQ(t.r->work().own_ends, 2u);  // both by the shortcut
  // Playback's -local is -0: the case is exercised.
  ir::Diagnostics dm;
  EXPECT_TRUE(std::signbit(t.e->clip_memo(Memo{Memo::Kind::End, 0, 0}, dm)->values[1]));
}

TEST(RangeEvaluator, AFunctionCurveAtPlaybacksToleranceFloor) {
  // A frame 2^-990 high: playback's local tolerance, 2^-1006 at unit scale, is below
  // 2^-1000, so it samples at the floor 2^-1000 (frame units here). A flat curve's
  // box reaches past it by both tolerances: this file's chords' (2^-1000, its own
  // floor) and playback's (2^-1000 at stretch 1), each times a stretch of at least 1.
  Package s;
  const double h = 0x1p-990;
  s.pkg->composition->frame_size = std::make_unique<S::Vec2>(h * 16 / 9, h);
  const E u = s.b.param(0);
  const auto flat = s.curve(0, u * h, u * 0.0, -1, 1);
  s.base(flat, P::StrokeWidth, constant({0}));  // filled, unstroked: inflated by the slack alone
  s.base(flat, P::FillOpacity, constant({1}));
  const auto wave = s.curve(0, u * h, sin(u * 20.0) * (h / 2), -1, 1);
  s.t().root = s.frames(3);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto fp = t.r->footprint(flat, 0, s.frame, d);
  ASSERT_TRUE(fp && !fp->empty()) << messages(d);
  for (const FootprintBox& b : *fp) {
    EXPECT_GE(b.max[1], 0x1p-999) << b.max[1];
    EXPECT_LE(b.min[1], -0x1p-999) << b.min[1];
  }
  std::size_t checks = 0;
  realized_inside(t, wave, s.frame, 3, checks);
  EXPECT_GT(checks, 0u);
}

TEST(RangeEvaluator, EqualStepsAtOneInstantAreOneWrite) {
  // Two zero-length tweens on y at frame 5 that write the same constant are one write
  // (equal_steps.h), not a tie: the hold after them, a live read of it and a capture
  // of it in the state with the steps applied are answered, and lie around the
  // evaluator's values at every instant (the differential test, none refused).
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({2, 0}));
  const auto n = s.path(0, unit_square()), c = s.path(0, unit_square());
  const auto z1 = s.elastic(0), z2 = s.elastic(0), take = s.frames(5);
  s.t().root = s.seq({s.frames(5), s.par({z1, z2}), take, s.frames(5)});
  s.tween(y, P::Value, z1, constant({7, 0}), constant({7, 0}));
  s.tween(y, P::Value, z2, constant({7, 0}), constant({7, 0}));
  s.base(n, P::Translation, expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
  progress(s, c, P::Translation, take,
           {captured(s, y, C::Property, 0, P::Value) + s.b.param(0), s.b.param(2), s.b.param(3)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto held = t.r->property(y, P::Value, 0, 6 * f, 7 * f, d);
  ASSERT_TRUE(held) << messages(d);
  EXPECT_TRUE(held->is_point());
  EXPECT_EQ(held->lo, 7);
  const auto taken = t.r->property(c, P::Translation, 0, 5 * f, 6 * f, d);
  ASSERT_TRUE(taken) << messages(d);
  EXPECT_EQ(taken->lo, 7);  // the capture, at progress 0
  Tally tally;
  t.check("equal steps", tally, {y, n, c});
  EXPECT_EQ(tally.refused, 0u);
}

TEST(RangeEvaluator, ANaNBeforeAStepIsAJump) {
  // a's opacity is NaN (sqrt(-1), evaluated once) until a step to 1 at frame 10. Over a
  // range across the step the enclosure holds both, and the value may jump: NaN to a
  // number is a change, though the numbers alone ([1, 1]) are one point. Its footprint
  // carries the jump. On one side alone no jump; NaN beside NaN is one value too.
  Package s;
  const auto a = s.path(0, unit_square());
  s.base(a, P::Opacity, expr({sqrt(s.b.constant(-1)).id}));
  const auto b = s.path(0, unit_square());
  s.base(b, P::Opacity, expr({sqrt(s.b.constant(-1)).id}));
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(10), step, s.frames(10)});
  s.tween(a, P::Opacity, step, constant({1}), constant({1}));
  s.tween(b, P::Opacity, step, constant({0}), constant({0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto across = t.r->property(a, P::Opacity, 0, 5 * f, 15 * f, d);
  ASSERT_TRUE(across) << messages(d);
  EXPECT_TRUE(across->may_be_nan);
  EXPECT_TRUE(across->may_jump);
  const auto drawn = t.r->footprint(a, 5 * f, 15 * f, d);
  ASSERT_TRUE(drawn) << messages(d);
  ASSERT_FALSE(drawn->empty());
  for (const FootprintBox& x : *drawn) EXPECT_TRUE(x.may_jump);
  const auto before = t.r->property(a, P::Opacity, 0, 0, 10 * f, d), after = t.r->property(a, P::Opacity, 0, 10 * f, 15 * f, d);
  ASSERT_TRUE(before && after) << messages(d);
  EXPECT_FALSE(before->may_jump);
  EXPECT_FALSE(after->may_jump);
  // b steps to 0: NaN beside 0, a jump as well.
  const auto zero = t.r->property(b, P::Opacity, 0, 5 * f, 15 * f, d);
  ASSERT_TRUE(zero) << messages(d);
  EXPECT_TRUE(zero->may_jump);
  Tally tally;
  t.check("NaN before a step", tally, {a, b});
}

TEST(RangeEvaluator, ConstantTurnsAreTheEvaluatorsMatrix) {
  // A node turned by a constant angle: its box is a point, the evaluator's own, for
  // angles small and large; and a trim that reads such a node's world is constant, so
  // the trimmed box is answered (not refused as varying).
  Package s;
  std::vector<std::uint32_t> turned;
  for (double angle : {0.5, 1.0, 2.0, 3.0, -2.5, 100.0, 1e6, 1e-300, std::numbers::pi / 3})
    turned.push_back(s.path(0, unit_square())), s.base(turned.back(), P::Angle, constant({angle}));
  // A line from (0, 0) to (1, 0) turned by 0.247 rad and nothing else: its box's max y is
  // the turn's sine itself, where a fused sincos (macOS) rounds one ulp above std::sin.
  {
    using V = S::PathVerb;
    turned.push_back(s.path(0, path_data({V::MoveTo, V::LineTo}, {0, 0, 1, 0})));
    s.base(turned.back(), P::Angle, constant({0.247}));
  }
  const auto cut = s.path(0, every_verb());
  s.base(cut, P::TrimEnd, expr({(read(s, turned[1], C::World, 0) * 0.5).id}));
  s.t().root = s.frames(10);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  Oracle o(*t.built, *t.e);
  const auto truth_at = [&](std::uint32_t n) { return o.box(o.at(0), n); };
  ir::Diagnostics d;
  for (const std::uint32_t n : turned) {
    const auto bx = t.r->box(n, 0, 10 * f, d);
    ASSERT_TRUE(bx) << messages(d);
    const auto truth = truth_at(n);
    for (std::size_t k = 0; k < 6; ++k) {
      EXPECT_TRUE(bx->components[k].is_point()) << n << " " << k;
      EXPECT_EQ(bx->components[k].lo, truth[k]) << n << " " << k;
    }
  }
  {
    const auto line = t.r->box(turned.back(), 0, 10 * f, d);
    ASSERT_TRUE(line) << messages(d);
    EXPECT_EQ(line->components[4].hi, t.e->evaluate(0).nodes[turned.back()].world[1]);  // max y: the sine
  }
  const auto trimmed = t.r->box(cut, 0, 10 * f, d);
  ASSERT_TRUE(trimmed) << messages(d);
  const auto truth = truth_at(cut);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_EQ(trimmed->components[k].lo, truth[k]) << k;
  Tally tally;
  t.check("constant turns", tally, {turned.begin(), turned.end()});
}

TEST(RangeEvaluator, TrimmedBoxesAtManyStartsHoldOneFrame) {
  // A trimmed path's points come from the evaluator's frame at the range's start: asked
  // at 40 starts, the answers are the evaluator's, and at most one whole frame is held.
  Package s;
  std::vector<std::uint32_t> cut;
  const auto iv = s.frames(40);
  s.t().root = iv;
  for (int k = 0; k < 4; ++k) {
    cut.push_back(s.path(0, every_verb()));
    s.base(cut.back(), P::TrimEnd, constant({0.25 + 0.125 * k}));
    s.tween(cut.back(), P::Translation, iv, constant({0, 0, 0}), constant({double(k), 1, 0}));
  }
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  Oracle o(*t.built, *t.e);
  ir::Diagnostics d;
  for (std::int64_t k = 0; k < 40; ++k)
    for (const std::uint32_t n : cut) {
      const auto bx = t.r->box(n, k * f, k * f + 1, d);
      ASSERT_TRUE(bx) << messages(d);
      const auto truth = o.box(o.at(k * f), n);
      for (std::size_t j = 0; j < 6; ++j) EXPECT_TRUE(bx->components[j].contains(truth[j])) << n << " " << k;
    }
  EXPECT_LE(t.r->work().frames_held, 1u);
}

TEST(RangeEvaluator, CuttingARangeCostsWhatItHolds) {
  // 400 one-frame steps of Visible on a node under a group: presence over the whole
  // range cuts it at each step once; each piece's property looks only at the steps
  // inside it (none), not at the track's whole length again.
  Package s;
  const auto g = s.group();
  const auto a = s.path(g, unit_square());
  constexpr int kSteps = 400;
  std::vector<std::uint32_t> ivs;
  for (int k = 0; k < kSteps; ++k) ivs.push_back(s.frames(1));
  s.t().root = s.seq(ivs);
  for (int k = 0; k < kSteps; ++k) s.tween(a, P::Visible, ivs[std::size_t(k)], constant({double(k % 2)}), constant({double(k % 2)}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const std::uint64_t before = t.r->work().boundaries;
  const auto pr = t.r->visible(a, 0, kSteps * f, d);
  ASSERT_TRUE(pr) << messages(d);
  EXPECT_TRUE(pr->may);
  EXPECT_FALSE(pr->always);
  EXPECT_LE(t.r->work().boundaries - before, std::uint64_t(2 * kSteps));
}

TEST(RangeEvaluator, AMorphsStyleIsTheBakesList) {
  // The properties this file refuses on a Morph as its style are exactly those the
  // evaluator takes from the bake (morph_bake.h morph_style, on a baked morph).
  Package s;
  const auto a = s.path(0, unit_square()), z = s.path(0, every_verb());
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(5)});
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const S::Node& node = *built->container->package()->composition()->nodes()->Get(m);
  MorphPrep prep;
  ir::Diagnostics d;
  ASSERT_TRUE(prepare_morph(*built->container, m, *node.kind_as_Path2D()->source_as_Morph(), prep, "Morph", d))
      << messages(d);
  ASSERT_TRUE(prep.data);
  std::size_t styles = 0;
  for (const PropertyInfo& info : properties()) {
    std::array<double, 4> out{};
    const bool bake = morph_style(prep, info.id, 0.5, out);
    ir::Diagnostics q;
    (void)r->property(m, info.id, 0, 0, s.frame, q);
    EXPECT_EQ(bake, says(q, "BAKE_INPUT_UNAVAILABLE", {"is a Morph's style"})) << info.name << "\n" << messages(q);
    styles += bake;
  }
  EXPECT_GT(styles, 0u);
}

TEST(RangeEvaluator, ALongChainOfClipsCostsWhatItReaches) {
  // 300 clips, each from the value the one before ends at: the values a clip takes
  // once are computed once each, and a warm query takes each held end from its cache.
  Package s;
  const auto a = s.path(0, unit_square());
  constexpr std::uint32_t kClips = 300;
  std::vector<std::uint32_t> ivs;
  for (std::uint32_t k = 0; k < kClips; ++k) ivs.push_back(s.frames(1));
  ivs.push_back(s.frames(5));
  s.t().root = s.seq(ivs);
  for (std::uint32_t k = 0; k < kClips; ++k)
    s.tween(a, P::Translation, ivs[k], from_current(), constant({double(k + 1), 0, 0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto r = ranges(*built);
  ASSERT_TRUE(r);
  const std::int64_t f = s.frame, end = std::int64_t(kClips) * f;
  ir::Diagnostics d;
  const auto cold = r->property(a, P::Translation, 0, 0, end + f, d);
  ASSERT_TRUE(cold) << messages(d);
  EXPECT_EQ(cold->hi, double(kClips));
  const std::uint64_t first = r->work().memo_calls;
  EXPECT_LE(first, 6u * kClips);
  // Warm: every clip's piece again, over ranges not asked before.
  for (std::uint32_t k = 0; k < kClips; ++k) ASSERT_TRUE(r->property(a, P::Translation, 0, k * f + 1, (k + 1) * f, d));
  ASSERT_TRUE(r->property(a, P::Translation, 0, end + 1, end + f, d));
  EXPECT_LE(r->work().memo_calls - first, 6u * kClips);
  // And a trial over the chain walks it once.
  const std::uint64_t before = r->work().memo_calls;
  const std::array<Interval, 2> trial = {Interval::point(1), Interval::point(0)};
  ASSERT_TRUE(r->box(a, end, end + f, d, &trial)) << messages(d);
  EXPECT_LE(r->work().memo_calls - before, 6u * kClips);
}

// ------------------------------------------------------------------ presence

TEST(RangeEvaluator, APaintRankIsEnclosedConstantAndTracked) {
  // PaintRank (the SDK's place among siblings of equal z_index) is a scalar like ZIndex:
  // a constant rank, a rank that steps at frame 10 and tweens over frames 20 to 30, and
  // reads of the tracked one, live and captured at a clip's start, are enclosed at every
  // range and instant the differential check asks, and over a range the enclosure holds the
  // evaluator's values.
  Package s;
  const auto fixed = s.path(0, unit_square());
  s.base(fixed, P::PaintRank, constant({3}));
  const auto ranked = s.path(0, unit_square());
  const auto step = s.elastic(0), tw = s.frames(10), pc = s.frames(10);
  s.t().root = s.seq({s.frames(10), step, s.frames(10), s.par({tw, pc}), s.frames(5)});
  s.tween(ranked, P::PaintRank, step, constant({2}), constant({2}));
  s.tween(ranked, P::PaintRank, tw, constant({2}), constant({-4}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation,
         expr({read(s, ranked, C::Property, 0, P::PaintRank).id, read(s, fixed, C::Property, 0, P::PaintRank).id,
               s.b.constant(0).id}));
  const auto capturer = s.path(0, unit_square());
  progress(s, capturer, P::Translation, pc,
           {captured(s, ranked, C::Property, 0, P::PaintRank) + s.b.param(0), s.b.constant(0), s.b.constant(0)});
  Subject t(s);
  ASSERT_TRUE(t.ok());
  Tally tally;
  t.check("a paint rank, constant and tracked, and reads of it", tally, {0, fixed, ranked, reader, capturer});
  ir::Diagnostics d;
  const std::int64_t f = s.frame;
  const auto c = t.r->property(fixed, P::PaintRank, 0, 0, 40 * f, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_TRUE(c->is_point());
  EXPECT_EQ(c->lo, 3);
  for (auto [t0, t1] : {std::pair{0 * f, 10 * f}, std::pair{10 * f, 20 * f}, std::pair{5 * f, 25 * f}}) {
    const auto v = t.r->property(ranked, P::PaintRank, 0, t0, t1, d);
    ASSERT_TRUE(v) << messages(d);
    for (std::int64_t at = t0; at < t1; at += f / 4)
      EXPECT_TRUE(v->contains(t.e->evaluate(at).nodes[ranked][P::PaintRank][0])) << at;
  }
  const auto held = t.r->property(ranked, P::PaintRank, 0, 10 * f, 20 * f, d);
  ASSERT_TRUE(held) << messages(d);
  EXPECT_TRUE(held->is_point());
  EXPECT_EQ(held->lo, 2);
}

TEST(RangeEvaluator, PresenceFollowsVisibleAndTheAncestors) {
  Package s;
  const auto g = s.group();
  const auto a = s.path(g, unit_square());
  const auto hide = s.elastic(0), show = s.elastic(0);
  s.t().root = s.seq({s.frames(10), hide, s.frames(10), show, s.frames(10)});
  s.tween(g, P::Visible, hide, constant({0}), constant({0}));
  s.tween(g, P::Visible, show, constant({1}), constant({1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  auto at = [&](std::int64_t t0, std::int64_t t1) {
    auto p = t.r->visible(a, t0, t1, d);
    EXPECT_TRUE(p) << messages(d);
    return p ? std::pair{p->may, p->always} : std::pair{false, false};
  };
  EXPECT_EQ(at(0, 10 * f), (std::pair{true, true}));
  EXPECT_EQ(at(10 * f, 20 * f), (std::pair{false, false}));
  EXPECT_EQ(at(9 * f, 11 * f), (std::pair{true, false}));
  EXPECT_EQ(at(20 * f, 30 * f), (std::pair{true, true}));
}

/// A node drawn beside another is hidden where that one's parent is: it is claimed always shown only while its order
/// picks none, and never shown only by its own Visible and its parents'.
TEST(RangeEvaluator, PresenceIsNotClaimedWhereAnOrderMayHide) {
  Package s;
  const auto other = s.group();
  const auto named = s.path(other, unit_square());
  const auto a = s.path(0, unit_square());
  s.pkg->composition->nodes[a]->order_by.emplace_back(named, S::OrderSide::InFront);
  const auto beside = s.fixed(0), back = s.fixed(0);
  s.t().root = s.seq({s.frames(10), beside, s.frames(10), back, s.frames(10)});
  s.base(other, P::Visible, constant({0}));
  s.tween(a, P::Order, beside, constant({1}), constant({1}));
  s.tween(a, P::Order, back, constant({0}), constant({0}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  auto at = [&](std::int64_t t0, std::int64_t t1) {
    auto p = t.r->visible(a, t0, t1, d);
    EXPECT_TRUE(p) << messages(d);
    return p ? std::pair{p->may, p->always} : std::pair{false, false};
  };
  EXPECT_EQ(at(0, 10 * f), (std::pair{true, true}));
  EXPECT_FALSE(at(10 * f, 20 * f).second);
  EXPECT_FALSE(at(5 * f, 15 * f).second);
  EXPECT_EQ(at(20 * f, 30 * f), (std::pair{true, true}));
  for (std::int64_t k = 0; k < 30; ++k)
    EXPECT_EQ(t.e->evaluate(k * f).nodes[a].visible, k < 10 || k >= 20) << k;
}

TEST(RangeEvaluator, PresenceCarriesAVisibleThatMayBeNaN) {
  // Visible = sqrt(time - 0.1): NaN before a tenth of a second (shown: NaN is not 0),
  // a number after. Presence says which.
  Package s;
  const auto a = s.path(0, unit_square());
  s.base(a, P::Visible, expr({sqrt(s.b.time() - 0.1).id}));
  s.t().root = s.frames(20);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto early = t.r->visible(a, 0, f, d), late = t.r->visible(a, 10 * f, 11 * f, d);
  ASSERT_TRUE(early && late) << messages(d);
  EXPECT_TRUE(early->may_be_nan);
  EXPECT_TRUE(early->may);
  EXPECT_FALSE(late->may_be_nan);
  Tally tally;
  t.check("a Visible that may be NaN", tally, {0, a});
}

/// An equation of `items` squares (hand_glyphs.h, item k the source byte [k, k + 1)) whose Glyph
/// children are declared here: glyphs[g] = {its own item, its alternates' items}, every item
/// named once over them.
HandEquation choosing_glyphs(Package& s, std::uint32_t items, const std::vector<std::vector<std::uint32_t>>& glyphs) {
  std::vector<std::vector<std::uint8_t>> outlines(items, unit_square());
  std::vector<std::array<double, 6>> placements;
  for (std::uint32_t k = 0; k < items; ++k) placements.push_back({0.5, 0, 0, 0.5, 2.0 * k, 0});
  HandEquation eq = hand_equation(s, std::move(outlines), std::move(placements), false);
  for (const auto& g : glyphs) {
    S::GlyphT glyph;
    glyph.source_start = g[0];
    glyph.source_end = g[0] + 1;
    for (std::size_t a = 1; a < g.size(); ++a) glyph.alternates.emplace_back(g[a], g[a] + 1, 0, 0xFFFFFFFFu);
    S::NodeKindUnion u;
    u.Set(std::move(glyph));
    const auto n = s.add(std::move(u), eq.node, "Glyph");
    s.pkg->composition->nodes[n]->key = "g" + std::to_string(g[0]);
    eq.glyphs.push_back(n);
  }
  return eq;
}

/// Validation refuses a Choice by name until the evaluator draws it (C3 V1, AD9), so these
/// write it after validation, as the package of that later landing holds it: a constant base
/// (Choice has the largest id, so it is appended in order) or a tween over `interval`.
void choice_base(ir::PackageBuild& pb, std::uint32_t node, double v) {
  auto p = std::make_unique<S::PropertyT>();
  p->id = P::Choice;
  p->value = constant({v});
  pb.object().composition->nodes[node]->properties.push_back(std::move(p));
}
void choice_tween(ir::PackageBuild& pb, std::uint32_t node, std::uint32_t interval, double from, double to) {
  auto tr = std::make_unique<S::TrackT>();
  tr->node = node;
  tr->property = P::Choice;
  auto c = std::make_unique<S::ClipT>();
  c->interval = interval;
  c->mode = S::ClipMode::Absolute;
  S::TweenT tw;
  tw.from = constant({from});
  tw.to = constant({to});
  tw.rate = 0xFFFFFFFFu;
  c->content.Set(std::move(tw));
  tr->clips.push_back(std::move(c));
  pb.object().composition->tracks.push_back(std::move(tr));
}

TEST(RangeEvaluator, AGlyphsChoiceIsAScalarAndItsPresenceNeedsAValidChoice) {
  // Choice (C3 AD9) is read as any scalar: a tween from 0 to 1 over the first ten frames, then
  // held. A Glyph draws nothing at the empty choice (a value that is not an integer in [0, its
  // alternates]), so presence claims `always` only where its Choice is one such integer over
  // the whole range: not while the tween passes non-integers; held at 1 it is. A constant 1 on
  // a glyph with an alternate, and a glyph with no Choice (its base 0), are always present;
  // `may` stays as their Visible says. A Glyph's footprint is refused, as before (its points
  // are its typeset item's, not enclosed yet).
  Package s;
  const auto iv = s.frames(10), held = s.frames(10);
  s.t().root = s.seq({iv, held});
  HandEquation eq = choosing_glyphs(s, 5, {{0, 1}, {2, 3}, {4}});
  const std::uint32_t moving = eq.glyphs[0], fixed = eq.glyphs[1], plain = eq.glyphs[2];
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) {
    eq.typeset(pb);
    choice_tween(pb, moving, iv, 0, 1);
    choice_base(pb, fixed, 1);
  });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  auto r = RangeEvaluator::create(*built->container, d);
  ASSERT_TRUE(r) << messages(d);
  const std::int64_t f = s.frame;
  // The scalar.
  const auto during = r->property(moving, P::Choice, 0, 2 * f, 3 * f, d);
  const auto after = r->property(moving, P::Choice, 0, 12 * f, 13 * f, d);
  ASSERT_TRUE(during && after) << messages(d);
  EXPECT_FALSE(during->is_point());
  EXPECT_TRUE(during->lo >= 0 && during->hi <= 1);
  EXPECT_TRUE(after->is_point());
  EXPECT_EQ(after->lo, 1);
  // Presence.
  const auto mid = r->visible(moving, 2 * f, 3 * f, d), end = r->visible(moving, 12 * f, 13 * f, d);
  const auto one = r->visible(fixed, 0, 20 * f, d), zero = r->visible(plain, 0, 20 * f, d);
  ASSERT_TRUE(mid && end && one && zero) << messages(d);
  EXPECT_TRUE(mid->may);
  EXPECT_FALSE(mid->always) << "a Choice passing non-integers may be the empty choice";
  EXPECT_TRUE(mid->may_jump);
  EXPECT_TRUE(end->may && end->always);
  EXPECT_TRUE(one->may && one->always);
  EXPECT_TRUE(zero->may && zero->always) << "no Choice: its base 0, its own item";
  EXPECT_FALSE(r->footprint(moving, 0, f, d));
  EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"Glyph"})) << messages(d);
}

TEST(RangeEvaluator, AGlyphWhoseChoiceSelectsNoItemIsNeverAlwaysPresent) {
  // A Choice held at 2 on a glyph with one alternate (choices 0 and 1), and one held at 0.5:
  // neither selects an item, so neither is `always` present; `may` follows its Visible.
  for (const double v : {2.0, 0.5}) {
    Package s;
    const auto all = s.frames(10);
    s.t().root = all;
    HandEquation eq = choosing_glyphs(s, 3, {{0, 1}, {2}});
    auto built = build_typeset(s, [&](ir::PackageBuild& pb) {
      eq.typeset(pb);
      choice_tween(pb, eq.glyphs[0], all, v, v);
    });
    ASSERT_TRUE(built) << v;
    ir::Diagnostics d;
    auto r = RangeEvaluator::create(*built->container, d);
    ASSERT_TRUE(r) << messages(d);
    const auto p = r->visible(eq.glyphs[0], 0, s.frame, d);
    ASSERT_TRUE(p) << messages(d);
    EXPECT_TRUE(p->may) << v;
    EXPECT_FALSE(p->always) << v;
  }
}

TEST(RangeEvaluator, AParentHidingWhereItsChildShowsIsNeverPresent) {
  // At frame 10 the group hides and its child shows: over any range around it the
  // child is never visible (before, it is hidden; after, its parent is).
  Package s;
  const auto g = s.group();
  const auto a = s.path(g, unit_square());
  s.base(a, P::Visible, constant({0}));
  const auto swap = s.elastic(0);
  s.t().root = s.seq({s.frames(10), swap, s.frames(10)});
  s.tween(g, P::Visible, swap, constant({0}), constant({0}));
  s.tween(a, P::Visible, swap, constant({1}), constant({1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  for (auto [t0, t1] : {std::pair{5 * f, 15 * f}, std::pair{10 * f - 1, 10 * f + 1}, std::pair{0 * f, 20 * f}}) {
    ir::Diagnostics d;
    const auto p = t.r->visible(a, t0, t1, d);
    ASSERT_TRUE(p) << messages(d);
    EXPECT_FALSE(p->may) << t0 << ", " << t1;
    EXPECT_FALSE(p->always);
  }
  ir::Diagnostics d;
  const auto parent = t.r->visible(g, 5 * f, 15 * f, d);
  ASSERT_TRUE(parent);
  EXPECT_TRUE(parent->may && !parent->always && parent->may_jump);
  EXPECT_FALSE(parent->may_be_nan);
  Tally tally;
  t.check("complementary steps", tally, {0, g, a});
}

TEST(RangeEvaluator, ATravelIsOneMoreLayoutRow) {
  // sq: a pose at 0 and one at 4, where a step of its translation also lands and a
  // travel (rate p^2) starts from that pose's origin; a second travel takes it over at
  // 8 (before the first's end, 12), from the origin in force there, linear to the
  // scene's last frame. A child rides on it, one node reads its world x, another its
  // child's anchor box. Contained over every span, and the origin over a travel's
  // frames is the formula's, not a pose's.
  Package s;
  const auto g = s.group();
  const auto sq = s.path(g, unit_square());
  const auto child = s.path(sq, unit_square());
  s.base(child, P::Translation, constant({0, 1.5, 0}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(s, sq, C::World, 12).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto boxer = s.path(0, unit_square());
  s.base(boxer, P::Translation, expr({read(s, child, C::AnchorBox, 3).id, s.b.constant(-1).id, s.b.constant(0).id}));
  const E p = s.b.param(0);
  const std::uint32_t squared = (p * p).id;
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(4), step, s.frames(10)});
  s.tween(sq, P::Translation, step, constant({0, 0.25, 0}), constant({0, 0.25, 0}));
  const double at8 = 1 + 2 * 0.25, at8y = 0.5 * 0.25;  // the first travel at frame 8
  Subject t(s, travels({{sq, 4, 12, 8, 1, 0, 3, 0.5, squared}, {sq, 8, 14, 14, at8, at8y, 4, 1}},
                       poses({{sq, 0, 0, 0}, {sq, 4, 1, 0}})));
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  // Over frame 6 the first travel: x in 1 + 2 * [1/4, 3/8]^2.
  const auto x6 = t.r->property(reader, P::Translation, 0, 6 * f, 7 * f, d);
  ASSERT_TRUE(x6) << messages(d);
  EXPECT_LE(x6->lo, 1 + 2 * 0.0625);
  EXPECT_GT(x6->lo, 1.1);
  EXPECT_GE(x6->hi, 1 + 2 * 0.140625);
  EXPECT_LT(x6->hi, 1.3);
  // Over the second travel's last frame: x in at8 + (4 - at8) * [5/6, 1].
  const auto x13 = t.r->property(reader, P::Translation, 0, 13 * f, 14 * f, d);
  ASSERT_TRUE(x13) << messages(d);
  EXPECT_LE(x13->lo, at8 + (4 - at8) * 5 / 6);
  EXPECT_GT(x13->lo, 3.5);
  EXPECT_GE(x13->hi, 4 - 1e-12);
  Tally tally;
  t.check("travels", tally, {sq, child, reader, boxer});
  EXPECT_GT(tally.instants, 0u);
}

// ------------------------------------------------------------------ the view group's stroke

// A stroked square of half-size 0.5 under the 2D camera's view group (package.fbs
// Composition.view_group), the group set by `camera`; its footprint asked over the first frame.
struct ViewStroke {
  ir::Diagnostics d;
  std::optional<std::vector<FootprintBox>> feet;
  std::optional<SweptBox> box;
};
using GroupSetup = std::function<void(Package&, std::uint32_t g, std::uint32_t span)>;
ViewStroke view_stroke(const GroupSetup& camera, double width = 0.04, bool view = true, std::uint32_t* depth = nullptr,
                       bool validated = true) {
  Package s;
  const std::uint32_t span = s.frames(10);
  s.t().root = span;
  std::uint32_t parent = 0;
  if (depth)
    for (std::uint32_t k = 0; k < *depth; ++k) parent = s.group(parent);
  const std::uint32_t g = s.group(parent);
  s.pkg->composition->nodes[g]->key = "view";
  if (view) s.pkg->composition->view_group = g;
  camera(s, g, span);
  const std::uint32_t shape = s.path(g, unit_square());
  s.base(shape, P::Scale, constant({0.5, 0.5, 1}));
  s.base(shape, P::StrokeWidth, constant({width}));
  ViewStroke out;
  auto b = build_unbaked(s, {}, true, validated);
  if (!b) return out;
  auto r = ranges(*b);
  if (!r) return out;
  out.feet = r->footprint(shape, 0, s.frame, out.d);
  ir::Diagnostics bd;
  out.box = r->box(shape, 0, s.frame, bd);
  EXPECT_TRUE(out.box) << messages(bd);
  return out;
}

E self_scale_x(Package& s, std::uint32_t g, bool captured_read = false, std::uint32_t component = 0) {
  return read(s, g, C::Property, component, P::Scale, captured_read);
}

// The group's StrokeScale is its magnification by the package's structure, never by values
// (range.cpp view_group_stroke_problem): each accepted form answers the footprint, in the group's
// units the square's points widened by half its StrokeWidth; each refused one names the group,
// the condition and the remedy.
TEST(RangeViewGroup, TheGroupsStrokeScaleIsCheckedByStructure) {
  struct Case {
    const char* name;
    GroupSetup camera;
    const char* refused;  // a part of the refusal; null: accepted
    // Validation refuses the group's Rotation other than the identity first (check_view_group:
    // the camera turns by Angle); the stage's about-z test is its own copy, and laxer (it admits
    // a turn about z written as a Rotation), asked here of a build no validation has read.
    bool unvalidated = false;
  };
  const auto sdk = [](Package& s, std::uint32_t g) { s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id})); };
  const std::vector<Case> cases = {
      {"nothing set", [](Package&, std::uint32_t, std::uint32_t) {}, nullptr},
      {"a constant zoom and its stroke scale",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Scale, constant({2, 2, 7}));
         s.base(g, P::StrokeScale, constant({2}));
       },
       nullptr},
      {"a mirrored constant zoom and its magnitude",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Scale, constant({-2, -2, 1}));
         s.base(g, P::StrokeScale, constant({2}));
       },
       nullptr},
      {"a mirrored constant zoom and its signed value",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Scale, constant({-2, -2, 1}));
         s.base(g, P::StrokeScale, constant({-2}));
       },
       nullptr},
      {"abs of a live read, a tween of uniform constants, a turn by Angle tweened",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.tween(g, P::Scale, span, constant({1, 1, 1}), constant({5, 5, 2}));
         s.tween(g, P::Angle, span, constant({0}), constant({3}));
         sdk(s, g);
       },
       nullptr},
      {"a Rotation about z, constant and tweened (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.base(g, P::Rotation, constant({0, 0, 0.6, 0.8}));
         s.tween(g, P::Rotation, span, constant({0, 0, 0, 1}), constant({0, 0, 0.6, 0.8}));
         sdk(s, g);
       },
       nullptr, true},
      {"a Spring on the Rotation (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.spring(g, P::Rotation, span, constant({0, 0, 0.6, 0.8}), 100, 10);
         sdk(s, g);
       },
       "rotation is not a turn about z alone", true},
      {"a plain live read, an expression of time fanned to x and y",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         const E z = s.b.time() + 0.5;
         s.base(g, P::Scale, expr({z.id, z.id, s.b.constant(1).id}));
         s.base(g, P::StrokeScale, expr({self_scale_x(s, g).id}));
       },
       nullptr},
      {"two Const nodes of one value, a progress clip fanned",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.base(g, P::Scale, expr({s.b.constant(3).id, s.b.constant(3).id, s.b.constant(1).id}));
         const E k = s.b.param(0) + 1.0;
         progress(s, g, P::Scale, span, {k, k, s.b.param(3)});
         sdk(s, g);
       },
       nullptr},
      {"a stroke scale held at 1 under a zoom",
       [](Package& s, std::uint32_t g, std::uint32_t) { s.base(g, P::Scale, constant({2, 2, 1})); },
       "is not its scale's x"},
      {"a skew (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Skew, constant({0.5, 0, 0}));
         sdk(s, g);
       },
       "skew is not a constant 0", true},
      {"a skew on a track (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.tween(g, P::Skew, span, constant({0, 0, 0}), constant({0.5, 0, 0}));
         sdk(s, g);
       },
       "skew is not a constant 0", true},
      {"an uneven scale",
       [=](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Scale, constant({2, 0.5, 1}));
         sdk(s, g);
       },
       "base scale does not give x and y as one expression"},
      {"a tween to an uneven scale",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.tween(g, P::Scale, span, constant({1, 1, 1}), constant({2, 3, 1}));
         sdk(s, g);
       },
       "scale clip 0 does not give x and y"},
      {"a Spring on the scale",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.spring(g, P::Scale, span, constant({2, 2, 1}), 100, 10);
         sdk(s, g);
       },
       "scale clip 0 does not give x and y"},
      {"twice the zoom",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Scale, constant({2, 2, 1}));
         s.base(g, P::StrokeScale, expr({(abs(self_scale_x(s, g)) * 2.0).id}));
       },
       "neither a live read of its own scale's x"},
      {"a read of the scale's y",
       [](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g, false, 1)).id}));
       },
       "neither a live read of its own scale's x"},
      {"a constant stroke scale beside a scale track",
       [](Package& s, std::uint32_t g, std::uint32_t span) {
         s.tween(g, P::Scale, span, constant({1, 1, 1}), constant({2, 2, 1}));
         s.base(g, P::StrokeScale, constant({1}));
       },
       "a constant while a track writes its scale"},
      {"a stroke scale a track writes",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         sdk(s, g);
         s.tween(g, P::StrokeScale, span, constant({1}), constant({2}));
       },
       "stroke_scale is written by a track"},
      {"a tilt out of the plane (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t) {
         s.base(g, P::Rotation, constant({0.3, 0, 0, 0.95}));
         sdk(s, g);
       },
       "rotation is not a turn about z alone", true},
      {"a tween into a tilt (unvalidated)",
       [=](Package& s, std::uint32_t g, std::uint32_t span) {
         s.tween(g, P::Rotation, span, constant({0, 0, 0, 1}), constant({0, 0.3, 0, 0.95}));
         sdk(s, g);
       },
       "rotation is not a turn about z alone", true},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const ViewStroke v = view_stroke(c.camera, 0.04, true, nullptr, !c.unvalidated);
    ASSERT_TRUE(v.box);  // a box reaches no stroke: never refused for the camera's sake
    if (c.refused) {
      EXPECT_FALSE(v.feet);
      EXPECT_TRUE(says(v.d, "LAYOUT_UNSUPPORTED", {"Group[view] (node 1)", c.refused, "write the group's stroke_scale"}))
          << messages(v.d);
      continue;
    }
    ASSERT_TRUE(v.feet) << messages(v.d);
    ASSERT_EQ(v.feet->size(), 4u);  // unfilled: a hull per segment
    double least = 0;
    for (const FootprintBox& f : *v.feet) least = std::min(least, f.min[0]);
    // Half the StrokeWidth in the group's units at every zoom, widened by (1 + 2^-22) for f32's
    // narrowing and products taken in another order.
    EXPECT_LE(least, -0.5 - 0.02 * (1 + 0x1p-22));
    EXPECT_GT(least, -0.5 - 0.02 - 1e-8);
  }
}

// The group's ancestors add nothing by structure: a StrokeScale of 1 and a scale of magnification
// 1 (a turn in the plane allowed); else refused, naming the group and the ancestor.
TEST(RangeViewGroup, TheGroupsAncestorsAddNothing) {
  std::uint32_t one = 1;
  const auto sdk = [](Package& s, std::uint32_t g, std::uint32_t) {
    s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id}));
    s.base(0, P::Angle, constant({0.4}));
    s.base(0, P::Scale, constant({-1, 1, 3}));
  };
  const ViewStroke turned = view_stroke(sdk, 0.04, true, &one);
  EXPECT_TRUE(turned.feet) << messages(turned.d);
  const ViewStroke scaled = view_stroke(
      [](Package& s, std::uint32_t g, std::uint32_t) { s.base(std::uint32_t(s.pkg->composition->nodes[g]->parent), P::Scale, constant({2, 2, 1})); },
      0.04, true, &one);
  EXPECT_FALSE(scaled.feet);
  EXPECT_TRUE(says(scaled.d, "LAYOUT_UNSUPPORTED", {"Group[view]", "lies under", "magnification 1"})) << messages(scaled.d);
  const ViewStroke stroked = view_stroke(
      [](Package& s, std::uint32_t g, std::uint32_t) { s.base(std::uint32_t(s.pkg->composition->nodes[g]->parent), P::StrokeScale, constant({2})); },
      0.04, true, &one);
  EXPECT_FALSE(stroked.feet);
  EXPECT_TRUE(says(stroked.d, "LAYOUT_UNSUPPORTED", {"lies under", "stroke_scale is not a constant 1"})) << messages(stroked.d);
  // An ancestor's Rotation: validation refuses any but the identity first; the stage's copy admits
  // a turn about z and refuses a tilt.
  const auto rotated = [](double x, double z, double w) {
    return [=](Package& s, std::uint32_t g, std::uint32_t) {
      s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id}));
      s.base(std::uint32_t(s.pkg->composition->nodes[g]->parent), P::Rotation, constant({x, 0, z, w}));
    };
  };
  const ViewStroke flat = view_stroke(rotated(0, 0.6, 0.8), 0.04, true, &one, false);
  EXPECT_TRUE(flat.feet) << messages(flat.d);
  const ViewStroke tilted = view_stroke(rotated(0.3, 0, 0.95), 0.04, true, &one, false);
  EXPECT_FALSE(tilted.feet);
  EXPECT_TRUE(says(tilted.d, "LAYOUT_UNSUPPORTED", {"lies under", "scale or rotation is not a constant of magnification 1"}))
      << messages(tilted.d);
}

// A Glyph's transform takes in its selected typeset item's linear part, which its Scale does not
// state (scene.cpp local_of): a view group under one, or one that is one, has a magnification the
// structure cannot read, and is refused by name where a stroke's reach is needed; the remedy as
// worded answers. (Unvalidated builds: the stage's check is asked whatever validation admits.)
TEST(RangeViewGroup, AGlyphThatHoldsTheGroupIsRefusedByName) {
  enum class Case { Under, Is, Remedied };
  for (const Case c : {Case::Under, Case::Is, Case::Remedied}) {
    SCOPED_TRACE(c == Case::Under ? "the group under a Glyph" : c == Case::Is ? "the group a Glyph" : "the group out of it");
    Package s;
    const std::uint32_t span = s.frames(10);
    s.t().root = span;
    const HandEquation e = three_items(s, true);
    const std::uint32_t g = c == Case::Is ? e.glyphs[0] : s.group(c == Case::Under ? e.glyphs[0] : 0);
    s.pkg->composition->nodes[g]->key = "view";
    s.pkg->composition->view_group = g;
    s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id}));
    const std::uint32_t shape = s.path(g, unit_square());
    s.base(shape, P::StrokeWidth, constant({0.04}));
    // Typeset before the entity stage binds its Glyphs (build_typeset's order), no validation.
    ir::Diagnostics bd;
    const std::vector<std::uint8_t> wire = s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, bd);
    ASSERT_TRUE(pb) << messages(bd);
    e.typeset(*pb);
    ASSERT_TRUE(ir::solve_stage(*pb, bd) && ir::resolve_stage(*pb, bd) && ir::entity_stage(*pb, bd)) << messages(bd);
    auto closed = pb->closed_so_far(bd);
    ASSERT_TRUE(closed) << messages(bd);
    auto b = std::make_unique<Built>();
    b->file = std::move(closed->file);
    b->container = ir::parse_container(b->file, ir::Verify::Full, bd);
    ASSERT_TRUE(b->container) << messages(bd);
    auto r = ranges(*b);
    ASSERT_TRUE(r);
    ir::Diagnostics d;
    const auto feet = r->footprint(shape, 0, s.frame, d);
    if (c == Case::Remedied) {
      EXPECT_TRUE(feet) << messages(d);
      continue;
    }
    EXPECT_FALSE(feet);
    if (c == Case::Under)
      EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED",
                       {"[view] (node", "lies under", "a Glyph, whose transform takes in its selected typeset item's",
                        "take the view group out of the Glyph"}))
          << messages(d);
    else
      EXPECT_TRUE(says(d, "LAYOUT_UNSUPPORTED", {"[view] (node", "is a Glyph", "make the view group a Group"}))
          << messages(d);
  }
}

// "May a stroke show" below the group is asked of StrokeWidth times the StrokeScale below it with
// no f32 narrowing: a width f32 rounds to 0 still draws once the camera's factor multiplies it, so
// it is counted under any zoom. Outside a view group the snapshot's own test decides (it does not
// draw). A width of 0 throughout never needs the group's structure.
TEST(RangeViewGroup, ATinyStrokeUnderTheGroupIsCounted) {
  const auto zoom = [](Package& s, std::uint32_t g, std::uint32_t) {
    s.base(g, P::Scale, constant({1e40, 1e40, 1}));
    s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id}));
  };
  ASSERT_EQ(float(1e-46), 0.0f);
  const ViewStroke under = view_stroke(zoom, 1e-46);
  ASSERT_TRUE(under.feet) << messages(under.d);
  EXPECT_EQ(under.feet->size(), 4u);  // unfilled: a hull per segment, each widened by its reach
  for (const FootprintBox& f : *under.feet) EXPECT_LT(f.min[0], f.max[0]);
  const ViewStroke plain = view_stroke([](Package&, std::uint32_t, std::uint32_t) {}, 1e-46, false);
  ASSERT_TRUE(plain.feet) << messages(plain.d);
  EXPECT_TRUE(plain.feet->empty());
  // No stroke, no structure needed: a filled shape of width 0 under a group whose check fails.
  const ViewStroke none = view_stroke([](Package& s, std::uint32_t g, std::uint32_t) {
    s.base(g, P::Scale, constant({2, 0.5, 1}));
  }, 0.0);
  EXPECT_TRUE(none.feet) << messages(none.d);
}

// The stroke product's differential against an earlier engine (C3's cut: the product as playback
// takes it): every footprint of a grid of stroked scenes without a camera read, hashed bytewise
// (FNV-1a over node, min, max, may_jump, or the refusal's code). Run with
// --gtest_also_run_disabled_tests at two commits; the same printed hash is the evidence.
TEST(RangeViewGroup, DISABLED_StrokeFootprintBytes) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  const auto put = [&](const void* p, std::size_t n) {
    for (std::size_t k = 0; k < n; ++k) h = (h ^ static_cast<const unsigned char*>(p)[k]) * 0x100000001b3ull;
  };
  std::uint64_t feet = 0, refused = 0;
  struct Cam {
    bool view;
    double zoom;
  };
  for (const Cam cam : {Cam{false, 1}, Cam{true, 1}, Cam{true, 2}, Cam{true, 1e-3}, Cam{true, -3}, Cam{true, 7.25}})
    for (const std::vector<double>& chain :
         {std::vector<double>{}, {2}, {0.5, 3}, {1e-3, 7}, {-2, 0.25, 1.5}})
      for (const double width : {0.04, 1e-3, 2.5, 0.0})
        for (const bool filled : {false, true}) {
          Package s;
          s.t().root = s.frames(10);
          const std::uint32_t g = s.group();
          if (cam.view) {
            s.pkg->composition->view_group = g;
            s.base(g, P::Scale, constant({cam.zoom, cam.zoom, 1}));
            s.base(g, P::StrokeScale, constant({std::abs(cam.zoom)}));
          }
          std::uint32_t parent = g;
          for (const double k : chain) {
            parent = s.group(parent);
            s.base(parent, P::StrokeScale, constant({k}));
          }
          const std::uint32_t shape = s.path(parent, unit_square());
          s.base(shape, P::Scale, constant({0.5, 0.75, 1}));
          s.base(shape, P::Translation, constant({0.3, -0.2, 0}));
          s.base(shape, P::StrokeWidth, constant({width}));
          if (filled) s.base(shape, P::FillOpacity, constant({1}));
          auto b = build_unbaked(s, {}, true);
          ASSERT_TRUE(b);
          auto r = ranges(*b);
          ASSERT_TRUE(r);
          ir::Diagnostics d;
          const auto f = r->footprint(shape, 0, s.frame, d);
          if (!f) {
            ++refused;
            for (const ir::Diagnostic& x : d.items()) put(x.code->code.data(), x.code->code.size());
            continue;
          }
          for (const FootprintBox& x : *f) {
            ++feet;
            put(&x.node, sizeof x.node);
            put(x.min.data(), sizeof x.min);
            put(x.max.data(), sizeof x.max);
            put(&x.may_jump, sizeof x.may_jump);
          }
        }
  std::printf("FIGURE stroke footprint bytes: %016llx over %llu boxes, %llu refused\n", (unsigned long long)h,
              (unsigned long long)feet, (unsigned long long)refused);
}

// The differential test (contain) over view_group_scene.h's content under cameras: every answer for
// a node below the group, in the group's coordinates, holds what the scene evaluator gives there
// (its box read framed on the group; each drawn point with its stroke's half width on screen
// divided by the group's magnification). The morph is in: its points and style are its bake's, made
// after layout, so the range evaluator refuses them by name, and those refusals are counted too.
TEST(RangeViewGroup, TheContentUnderACameraIsContained) {
  using Camera = std::function<void(Package&, std::uint32_t)>;
  const auto sdk = [](Package& s, std::uint32_t g) { s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id})); };
  const std::vector<std::pair<const char*, Camera>> cameras = {
      {"the identity", [](Package&, std::uint32_t) {}},
      {"a constant zoom of 1e-3 far off, turned",
       [=](Package& s, std::uint32_t g) {
         s.base(g, P::Scale, constant({1e-3, 1e-3, 1}));
         s.base(g, P::Angle, constant({0.4}));
         s.base(g, P::Translation, constant({500, -300, 0}));
         sdk(s, g);
       }},
      {"an animated mirrored zoom",
       [=](Package& s, std::uint32_t g) {
         s.tween(g, P::Scale, 1, constant({-1, -1, 1}), constant({-30, -30, 1}));
         sdk(s, g);
       }},
      {"a zoom that follows time",
       [=](Package& s, std::uint32_t g) {
         const E z = s.b.time() * 4.0 + 0.5;
         s.base(g, P::Scale, expr({z.id, z.id, s.b.constant(1).id}));
         sdk(s, g);
       }},
  };
  Tally tally;
  for (const auto& [name, camera] : cameras) {
    SCOPED_TRACE(name);
    Package s;
    const std::uint32_t g = s.group();
    s.pkg->composition->nodes[g]->key = "view";
    s.pkg->composition->view_group = g;
    const ViewContent c = view_content(s, g, g);
    camera(s, g);
    auto built = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    auto r = ranges(*built);
    ASSERT_TRUE(e && r);
    contain(*built, *e, *r, name, tally, {c.path, c.follower});  // a curve has a footprint, no box
  }
  EXPECT_GT(tally.answers, 0u);
  EXPECT_GT(tally.checks, 0u);
  std::printf("FIGURE view group differential: %llu answers, %llu checks, %llu refused\n",
              static_cast<unsigned long long>(tally.answers), static_cast<unsigned long long>(tally.checks),
              static_cast<unsigned long long>(tally.refused));
}

// ------------------------------------------------------------------ framed reads under avoidance

// The ledger's range row, for framed reads (Read.frame; scene.cpp relative()): containment against
// the scene evaluator with no tolerance at the row's instants (2), and an enclosure exact up to
// rounding where the reads are constant, tightening as the range shrinks (3). Each channel (World,
// AnchorBox, PointsBox), with no view group (frames F and A, ancestors other than the root) and
// under one (frames G and F, F an ancestor below G). Between each frame and the read target sits
// L, placed as avoidance places a node (layout poses, a step and a travel), and every level moves:
// A and F translate, turn and scale, L turns, X slides.
struct FramedScene {
  std::uint32_t a = 0, f = 0, l = 0, x = 0;
  std::uint32_t view = kWorldFrame;
  std::int64_t frame = 0;
  struct Reader {
    std::uint32_t node;
    std::string name;  // the channel and the frame
  };
  std::vector<Reader> readers;
  Later later;
};

FramedScene framed_scene(Package& s, bool view) {
  FramedScene out;
  const std::uint32_t one = s.frames(12), two = s.frames(12), hold = s.frames(6);
  s.t().root = s.seq({one, two, hold});
  out.frame = s.frame;
  std::uint32_t top = 0;
  if (view) {
    top = out.view = s.group();
    s.pkg->composition->nodes[top]->key = "view";
    s.pkg->composition->view_group = top;
    s.base(top, P::Translation, constant({0.5, -1, 0}));
    s.tween(top, P::Scale, one, constant({1, 1, 1}), constant({3, 3, 1}));
    s.base(top, P::StrokeScale, expr({abs(self_scale_x(s, top)).id}));
  }
  out.a = s.group(top);
  s.tween(out.a, P::Translation, one, constant({0, 0, 0}), constant({1.5, -0.5, 0}));
  s.tween(out.a, P::Angle, two, constant({0}), constant({0.5}));
  s.base(out.a, P::Scale, constant({1.2, 0.9, 1}));
  out.f = s.group(out.a);
  s.tween(out.f, P::Translation, two, constant({0.3, 0.2, 0}), constant({-0.4, 0.6, 0}));
  s.base(out.f, P::Angle, constant({0.3}));
  s.tween(out.f, P::Scale, one, constant({1, 1, 1}), constant({1.4, 0.7, 1}));
  out.l = s.group(out.f);
  s.tween(out.l, P::Angle, one, constant({0}), constant({0.6}));
  out.x = s.path(out.l, every_verb());
  s.base(out.x, P::Scale, constant({0.5, 0.5, 1}));
  s.tween(out.x, P::Translation, two, constant({0, 0, 0}), constant({0.8, -0.3, 0}));
  // L's place as the layout stage writes it: a pose at 0, a step at 6, a travel over [14, 20).
  out.later = travels({{out.l, 14, 20, 20, -1, 0.5, 0.25, 1}}, poses({{out.l, 0, 0.5, -0.25}, {out.l, 6, -1, 0.5}}));
  const std::uint32_t outer = view ? top : out.a;
  struct Channel {
    C channel;
    std::uint32_t c0, c1;
    const char* name;
  };
  const Channel channels[] = {{C::World, 12, 1, "World"}, {C::AnchorBox, 0, 4, "AnchorBox"},
                              {C::PointsBox, 3, 1, "PointsBox"}};
  for (const std::uint32_t frame : {out.f, outer})
    for (const Channel& ch : channels) {
      auto in_frame = [&](std::uint32_t component) {
        const E leaf = read(s, out.x, ch.channel, component);
        s.pkg->composition->reads.back()->frame = frame;
        return leaf;
      };
      const std::uint32_t r = s.path(top, unit_square());
      s.base(r, P::Scale, constant({0.1, 0.1, 1}));
      s.base(r, P::Translation, expr({in_frame(ch.c0).id, in_frame(ch.c1).id, s.b.constant(0).id}));
      out.readers.push_back({r, std::string(ch.name) + " framed on " +
                                    (frame == out.f ? "F" : view ? "G" : "A")});
    }
  return out;
}

void framed_contained(bool view) {
  Package s;
  FramedScene sc = framed_scene(s, view);
  Subject t(s, sc.later);
  ASSERT_TRUE(t.ok());
  // The precondition of the differential: the package as played, its bakes in (Subject builds
  // through the build's own stages, bake_stage included). An evaluator that defers a missing bake
  // finds none: no Spring or Morph of any node waits for one.
  {
    ir::Diagnostics d;
    auto deferred = SceneEvaluator::create(*t.built->container, d, EvaluatorOptions{.defer_missing_bakes = true});
    ASSERT_TRUE(deferred) << messages(d);
    std::vector<std::uint32_t> all(t.built->container->package()->composition()->nodes()->size());
    for (std::uint32_t k = 0; k < all.size(); ++k) all[k] = k;
    EXPECT_TRUE(deferred->bakes_available(all, d)) << messages(d);
    EXPECT_TRUE(d.items().empty()) << messages(d);
  }
  std::set<std::uint32_t> must;
  for (const auto& r : sc.readers) must.insert(r.node);
  Tally tally;
  t.check(view ? "framed reads under a view group" : "framed reads with no view group", tally, must);
  EXPECT_GT(tally.instants, 0u);
  EXPECT_GT(tally.checks, 0u);
  std::printf("FIGURE framed reads %s: %zu ranges, %zu instants, %zu checks, %zu answers, %zu refused\n",
              view ? "under G" : "no G", tally.ranges, tally.instants, tally.checks, tally.answers, tally.refused);
}

// (2) with no view group: frames F (X's grandparent) and A, World, AnchorBox and PointsBox.
TEST(RangeFramedReads, ContainedWithoutAViewGroup) { framed_contained(false); }

// (2) under the view group: frames G and F (an ancestor below G), the same three channels.
TEST(RangeFramedReads, ContainedUnderAViewGroup) { framed_contained(true); }

// (3) Over the hold (frames 24 to 30, nothing moves) each reader's enclosure holds the evaluator's
// value and is at most 8 ulps wide. From an instant where the camera, A, F and L move (frame 3 and
// 12345 Flicks; no step or boundary within two frames of it), over [t0, t0 + L) for L halving from
// two frames to one Flick: the excess of the enclosure's width over the read's span (its values at
// 65 instants spread over [t0, t0 + L], a lower bound of the true span, so the excess measured is
// an upper bound of the true one) never grows; shrinks with L, excess(L/2) <= 0.55 excess(L) + 8
// ulps of the value; and at one Flick is at most twice the first excess scaled by the lengths'
// ratio, plus 16 ulps. Interval arithmetic with a dependency term promises no exact halving: the
// excess is c L - d L^2, so its ratio per halving exceeds 1/2 at long ranges and tends to 1/2 (under
// G, AnchorBox framed on G, component 1: 0.5075 at two frames, 0.50000016 by 179 Flicks, 5.8e-9 at
// one Flick). A plateau above rounding still fails: 25 halvings at 0.55 force a shrink of 3e-7.
TEST(RangeFramedReads, ExactWhereConstantAndTighteningWithTheRange) {
  for (const bool view : {false, true}) {
    SCOPED_TRACE(view ? "under G" : "no G");
    Package s;
    FramedScene sc = framed_scene(s, view);
    Subject t(s, sc.later);
    ASSERT_TRUE(t.ok());
    const std::int64_t f = sc.frame;
    ir::Diagnostics d;
    for (const auto& reader : sc.readers)
      for (std::uint32_t j = 0; j < 2; ++j)
        for (auto [t0, t1] :
             {std::pair{24 * f, 30 * f}, std::pair{26 * f + 7, 27 * f}, std::pair{28 * f + 100, 28 * f + 101}}) {
          SCOPED_TRACE(reader.name + " component " + std::to_string(j));
          const auto v = t.r->property(reader.node, P::Translation, j, t0, t1, d);
          ASSERT_TRUE(v) << messages(d);
          const double at = t.e->evaluate(t0).nodes[reader.node][P::Translation][j];
          EXPECT_TRUE(v->contains(at)) << at << " " << show(*v);
          EXPECT_LE(width(*v), 8 * ulp(at)) << "[" << t0 << ", " << t1 << ") " << show(*v);
        }
    const std::int64_t t0 = 3 * f + 12345;
    std::vector<std::int64_t> lengths;
    for (std::int64_t length = 2 * f; length >= 1; length /= 2) lengths.push_back(length);
    // excess[reader * 2 + j][k], value[reader * 2 + j]
    std::vector<std::vector<double>> excess(sc.readers.size() * 2);
    std::vector<double> value(sc.readers.size() * 2);
    const EvaluatedScene first = t.e->evaluate(t0);
    for (std::size_t i = 0; i < sc.readers.size(); ++i)
      for (std::uint32_t j = 0; j < 2; ++j) value[i * 2 + j] = first.nodes[sc.readers[i].node][P::Translation][j];
    for (const std::int64_t length : lengths) {
      std::set<std::int64_t> at;
      for (std::int64_t k = 0; k <= 64; ++k) at.insert(t0 + length * k / 64);
      std::vector<EvaluatedScene> scenes;
      for (std::int64_t x : at) scenes.push_back(t.e->evaluate(x));
      for (std::size_t i = 0; i < sc.readers.size(); ++i)
        for (std::uint32_t j = 0; j < 2; ++j) {
          const std::uint32_t n = sc.readers[i].node;
          const auto v = t.r->property(n, P::Translation, j, t0, t0 + length, d);
          ASSERT_TRUE(v) << sc.readers[i].name << " " << messages(d);
          double lo = std::numeric_limits<double>::infinity(), hi = -lo;
          for (const EvaluatedScene& e : scenes) {
            const double x = e.nodes[n][P::Translation][j];
            EXPECT_TRUE(v->contains(x)) << sc.readers[i].name << "[" << j << "] L = " << length << ": " << x << " "
                                        << show(*v);
            lo = std::min(lo, x), hi = std::max(hi, x);
          }
          excess[i * 2 + j].push_back(width(*v) - (hi - lo));
        }
    }
    for (std::size_t i = 0; i < sc.readers.size(); ++i)
      for (std::uint32_t j = 0; j < 2; ++j) {
        const std::vector<double>& e = excess[i * 2 + j];
        const double u = ulp(value[i * 2 + j]);
        std::string trail;
        for (std::size_t k = 0; k < e.size(); ++k) {
          std::ostringstream o;
          o.precision(3);
          o << " " << lengths[k] << ":" << e[k];
          trail += o.str();
        }
        SCOPED_TRACE(sc.readers[i].name + "[" + std::to_string(j) + "] excess by L:" + trail);
        for (std::size_t k = 0; k + 1 < e.size(); ++k) {
          EXPECT_LE(e[k + 1], e[k] + 4 * u) << "grew at L = " << lengths[k + 1];
          EXPECT_LE(e[k + 1], 0.55 * e[k] + 8 * u) << "did not shrink with L at L = " << lengths[k + 1];
        }
        EXPECT_LE(e.back(), 2 * e.front() * double(lengths.back()) / double(lengths.front()) + 16 * u);
        std::printf("FIGURE framed excess %s %s[%u]:%s\n", view ? "under G" : "no G", sc.readers[i].name.c_str(), j,
                    trail.c_str());
      }
  }
}

// ------------------------------------------------------------------ framed reads before the bakes

// At layout the bake stage has not run (build_unbaked): a Spring has no bake. The deferred
// evaluator (EvaluatorOptions::defer_missing_bakes) holds NaN for every node that reaches one
// (NodeReach: the node, its ancestors, what its values read), so a framed read of a node below
// the frame whose ancestor above the frame springs is NaN there and finite in range: the accepted
// difference, never asserted as a failure here.

/// Wherever the deferred evaluator gives a value (every property component of every node, finite
/// where the node does not reach a missing bake, NaN where it does; every node's box where
/// bakes_available passes for it and its subtree, as a caller of evaluate asks before it trusts a
/// box), range's answer, where it gives one, holds it at the row's instants. Returns the count of
/// values compared.
std::size_t deferred_contained(const Built& b, const std::string& label) {
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b.container, d, EvaluatorOptions{.defer_missing_bakes = true});
  EXPECT_TRUE(e) << messages(d);
  auto r = ranges(b);
  if (!e || !r) return 0;
  Oracle o(b, *e);
  const std::vector<std::int64_t> bounds = boundaries(b, *e);
  std::size_t checks = 0;
  for (const auto& [t0, t1] : ranges_of(b, *e, bounds)) {
    const std::vector<std::int64_t> ts = instants(*e, t0, t1, bounds);
    for (std::uint32_t n = 0; n < o.children.size(); ++n) {
      for (const PropertyInfo& info : properties())
        for (std::uint32_t j = 0; j < info.components; ++j) {
          ir::Diagnostics dq;
          const auto v = r->property(n, info.id, j, t0, t1, dq);
          if (!v) break;
          for (const std::int64_t t : ts) {
            const double x = o.at(t).nodes[n][info.id][j];
            if (!std::isfinite(x)) continue;
            ++checks;
            if (!v->contains(x))
              ADD_FAILURE() << label << ": node " << n << " " << info.name << "[" << j << "] over [" << t0 << ", "
                            << t1 << ") at " << t << " = " << x << " outside " << show(*v);
          }
        }
      ir::Diagnostics masked;
      if (const std::uint32_t one[1] = {n}; !e->bakes_available(one, masked)) continue;
      ir::Diagnostics dq;
      const auto bx = r->box(n, t0, t1, dq);
      if (!bx) continue;
      for (const std::int64_t t : ts) {
        const std::array<double, 6> want = o.box(o.at(t), n);
        for (std::size_t k = 0; k < 6; ++k) {
          if (!std::isfinite(want[k])) continue;
          ++checks;
          if (!bx->components[k].contains(want[k]))
            ADD_FAILURE() << label << ": node " << n << " box[" << k << "] over [" << t0 << ", " << t1 << ") at " << t
                          << " = " << want[k] << " outside " << show(bx->components[k]);
        }
      }
    }
  }
  return checks;
}

// (b) An unbaked Spring inside a framed read's own product (below its frame) is never answered
// finite: refused by name (BAKE_INPUT_UNAVAILABLE naming the Spring) or marked may_be_nan, over
// every range where it is an input. X sits under M under F, the frame; a reader takes X's World x
// or PointsBox right edge in F's frame. The Spring is on M (between X and F); on K, whose x M's
// translation reads; on K, captured by a progress clip of M's translation; and on M before a tween
// of M's translation from its current value (the tween's start). With and without a view group.
// And wherever deferred playback is finite, range holds it.
TEST(RangeFramedReads, AnUnbakedSpringInTheReadsProductIsNeverFinite) {
  enum class Place { Between, Read, Capture, Start };
  for (const bool view : {false, true})
    for (const Place place : {Place::Between, Place::Read, Place::Capture, Place::Start})
      for (const auto& [channel, component] : {std::pair{C::World, 12u}, std::pair{C::PointsBox, 3u}}) {
        const std::string label = std::string(view ? "under G, " : "no G, ") +
                                  (place == Place::Between   ? "on M"
                                   : place == Place::Read    ? "read by M's translation"
                                   : place == Place::Capture ? "captured by M's clip"
                                                             : "under the start of M's tween") +
                                  (channel == C::World ? ", World" : ", PointsBox");
        SCOPED_TRACE(label);
        Package s;
        const std::uint32_t one = s.frames(10), two = s.frames(10);
        s.t().root = s.seq({one, two, s.frames(4)});
        std::uint32_t top = 0;
        if (view) {
          top = s.group();
          s.pkg->composition->view_group = top;
          s.base(top, P::Scale, constant({2, 2, 1}));
        }
        const auto f = s.group(top);
        s.base(f, P::Translation, constant({1, -1, 0}));
        const auto m = s.group(f);
        const auto x = s.path(m, unit_square());
        s.base(x, P::Translation, constant({0.5, 0, 0}));
        const auto k = s.path(top, unit_square());
        switch (place) {
          case Place::Between:
            s.spring(m, P::Translation, one, constant({1, 0, 0}), 40, 6);
            break;
          case Place::Read:
            s.spring(k, P::Translation, one, constant({1, 0, 0}), 40, 6);
            s.base(m, P::Translation, expr({(read(s, k, C::Property, 0) * 0.5).id, s.b.constant(0).id,
                                            s.b.constant(0).id}));
            break;
          case Place::Capture:
            s.spring(k, P::Translation, one, constant({1, 0, 0}), 40, 6);
            progress(s, m, P::Translation, two, {captured(s, k, C::Property, 0) + s.b.param(0), s.b.param(2),
                                                 s.b.param(3)});
            break;
          case Place::Start:
            s.spring(m, P::Translation, one, constant({1, 0, 0}), 40, 6);
            s.tween(m, P::Translation, two, from_current(), constant({2, 0, 0}));
            break;
        }
        const auto reader = s.path(top, unit_square());
        const E leaf = read(s, x, channel, component);
        s.pkg->composition->reads.back()->frame = f;
        s.base(reader, P::Translation, expr({leaf.id, s.b.constant(0).id, s.b.constant(0).id}));
        auto built = build_unbaked(s);
        ASSERT_TRUE(built);
        auto r = ranges(*built);
        ASSERT_TRUE(r);
        const std::int64_t fr = s.frame;
        // Where the Spring is an input: throughout for the first two places; over the second
        // interval, where the capture or the tween's start is taken, for the last two.
        std::vector<std::pair<std::int64_t, std::int64_t>> spans = {{10 * fr, 20 * fr}, {12 * fr, 13 * fr},
                                                                    {15 * fr + 7, 15 * fr + 8}, {10 * fr, 24 * fr}};
        if (place == Place::Between || place == Place::Read)
          for (auto span : {std::pair{std::int64_t(0), 24 * fr}, std::pair{std::int64_t(0), fr},
                            std::pair{3 * fr, 4 * fr}})
            spans.push_back(span);
        for (const auto& [t0, t1] : spans) {
          ir::Diagnostics d;
          const auto v = r->property(reader, P::Translation, 0, t0, t1, d);
          if (v) {
            EXPECT_TRUE(v->may_be_nan) << "[" << t0 << ", " << t1 << ") answered finite: " << show(*v);
          } else {
            EXPECT_TRUE(says(d, "BAKE_INPUT_UNAVAILABLE", {"Spring"})) << "[" << t0 << ", " << t1 << ") " << messages(d);
          }
        }
        EXPECT_GT(deferred_contained(*built, label), 0u);
      }
}

// (c) Where the deferred evaluator masks a node whose framed read does not reach the Spring, range's
// answer on the unbaked package holds playback's on the same package baked by the build's own
// stages (build(): ir::build_package, its bake_stage): the value range gives is the baked package's.
// V1's case: a Spring on the parent P, and the child's World x and PointsBox right edge read in P's
// frame. The other value: a Spring on a node's own Opacity, and its World x read (in the header's
// frame with no group, in the group's under one; and in its parent's frame). No tolerance; with and
// without a view group.
TEST(RangeFramedReads, WhatTheDeferredEvaluatorMasksRangeAnswersAsBaked) {
  for (const bool view : {false, true})
    for (const bool opacity : {false, true}) {
      const std::string label =
          std::string(view ? "under G, " : "no G, ") + (opacity ? "a Spring on its Opacity" : "a Spring on the parent");
      SCOPED_TRACE(label);
      Package s;
      const std::uint32_t one = s.frames(10), two = s.frames(10);
      s.t().root = s.seq({one, two, s.frames(4)});
      std::uint32_t top = 0;
      if (view) {
        top = s.group();
        s.pkg->composition->view_group = top;
        s.tween(top, P::Scale, one, constant({1, 1, 1}), constant({0.5, 0.5, 1}));
      }
      const auto p = s.group(top);
      s.base(p, P::Translation, constant({1, -1, 0}));
      const auto c = s.path(p, unit_square());
      s.tween(c, P::Translation, two, constant({0.5, 0, 0}), constant({1.5, 0.25, 0}));
      if (opacity)
        s.spring(c, P::Opacity, one, constant({0.3}), 40, 6);
      else
        s.spring(p, P::Translation, one, constant({2, 0, 0}), 40, 6);
      std::vector<std::uint32_t> readers;
      auto reader_of = [&](C channel, std::uint32_t component, std::uint32_t frame) {
        const auto r = s.path(top, unit_square());
        const E leaf = read(s, c, channel, component);
        s.pkg->composition->reads.back()->frame = frame;
        s.base(r, P::Translation, expr({leaf.id, s.b.constant(0).id, s.b.constant(0).id}));
        readers.push_back(r);
      };
      reader_of(C::World, 12, p);
      reader_of(C::PointsBox, 3, p);
      if (opacity) reader_of(C::World, 12, view ? top : kWorldFrame);
      auto unbaked = build_unbaked(s);
      ASSERT_TRUE(unbaked);
      auto r = ranges(*unbaked);
      ASSERT_TRUE(r);
      auto baked = build(s);
      ASSERT_TRUE(baked);
      auto e = evaluator(*baked);
      ASSERT_TRUE(e);
      {  // the deferred evaluator masks every reader
        ir::Diagnostics d;
        auto deferred =
            SceneEvaluator::create(*unbaked->container, d, EvaluatorOptions{.defer_missing_bakes = true});
        ASSERT_TRUE(deferred) << messages(d);
        EXPECT_FALSE(deferred->bakes_available(readers, d));
        for (const std::uint32_t n : readers) EXPECT_TRUE(std::isnan(deferred->evaluate(0).nodes[n][P::Translation][0]));
      }
      Oracle o(*baked, *e);
      const std::vector<std::int64_t> bounds = boundaries(*baked, *e);
      std::size_t checks = 0;
      for (const auto& [t0, t1] : ranges_of(*baked, *e, bounds))
        for (const std::uint32_t n : readers) {
          ir::Diagnostics d;
          const auto v = r->property(n, P::Translation, 0, t0, t1, d);
          ASSERT_TRUE(v) << "reader " << n << " over [" << t0 << ", " << t1 << ") " << messages(d);
          for (const std::int64_t t : instants(*e, t0, t1, bounds)) {
            const double want = o.at(t).nodes[n][P::Translation][0];
            ++checks;
            EXPECT_TRUE(v->contains(want)) << "reader " << n << " over [" << t0 << ", " << t1 << ") at " << t
                                           << ": baked " << want << " outside " << show(*v);
          }
        }
      EXPECT_GT(checks, 0u);
      EXPECT_GT(deferred_contained(*unbaked, label), 0u);
    }
}

// ------------------------------------------------------------------ a curve under a zoom-out

// range.h's named limit for a function curve below the view group: its footprint is the curve's
// as authored (the chords and slack the camera at the identity draws); playback samples it to its
// frame tolerance on screen (2^-16 of the frame's height), so what it draws under a camera that
// zooms out (magnification z < 1) may leave that footprint by up to 1.5 tolerances on screen,
// 1.5 * 2^-16 * height / z in the group's units. A stroked wave under G at constant zooms of 0.25
// and 1e-3 and a zoom tweened from 2 to 0.1: the curve in `must` (its footprint answered, every
// realized vertex inside it, contain()); and at the row's instants each point of playback's
// realized polyline (64 points along each chord, the chord's ends included) with half its drawn
// stroke lies within the footprint over that range grown by that bound. The largest departure,
// in units of the bound, is printed.
TEST(RangeViewGroup, ACurveUnderAZoomOutDepartsWithinTheNamedBound) {
  using Camera = std::function<void(Package&, std::uint32_t, std::uint32_t)>;
  const std::vector<std::pair<const char*, Camera>> cameras = {
      {"a constant zoom of 0.25", [](Package& s, std::uint32_t g, std::uint32_t) { s.base(g, P::Scale, constant({0.25, 0.25, 1})); }},
      {"a constant zoom of 1e-3", [](Package& s, std::uint32_t g, std::uint32_t) { s.base(g, P::Scale, constant({1e-3, 1e-3, 1})); }},
      {"a zoom from 2 to 0.1",
       [](Package& s, std::uint32_t g, std::uint32_t iv) {
         s.tween(g, P::Scale, iv, constant({2, 2, 1}), constant({0.1, 0.1, 1}));
       }},
  };
  for (const auto& [name, camera] : cameras) {
    SCOPED_TRACE(name);
    Package s;
    const std::uint32_t iv = s.frames(12);
    s.t().root = s.seq({iv, s.frames(3)});
    const std::uint32_t g = s.group();
    s.pkg->composition->nodes[g]->key = "view";
    s.pkg->composition->view_group = g;
    camera(s, g, iv);
    s.base(g, P::StrokeScale, expr({abs(self_scale_x(s, g)).id}));
    const E u = s.b.param(0);
    const std::uint32_t curve = s.curve(g, u, 0.6 * sin(u * 3.0) + 0.1 * u * u, -2.5, 2.5);
    s.base(curve, P::StrokeOpacity, constant({1}));
    s.base(curve, P::StrokeWidth, constant({0.02}));
    Subject t(s);
    ASSERT_TRUE(t.ok());
    Tally tally;
    t.check(name, tally);  // a curve has a footprint and no box: the footprint is required below
    const double height = [&] {
      const S::Vec2* fs = t.built->container->package()->composition()->frame_size();
      const double h = fs ? fs->y() : 0.0;
      return h > 0 && std::isfinite(h) ? h : 8.0;
    }();
    const double tolerance = height * 0x1p-16;
    Oracle o(*t.built, *t.e);
    const std::vector<std::int64_t> bounds = boundaries(*t.built, *t.e);
    double worst = 0, least_zoom = std::numeric_limits<double>::infinity();
    std::size_t chords = 0;
    for (const auto& [t0, t1] : ranges_of(*t.built, *t.e, bounds)) {
      ir::Diagnostics d;
      const auto fp = t.r->footprint(curve, t0, t1, d);
      ASSERT_TRUE(fp) << "[" << t0 << ", " << t1 << ") " << messages(d);
      for (const std::int64_t x : instants(*t.e, t0, t1, bounds)) {
        const EvaluatedScene& sc = o.at(x);
        const EvaluatedNode& en = sc.nodes[curve];
        ASSERT_TRUE(en.geometry.path && en.geometry.path->complete) << x;
        const double zoom = o.units(sc, curve);
        least_zoom = std::min(least_zoom, zoom);
        const double bound = 1.5 * tolerance / zoom;
        const double half = std::abs(double(float(stroke_width(en)))) / 2 / zoom;
        const Mat4 w = o.placed(sc, curve);
        const EvaluatedPath path = in_chords(*en.geometry.path, 16);
        auto at = [&](std::size_t k) {
          const double px = path.points[2 * k], py = path.points[2 * k + 1];
          return std::array<double, 2>{w[0] * px + w[4] * py + w[12], w[1] * px + w[5] * py + w[13]};
        };
        // How far a point with its half stroke reaches past the nearest box, per axis (box growth).
        auto departure = [&](const std::array<double, 2>& p) {
          double best = std::numeric_limits<double>::infinity();
          for (const FootprintBox& f : *fp) {
            if (f.node != curve) continue;
            const double out = std::max({0.0, f.min[0] - (p[0] - half), (p[0] + half) - f.max[0],
                                         f.min[1] - (p[1] - half), (p[1] + half) - f.max[1]});
            best = std::min(best, out);
          }
          return best;
        };
        std::size_t point = 0;
        std::optional<std::array<double, 2>> from;
        for (const std::uint8_t verb : path.verbs) {
          if (verb == std::uint8_t(S::PathVerb::MoveTo)) {
            from = at(point++);
            continue;
          }
          ASSERT_EQ(verb, std::uint8_t(S::PathVerb::LineTo)) << "a realized curve is chords";
          const std::array<double, 2> to = at(point++);
          ++chords;
          for (int k = 0; k <= 64; ++k) {
            const double f = k / 64.0;
            const std::array<double, 2> p = {(*from)[0] + ((to[0] - (*from)[0]) * f),
                                             (*from)[1] + ((to[1] - (*from)[1]) * f)};
            const double gone = departure(p) / bound;
            worst = std::max(worst, gone);
            EXPECT_LE(gone, 1.0) << "at " << x << " (zoom " << zoom << "): (" << p[0] << ", " << p[1] << ") leaves the "
                                 << "footprint over [" << t0 << ", " << t1 << ") by " << gone << " bounds";
          }
          from = to;
        }
      }
    }
    EXPECT_LT(least_zoom, 1.0);
    EXPECT_GT(chords, 0u);
    std::printf("FIGURE curve under %s: least zoom %.3g, %zu chords, largest departure %.4g of the named bound "
                "(1.5 * 2^-16 * %g / zoom)\n",
                name, least_zoom, chords, worst, height);
  }
}

// ------------------------------------------------------------------ a plane's lattice (C3 V7)

/// A LatticeLines path of NumberPlane(x_range=(-5, 5, 1), y_range=(-3, 3, 1))'s grid: level
/// 0's lines are x = -4..4 over y in [-3, 3] and y = -2..2 over x in [-5, 5].
std::uint32_t lattice(Package& s, std::uint32_t parent, bool follows_view = false) {
  S::LatticeLinesT l;
  l.origin = std::make_unique<S::Vec2>(0, 0);
  l.step = std::make_unique<S::Vec2>(1, 1);
  l.x_first = -4;
  l.x_last = 4;
  l.y_first = -2;
  l.y_last = 2;
  l.domain_min = std::make_unique<S::Vec2>(-5, -3);
  l.domain_max = std::make_unique<S::Vec2>(5, 3);
  l.follows_view = follows_view;
  l.ratios = {2, 5};
  S::Path2DT p;
  p.source.Set(std::move(l));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto n = s.add(std::move(k), parent, "LatticeLines");
  s.base(n, P::StrokeWidth, constant({0.04}));
  return n;
}

/// The same lines as a PathResource, written out in the read path's order: family 1 (y)
/// then family 0 (x), each q = 0, 1, 2, ... then -1, -2, ...
std::uint32_t lattice_as_path(Package& s, std::uint32_t parent) {
  std::vector<S::PathVerb> verbs;
  std::vector<double> points;
  for (double y : {0, 1, 2, -1, -2}) {
    verbs.insert(verbs.end(), {S::PathVerb::MoveTo, S::PathVerb::LineTo});
    points.insert(points.end(), {-5, y, 5, y});
  }
  for (double x : {0, 1, 2, 3, 4, -1, -2, -3, -4}) {
    verbs.insert(verbs.end(), {S::PathVerb::MoveTo, S::PathVerb::LineTo});
    points.insert(points.end(), {x, -3, x, 3});
  }
  const auto n = s.path(parent, path_data(verbs, points));
  s.base(n, P::StrokeWidth, constant({0.04}));
  return n;
}

TEST(RangeLattice, ABoxReadUnderAMovingCameraIsLevelZerosBox) {
  // The lines drawn depend on the view; a box read answers the constant read path, as if
  // the lattice did not follow the view, carried by the view group's transform.
  for (bool follows : {false, true}) {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::StrokeScale, expr({abs(self_scale_x(s, view)).id}));  // as the SDK's camera writes it
    const auto l = lattice(s, view, follows);
    const auto still = s.frames(5), move = s.frames(10);
    s.t().root = s.seq({still, move, s.frames(2)});
    s.tween(view, P::Translation, move, constant({0, 0, 0}), constant({2, 1, 0}));
    s.tween(view, P::Scale, move, constant({1, 1, 1}), constant({3, 3, 1}));
    Subject t(s);
    ASSERT_TRUE(t.ok());
    ir::Diagnostics d;
    const auto b = t.r->box(l, 0, s.frame, d);
    ASSERT_TRUE(b && !b->empty) << messages(d);
    EXPECT_EQ(b->min(), (std::array<double, 2>{-5, -3})) << follows;
    EXPECT_EQ(b->max(), (std::array<double, 2>{5, 3})) << follows;
    EXPECT_TRUE(t.r->box(l, 0, 17 * s.frame, d)) << messages(d);  // over the move too
    // Every answer the evaluator gives is enclosed (its footprints are refused: the next test).
    Tally tally;
    t.check(follows ? "a following lattice under a moving camera" : "a lattice under a moving camera", tally);
    EXPECT_GT(tally.instants, 0u);
  }
}

TEST(RangeLattice, AnObstacleWithNoViewIsDecidedAsAPathOfItsLines) {
  Package s;
  const auto l = lattice(s, 0);
  const auto p = lattice_as_path(s, 0);
  s.t().root = s.frames(5);
  Subject t(s);
  ASSERT_TRUE(t.ok());
  ir::Diagnostics d;
  const auto a = t.r->footprint(l, 0, s.frame, d), b = t.r->footprint(p, 0, s.frame, d);
  ASSERT_TRUE(a && b) << messages(d);
  ASSERT_EQ(a->size(), b->size());
  ASSERT_FALSE(a->empty());
  for (std::size_t i = 0; i < a->size(); ++i) {
    EXPECT_EQ((*a)[i].min, (*b)[i].min) << i;
    EXPECT_EQ((*a)[i].max, (*b)[i].max) << i;
    EXPECT_EQ((*a)[i].may_jump, (*b)[i].may_jump) << i;
  }
}

TEST(RangeLattice, AnObstacleUnderAViewIsRefusedAndTakingItOffBuilds) {
  // Refused for the node listed: "it" when the lattice is the obstacle, the listed node's
  // name when the lattice is a member of it. The remedy as worded: the avoider's
  // obstacles without the plane, whose other members' footprint answers.
  for (bool marked : {true, false}) {
    Package s;
    const auto view = s.group();
    if (marked) {
      s.pkg->composition->view_group = view;
      s.base(view, P::StrokeScale, expr({abs(self_scale_x(s, view)).id}));  // as the SDK's camera writes it
    }
    S::NodeKindUnion g;
    g.Set(S::GroupT{});
    const auto plane = s.add(std::move(g), view, "NumberPlane");
    const auto l = lattice(s, plane, !marked);  // not marked: it follows the view
    const auto sq = s.path(view, unit_square());
    s.base(sq, P::StrokeWidth, constant({0.1}));
    const auto move = s.frames(10);
    s.t().root = s.seq({move, s.frames(2)});
    s.tween(view, P::Scale, move, constant({1, 1, 1}), constant({4, 4, 1}));
    Subject t(s);
    ASSERT_TRUE(t.ok());
    const std::int64_t f = s.frame;
    auto own = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(l, 0, f, d)); });
    EXPECT_TRUE(says(own, "LAYOUT_UNSUPPORTED", {"LatticeLines", "take it off the avoider's obstacles"}))
        << messages(own);
    auto listed = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(plane, 0, f, d)); });
    EXPECT_TRUE(says(listed, "LAYOUT_UNSUPPORTED", {"take NumberPlane (node 2) off the avoider's obstacles"}))
        << messages(listed);
    ir::Diagnostics d;
    const auto rest = t.r->footprint(sq, 0, f, d);
    ASSERT_TRUE(rest && !rest->empty()) << messages(d);
    // A box read of the plane still answers (the constant branch).
    EXPECT_TRUE(t.r->box(plane, 0, f, d)) << messages(d);
  }
}

TEST(RangeLattice, AHiddenMemberAsksNoFootprint) {
  // V8's rule: the lattice branch asks visible(), so its own Visible at 0, a Visible
  // track at 0 over the range, and a hidden ancestor each leave the plane's other
  // members to decide; where it may show, it is refused.
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({abs(self_scale_x(s, view)).id}));  // as the SDK's camera writes it
  S::NodeKindUnion g;
  g.Set(S::GroupT{});
  const auto plane = s.add(std::move(g), view, "NumberPlane");
  const auto own = lattice(s, plane);
  s.base(own, P::Visible, constant({0}));
  const auto later = lattice(s, plane);
  s.base(later, P::Visible, constant({0}));
  const auto hider = s.group(plane);
  s.base(hider, P::Visible, constant({0}));
  lattice(s, hider);
  const auto fixed = lattice_as_path(s, plane);
  const auto first = s.frames(5), shown = s.frames(5);
  s.t().root = s.seq({first, shown});
  s.tween(later, P::Visible, shown, constant({1}), constant({1}));
  s.tween(view, P::Scale, first, constant({1, 1, 1}), constant({2, 2, 1}));
  Subject t(s);
  ASSERT_TRUE(t.ok());
  const std::int64_t f = s.frame;
  ir::Diagnostics d;
  const auto plane_fp = t.r->footprint(plane, 0, 5 * f, d), lines = t.r->footprint(fixed, 0, 5 * f, d);
  ASSERT_TRUE(plane_fp && lines) << messages(d);
  ASSERT_EQ(plane_fp->size(), lines->size());
  for (std::size_t i = 0; i < lines->size(); ++i) EXPECT_EQ((*plane_fp)[i].node, fixed);
  auto refused = refusal([&](ir::Diagnostics& d) { return bool(t.r->footprint(plane, 5 * f, 10 * f, d)); });
  EXPECT_TRUE(says(refused, "LAYOUT_UNSUPPORTED", {"take NumberPlane (node 2) off the avoider's obstacles"}))
      << messages(refused);
}

}  // namespace
}  // namespace palladion::eval::test
