// The step stage (C3 AD13, step_bake.h) on packages built through K1's stages: C1's
// properties 1 (every sample equals what evaluation of the finished package gives where the
// rule takes its reads), 2 (the bytes do not depend on the thread count nor on the order a
// group's clips run in), 3 (a) (the stage's evaluation steps are frames times the plan, not the
// scene), 5 (a value that is not finite is refused at its clip's first such frame) and 6 (the
// arithmetic-only fixture of the cross-host statement); the defect a misread makes; and the
// refusals around the stage (5, 6, 7).
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "../src/scene_impl.h"
#include "hand_glyphs.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/range.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/step_bake.h"
#include "palladion/ir/hash.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// A scene of step clips: spans placed by their first frame, trackers and reads.
struct Steps {
  Package s;
  Steps() = default;
  explicit Steps(std::int64_t fps) : s(fps) {}
  std::vector<std::uint32_t> roots;
  std::optional<HandEquation> glyphs;  // typeset by hand when set

  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = length == 0 ? s.elastic(0) : s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
  }
  std::uint32_t tracker(double v = 0) {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto n = s.add(std::move(k), 0, "Tracker");
    s.base(n, P::Value, constant({v, 0}));
    return n;
  }
  std::uint32_t read_index(std::uint32_t node, P property = P::Value, std::uint32_t component = 0,
                           bool captured = false, S::ReadChannel channel = S::ReadChannel::Property) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node;
    r->channel = channel;
    r->property = property;
    r->component = component;
    r->captured = captured;
    s.pkg->composition->reads.push_back(std::move(r));
    return std::uint32_t(s.pkg->composition->reads.size() - 1);
  }
  E read(std::uint32_t index) { return s.b.read(index); }
  /// A Morph under `parent` between two unit squares at the root (made first), its progress
  /// tweened over `iv`: its bake is made after the step stage.
  std::uint32_t morph(std::uint32_t parent, std::uint32_t iv) {
    const auto from = s.path(0, unit_square()), to = s.path(0, unit_square());
    S::MorphT m;
    m.source = from;
    m.target = to;
    m.interval = iv;
    S::Path2DT path;
    path.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    const auto n = s.add(std::move(k), parent, "Morph");
    s.tween(n, P::MorphProgress, iv, constant({0}), constant({1}));
    return n;
  }
  /// A tracker's value set to `v` (its first component; the second 0), in place of its own.
  void value(std::uint32_t node, E v) {
    auto& props = s.pkg->composition->nodes[node]->properties;
    std::erase_if(props, [](const auto& p) { return p->id == P::Value; });
    s.base(node, P::Value, expr({v.id, c(0).id}));
  }
  E p(std::uint32_t i) { return s.b.param(i); }
  E c(double v) { return s.b.constant(v); }
  std::uint32_t track(std::uint32_t node, P property) {
    auto& tracks = s.pkg->composition->tracks;
    for (std::uint32_t t = 0; t < tracks.size(); ++t)
      if (tracks[t]->node == node && tracks[t]->property == property) return t;
    ADD_FAILURE() << "no track";
    return 0;
  }
  /// A tracker's value stepped: its first component `f`, its second kept.
  std::uint32_t value_step(std::uint32_t node, std::uint32_t iv, E f, std::uint32_t order) {
    return s.step(node, P::Value, iv, {f.id, p(2).id}, order);
  }
};

/// The stages up to the bakes, then `rest` (the build's or a test's), as the daemon orders
/// them: a hand typeset after validation.
std::optional<ir::PackageBuild> staged(Steps& f, const std::vector<std::uint8_t>& wire, ir::Diagnostics& d) {
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb || !ir::validate_stage(*pb, d)) return std::nullopt;
  if (f.glyphs) f.glyphs->typeset(*pb);
  if (!ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d)) return std::nullopt;
  return pb;
}

/// The whole build at `threads`; nothing, with the diagnostics, when it refuses.
std::optional<ir::BuiltPackage> build_steps(Steps& f, ir::Diagnostics& d, unsigned threads = 0) {
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = staged(f, wire, d);
  if (!pb || !ir::bake_stage(*pb, d, threads) || !ir::entity_stage(*pb, d)) return std::nullopt;
  return pb->finish(d);
}

std::unique_ptr<Built> built_of(ir::BuiltPackage b) {
  ir::Diagnostics d;
  auto out = std::make_unique<Built>();
  out->file = std::move(b.file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  EXPECT_TRUE(out->container) << messages(d);
  return out->container ? std::move(out) : nullptr;
}

std::unique_ptr<Built> must_build(Steps& f) {
  ir::Diagnostics d;
  auto b = build_steps(f, d);
  EXPECT_TRUE(b) << messages(d);
  return b ? built_of(std::move(*b)) : nullptr;
}

/// The package as the step stage sees it: the springs baked, no StepClip yet.
std::unique_ptr<Built> before_steps(Steps& f) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = staged(f, wire, d);
  EXPECT_TRUE(pb) << messages(d);
  if (!pb) return nullptr;
  auto so_far = pb->closed_so_far(d);
  EXPECT_TRUE(so_far) << messages(d);
  return so_far ? built_of(std::move(*so_far)) : nullptr;
}

std::optional<SceneEvaluator> stage_evaluator(const Built& b) {
  ir::Diagnostics d;
  EvaluatorOptions o;
  o.defer_missing_bakes = true;
  o.step_stage = true;
  auto e = SceneEvaluator::create(*b.container, d, o);
  EXPECT_TRUE(e) << messages(d);
  return e;
}

bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// A step clip's samples in a built package.
std::vector<double> samples_of(const Built& b, std::uint32_t track, std::uint32_t clip) {
  const S::ScenePackage& pkg = *b.container->package();
  const auto* rows = pkg.baked() ? pkg.baked()->tracks() : nullptr;
  for (std::uint32_t k = 0; rows && k < rows->size(); ++k)
    if (const S::BakedTrack* row = rows->Get(k); row->track() == track && row->clip() == clip) {
      const auto bytes = b.container->resource(row->data()->index());
      const auto* data = flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
      EXPECT_EQ(data->derivatives() ? data->derivatives()->size() : 0u, 0u);
      return {data->values()->begin(), data->values()->end()};
    }
  ADD_FAILURE() << "no bake for track " << track << " clip " << clip;
  return {};
}

/// What a scene states of one step clip: each live read of its step, and whether the rule
/// (step_bake.h) takes it at the previous frame.
struct Expect {
  std::uint32_t track = 0, clip = 0;
  std::vector<std::pair<std::uint32_t, bool>> reads;
};

/// C1's property 1 for one clip: every sample s_j, j = 1..N, recomputed by a public
/// SceneEvaluator on the finished package, its step evaluated on s_{j-1} with each live read
/// taken where `x` says (evaluate() at frame k or k - 1; at the clip's end, evaluate_in(end,
/// LeftLimit) for a read taken there) and its captured reads from evaluate_in(start,
/// StepsApplied), bit for bit; and evaluation itself gives s_j at frame f0 + j for j < N and
/// s_N in the left limit of the clip's end (a Rotation at unit length, as evaluation applies it).
void samples_equal_evaluation(const Built& b, const Expect& x) {
  SCOPED_TRACE("track " + std::to_string(x.track) + " clip " + std::to_string(x.clip));
  auto e = evaluator(b);
  ASSERT_TRUE(e);
  const S::ScenePackage& pkg = *b.container->package();
  const S::Composition& comp = *pkg.composition();
  const S::Track& tr = *comp.tracks()->Get(x.track);
  const S::Clip& cl = *tr.clips()->Get(x.clip);
  const S::SolvedInterval& span = *pkg.baked()->solved()->Get(cl.interval());
  const std::int64_t f0 = span.start(), f1 = span.end(), n = f1 - f0;
  const std::uint32_t dims = property_info(tr.property())->components;
  const std::vector<double> v = samples_of(b, x.track, x.clip);
  ASSERT_EQ(v.size(), std::size_t(n + 1) * dims);
  const Graph graph = from_schema(comp.expr());
  const auto* outs = cl.content_as_StepClip()->step()->outputs();
  const std::vector<std::uint32_t> outputs(outs->begin(), outs->end());
  std::string error;
  const auto program = Program::compile(graph, outputs, 3 + dims, error);
  ASSERT_TRUE(program) << error;
  const auto& grid = e->grid();
  const std::int64_t F = grid.frame_start(1);
  const auto* reads = comp.reads();
  auto value = [&](const EvaluatedScene& sc, std::uint32_t r) {
    const S::Read& rd = *reads->Get(r);
    if (rd.channel() == S::ReadChannel::World) return sc.nodes[rd.node()].world[rd.component()];
    return sc.nodes[rd.node()].properties[std::size_t(rd.property())][rd.component()];
  };
  std::vector<double> taken(reads ? reads->size() : 0, 0.0);
  ir::Diagnostics quiet;
  const EvaluatedScene at_start = e->evaluate_in(grid.frame_start(f0), InstantState::StepsApplied, quiet);
  std::size_t live = 0;
  for (std::uint32_t r : reads_of(graph, outputs)) {
    if (reads->Get(r)->captured()) {
      taken[r] = value(at_start, r);
      continue;
    }
    ++live;
    ASSERT_TRUE(std::any_of(x.reads.begin(), x.reads.end(), [&](const auto& q) { return q.first == r; }))
        << "read " << r << " is not stated";
  }
  ASSERT_EQ(live, x.reads.size());
  for (std::int64_t j = 1; j <= n; ++j) {
    const std::int64_t k = f0 + j;
    const EvaluatedScene now = j < n ? e->evaluate(grid.frame_start(k))
                                     : e->evaluate_in(grid.frame_start(k), InstantState::LeftLimit, quiet);
    const EvaluatedScene before = e->evaluate(grid.frame_start(k - 1));
    for (const auto& [r, previous] : x.reads) taken[r] = value(previous ? before : now, r);
    const std::int64_t local = grid.frame_start(k) - grid.frame_start(f0);
    double params[7] = {double(local) / double(grid.frame_start(f1) - grid.frame_start(f0))};
    for (std::uint32_t c = 0; c < dims; ++c) params[1 + c] = v[std::size_t(j - 1) * dims + c];
    params[1 + dims] = FrameGrid::seconds(local);
    params[2 + dims] = FrameGrid::seconds(F);
    std::array<double, 4> out{};
    program->evaluate(Point{FrameGrid::seconds(grid.frame_start(k)),
                            std::span<const double>(params, 3 + dims), taken},
                      std::span<double>(out.data(), dims));
    for (std::uint32_t c = 0; c < dims; ++c)
      EXPECT_TRUE(same_bits(out[c], v[std::size_t(j) * dims + c]))
          << "sample " << j << " component " << c << ": recomputed " << out[c] << ", baked "
          << v[std::size_t(j) * dims + c];
  }
  auto shown = [&](std::int64_t j) {
    std::array<double, 4> s{};
    for (std::uint32_t c = 0; c < dims; ++c) s[c] = v[std::size_t(j) * dims + c];
    return tr.property() == P::Rotation ? unit_quaternion(s) : s;
  };
  for (std::int64_t j = 0; j <= n; ++j) {
    const EvaluatedScene sc = j < n ? e->evaluate(grid.frame_start(f0 + j))
                                    : e->evaluate_in(grid.frame_start(f1), InstantState::LeftLimit, quiet);
    const auto want = shown(j);
    for (std::uint32_t c = 0; c < dims; ++c)
      EXPECT_TRUE(same_bits(sc.nodes[tr.node()].properties[std::size_t(tr.property())][c], want[c]))
          << "evaluated at sample " << j << " component " << c;
  }
  EXPECT_TRUE(quiet.items().empty()) << messages(quiet);
}

// ------------------------------------------------------------------ the scenes of property 1

struct StepScene {
  std::string name;
  std::function<std::vector<Expect>(Steps&)> make;
  /// After the build: what the scene states besides property 1 (a start's value).
  std::function<void(Steps&, const Built&)> also = {};
};

std::vector<StepScene> scenes() {
  std::vector<StepScene> out;
  out.push_back({"a step reading a tweened tracker", [](Steps& f) {
                   const auto t = f.tracker(), x = f.tracker(0.5);
                   f.s.tween(t, P::Value, f.span(0, 24), constant({0, 0}), constant({3, 0}));
                   const auto r = f.read_index(t);
                   const auto c = f.value_step(x, f.span(2, 12), f.p(1) + f.read(r) * f.p(4), 0);
                   f.finish(30);
                   return std::vector<Expect>{{f.track(x, P::Value), c, {{r, false}}}};
                 }});
  // Two clips that read each other: as one updater's writes (a tie, the mutual update), and
  // at different orders both ways.
  for (const auto& [name, oa, ob] : {std::tuple("a tie group of two: the mutual update", 5u, 5u),
                                     std::tuple("the two at different orders, the first earlier", 1u, 2u),
                                     std::tuple("the two at different orders, the second earlier", 2u, 1u)}) {
    out.push_back({name, [oa = oa, ob = ob](Steps& f) {
                     const auto a = f.tracker(1), b = f.tracker(0);
                     const auto ra = f.read_index(a), rb = f.read_index(b);
                     const auto iv = f.span(1, 16);
                     const auto ca = f.value_step(a, iv, f.p(1) + f.read(rb) * f.p(4) * 3.0, oa);
                     const auto cb = f.value_step(b, iv, f.p(1) - f.read(ra) * f.p(4) * 3.0, ob);
                     f.finish(20);
                     return std::vector<Expect>{{f.track(a, P::Value), ca, {{rb, !(ob < oa)}}},
                                                {f.track(b, P::Value), cb, {{ra, !(oa < ob)}}}};
                   }});
  }
  out.push_back({"the shadow copy: a copy of the old value beside the new one", [](Steps& f) {
                   const auto s = f.tracker(1), t = f.tracker(0), copy = f.tracker(), x = f.tracker();
                   const auto rs = f.read_index(s), rt = f.read_index(t), rc = f.read_index(copy);
                   const auto iv = f.span(0, 14);
                   const auto cs = f.value_step(s, iv, f.p(1) + f.read(rt) * f.p(4), 2);
                   const auto ct = f.value_step(t, iv, f.p(1) - f.read(rs) * f.p(4), 2);
                   const auto cc = f.value_step(copy, iv, f.read(rs), 1);  // the old s
                   const auto cx = f.value_step(x, iv, f.p(1) + (f.read(rs) - f.read(rc)), 3);
                   f.finish(16);
                   return std::vector<Expect>{{f.track(s, P::Value), cs, {{rt, true}}},
                                              {f.track(t, P::Value), ct, {{rs, true}}},
                                              {f.track(copy, P::Value), cc, {{rs, true}}},
                                              {f.track(x, P::Value), cx, {{rs, false}, {rc, false}}}};
                 }});
  // Reads of untracked properties computed from stepped values: from an earlier one (this
  // frame), from a later one (the previous), from one earlier and one later (whole, at the
  // previous), and through a `where` whose untaken branch reaches a later one (the previous).
  out.push_back({"a read of an untracked value computed from an earlier, and from a later, stepped value",
                 [](Steps& f) {
                   const auto a = f.tracker(), late = f.tracker(), u = f.tracker(), u2 = f.tracker(), b = f.tracker();
                   const auto iv = f.span(2, 10);
                   const auto ra = f.read_index(a), rl = f.read_index(late);
                   const auto ca = f.value_step(a, iv, f.p(1) + f.p(4), 0);
                   const auto cl = f.value_step(late, iv, f.p(1) + f.p(4) * 2.0, 3);
                   f.value(u, f.read(ra) * 2.0);
                   f.value(u2, f.read(rl) * 2.0);
                   const auto ru = f.read_index(u), ru2 = f.read_index(u2);
                   const auto cb = f.value_step(b, iv, f.p(1) + f.read(ru) - f.read(ru2), 1);
                   f.finish(14);
                   return std::vector<Expect>{{f.track(a, P::Value), ca, {}},
                                              {f.track(late, P::Value), cl, {}},
                                              {f.track(b, P::Value), cb, {{ru, false}, {ru2, true}}}};
                 }});
  out.push_back({"a read computed from one earlier and one later stepped value, taken whole at the previous frame",
                 [](Steps& f) {
                   const auto a = f.tracker(), late = f.tracker(), u = f.tracker(), b = f.tracker();
                   const auto iv = f.span(2, 10);
                   const auto ra = f.read_index(a), rl = f.read_index(late);
                   const auto ca = f.value_step(a, iv, f.p(1) + f.p(4), 0);
                   const auto cl = f.value_step(late, iv, f.p(1) + f.p(4) * 2.0, 3);
                   f.value(u, f.read(ra) + f.read(rl));
                   const auto ru = f.read_index(u);
                   const auto cb = f.value_step(b, iv, f.p(1) + f.read(ru), 1);
                   f.finish(14);
                   return std::vector<Expect>{{f.track(a, P::Value), ca, {}},
                                              {f.track(late, P::Value), cl, {}},
                                              {f.track(b, P::Value), cb, {{ru, true}}}};
                 }});
  out.push_back({"a read whose untaken where branch reaches a later clip, taken at the previous frame by reach",
                 [](Steps& f) {
                   const auto a = f.tracker(), late = f.tracker(), u = f.tracker(), b = f.tracker();
                   const auto iv = f.span(2, 10);
                   const auto ra = f.read_index(a), rl = f.read_index(late);
                   const auto ca = f.value_step(a, iv, f.p(1) + f.p(4), 0);
                   const auto cl = f.value_step(late, iv, f.p(1) + f.p(4) * 2.0, 3);
                   const E never = lt(f.s.b.time(), f.c(-1));
                   f.value(u, select(never, f.read(rl), f.read(ra)));
                   const auto ru = f.read_index(u);
                   const auto cb = f.value_step(b, iv, f.p(1) + f.read(ru), 1);
                   f.finish(14);
                   return std::vector<Expect>{{f.track(a, P::Value), ca, {}},
                                              {f.track(late, P::Value), cl, {}},
                                              {f.track(b, P::Value), cb, {{ru, true}}}};
                 }});
  out.push_back({"a seam of two step clips, read across it",
                 [](Steps& f) {
                   const auto x = f.tracker(0.25), y = f.tracker();
                   const auto rx = f.read_index(x);
                   const auto c1 = f.value_step(x, f.span(0, 10), f.p(1) + f.p(4), 0);
                   const auto c2 = f.value_step(x, f.span(10, 10), f.p(1) * 0.5 + f.p(4), 0);
                   const auto cy = f.value_step(y, f.span(5, 10), f.p(1) + f.read(rx), 1);
                   f.finish(24);
                   return std::vector<Expect>{{f.track(x, P::Value), c1, {}},
                                              {f.track(x, P::Value), c2, {}},
                                              {f.track(y, P::Value), cy, {{rx, false}}}};
                 },
                 [](Steps& f, const Built& b) {
                   const auto t = f.track(1, P::Value);
                   const auto first = samples_of(b, t, 0), second = samples_of(b, t, 1);
                   ASSERT_TRUE(first.size() >= 2 && !second.empty());
                   EXPECT_TRUE(same_bits(second[0], first[first.size() - 2]));  // starts from v[N]
                 }});
  out.push_back({"a capture at the start",
                 [](Steps& f) {
                   const auto t = f.tracker(), x = f.tracker();
                   f.s.tween(t, P::Value, f.span(0, 24), constant({0, 0}), constant({3, 0}));
                   const auto cap = f.read_index(t, P::Value, 0, true);
                   const auto cx = f.value_step(x, f.span(5, 10), f.p(1) + f.read(cap) * f.p(4), 0);
                   f.finish(26);
                   return std::vector<Expect>{{f.track(x, P::Value), cx, {}}};
                 }});
  out.push_back({"a Visible, a Choice and a Rotation clip",
                 [](Steps& f) {
                   f.glyphs = three_items(f.s, false);
                   S::GlyphT g;
                   g.source_start = 0;
                   g.source_end = 1;
                   for (std::uint32_t k = 1; k < 3; ++k) g.alternates.emplace_back(k, k + 1, 0, 0xFFFFFFFFu);
                   S::NodeKindUnion u;
                   u.Set(std::move(g));
                   const auto slot = f.s.add(std::move(u), f.glyphs->node, "Glyph");
                   f.s.pkg->composition->nodes[slot]->key = "slot";
                   f.s.base(slot, P::FillOpacity, constant({1}));
                   f.glyphs->glyphs = {slot};
                   const auto blink = f.s.path(0, unit_square());
                   const auto spin = f.s.path(0, unit_square());
                   const auto iv = f.span(1, 12);
                   const auto cv = f.s.step(blink, P::Visible, iv, {(1.0 - f.p(1)).id});
                   const auto cc =
                       f.s.step(slot, P::Choice, iv, {select(lt(f.p(1), f.c(1.5)), f.p(1) + 1.0, f.c(0)).id});
                   const double s = std::sin(0.3), c = std::cos(0.3);  // a turn about z, by arithmetic
                   const E x = f.p(1), y = f.p(2), z = f.p(3), w = f.p(4);
                   const auto cr = f.s.step(spin, P::Rotation, iv,
                                            {(x * c + y * s).id, (y * c - x * s).id, (z * c + w * s).id,
                                             (w * c - z * s).id});
                   f.finish(16);
                   return std::vector<Expect>{{f.track(blink, P::Visible), cv, {}},
                                              {f.track(slot, P::Choice), cc, {}},
                                              {f.track(spin, P::Rotation), cr, {}}};
                 }});
  // Refusal 7 reaches the stepped node and what its step reads, not a group's children: the
  // group's samples never touch its morph child, whose bake is made after this stage.
  out.push_back({"a step clip on a group that holds a morph",
                 [](Steps& f) {
                   const auto t = f.tracker();
                   f.s.tween(t, P::Value, f.span(0, 16), constant({0, 0}), constant({2, 0}));
                   const auto g = f.s.group(0);
                   f.morph(g, f.span(0, 16));
                   const auto r = f.read_index(t);
                   const auto c = f.s.step(g, P::Translation, f.span(1, 12),
                                           {(f.p(1) + f.read(r) * f.p(5)).id, (f.p(2) + f.p(5)).id, f.p(3).id});
                   f.finish(18);
                   return std::vector<Expect>{{f.track(g, P::Translation), c, {{r, false}}}};
                 }});
  // Section 6's start fixtures: what the second step starts from.
  enum class Between { Tween, Released, Set, Gap };
  for (const auto& [name, between] : {std::pair("step, tween, step", Between::Tween),
                                      std::pair("step, released clip, step", Between::Released),
                                      std::pair("step, an instant set at the boundary, step", Between::Set),
                                      std::pair("step, a gap, step", Between::Gap)}) {
    out.push_back({std::string("start fixture: ") + name,
                   [between = between](Steps& f) {
                     const auto x = f.tracker(1);
                     const auto c1 = f.value_step(x, f.span(0, 6), f.p(1) + f.p(4), 0);
                     std::int64_t second = 10;
                     if (between == Between::Tween) {
                       f.s.tween(x, P::Value, f.span(6, 4), constant({2, 0}), constant({5, 0}));
                     } else if (between == Between::Released) {
                       f.s.tween(x, P::Value, f.span(6, 4), constant({2, 0}), constant({7, 0}));
                       f.s.pkg->composition->tracks.back()->clips.back()->release = true;
                     } else if (between == Between::Set) {
                       f.s.tween(x, P::Value, f.span(6, 0), constant({9, 0}), constant({9, 0}));
                       second = 6;
                     }
                     const auto c2 = f.value_step(x, f.span(second, 6), f.p(1) * 2.0, 0);
                     f.finish(20);
                     return std::vector<Expect>{{f.track(x, P::Value), c1, {}}, {f.track(x, P::Value), c2, {}}};
                   },
                   [between = between](Steps& f, const Built& b) {
                     const auto t = f.track(1, P::Value);
                     const std::vector<double> first = samples_of(b, t, 0);
                     ASSERT_GE(first.size(), 2u);
                     const double end = first[first.size() - 2];
                     const std::uint32_t c2 = between == Between::Tween || between == Between::Released ? 2 : 1;
                     const std::vector<double> second = samples_of(b, t, between == Between::Set ? 2 : c2);
                     ASSERT_FALSE(second.empty());
                     const double start = second[0];
                     const double want = between == Between::Tween ? 5 : between == Between::Set ? 9 : end;
                     EXPECT_TRUE(same_bits(start, want)) << start << " " << want;
                   }});
  }
  return out;
}

TEST(StepBake, SamplesEqualEvaluation) {
  for (const StepScene& scene : scenes()) {
    SCOPED_TRACE(scene.name);
    Steps f;
    const std::vector<Expect> expects = scene.make(f);
    auto b = must_build(f);
    if (!b) continue;  // must_build reported it; the other scenes still run
    for (const Expect& x : expects) samples_equal_evaluation(*b, x);
    if (scene.also) scene.also(f, *b);
  }
}

TEST(StepBake, ATieGroupReadsEachOthersOldValues) {
  // The mutual update by hand: a += 3 b dt and b -= 3 a dt from the same old pair, as the tie
  // states; at different orders the later one reads the earlier one's new value.
  for (const auto& [oa, ob] : {std::pair(5u, 5u), std::pair(1u, 2u)}) {
    Steps f;
    const auto a = f.tracker(1), b = f.tracker(0);
    const auto ra = f.read_index(a), rb = f.read_index(b);
    const auto iv = f.span(0, 8);
    f.value_step(a, iv, f.p(1) + f.read(rb) * f.p(4) * 3.0, oa);
    f.value_step(b, iv, f.p(1) - f.read(ra) * f.p(4) * 3.0, ob);
    f.finish(10);
    auto built = must_build(f);
    ASSERT_TRUE(built);
    const auto va = samples_of(*built, 0, 0), vb = samples_of(*built, 1, 0);
    ASSERT_TRUE(va.size() == 18 && vb.size() == 18);
    double x = 1, y = 0;
    const double dt = FrameGrid::seconds(f.s.frame);
    for (int j = 1; j <= 8; ++j) {
      const double nx = x + y * dt * 3.0;
      const double ny = y - (oa == ob ? x : nx) * dt * 3.0;
      x = nx;
      y = ny;
      EXPECT_TRUE(same_bits(va[std::size_t(j) * 2], x)) << j;
      EXPECT_TRUE(same_bits(vb[std::size_t(j) * 2], y)) << j;
    }
  }
}

TEST(StepBake, ClipsThatShareALoopTakeWhatItGivesEachOfThem) {
  // Three clips step by one loop over what the first two were: worked out once for those two, and by itself for the third, whose
  // step reads its own value before. The fourth begins later, where the loop has another elapsed time.
  Steps f;
  const auto a = f.tracker(1), b = f.tracker(0), c = f.tracker(2), late = f.tracker(0);
  const E ra = f.read(f.read_index(a)), rb = f.read(f.read_index(b));
  const auto turns = f.s.b.loop(5, {ra, rb}, [&](E k, std::span<const E> s) -> std::vector<E> {
    return {s[0] + s[1] * f.p(4) * 3.0, s[1] - s[0] * f.p(4) * 3.0 + k * f.p(3)};
  });
  const auto iv = f.span(0, 8), then = f.span(3, 5);
  const std::uint32_t none = f.c(0).id;
  f.s.step(a, P::Value, iv, {turns[0].id, none}, 1);
  f.s.step(b, P::Value, iv, {turns[1].id, none}, 1);
  f.value_step(c, iv, f.p(1) + turns[0], 1);
  f.s.step(late, P::Value, then, {turns[1].id, none}, 1);
  f.finish(10);
  auto built = must_build(f);
  ASSERT_TRUE(built);
  const auto va = samples_of(*built, 0, 0), vb = samples_of(*built, 1, 0), vc = samples_of(*built, 2, 0), vl = samples_of(*built, 3, 0);
  ASSERT_TRUE(va.size() == 18 && vb.size() == 18 && vc.size() == 18 && vl.size() == 12);
  const double dt = FrameGrid::seconds(f.s.frame);
  const auto turned = [&](double x, double y, double elapsed) {
    for (int k = 0; k < 5; ++k) std::tie(x, y) = std::pair(x + y * dt * 3.0, y - x * dt * 3.0 + k * elapsed);
    return std::pair(x, y);
  };
  double x = 1, y = 0, z = 2;
  for (int j = 1; j <= 8; ++j) {
    const auto [nx, ny] = turned(x, y, FrameGrid::seconds(j * f.s.frame));
    if (j > 3) EXPECT_TRUE(same_bits(vl[std::size_t(j - 3) * 2], turned(x, y, FrameGrid::seconds((j - 3) * f.s.frame)).second)) << j;
    x = nx, y = ny, z = z + nx;
    EXPECT_TRUE(same_bits(va[std::size_t(j) * 2], x) && same_bits(vb[std::size_t(j) * 2], y) && same_bits(vc[std::size_t(j) * 2], z)) << j;
  }
}

// ------------------------------------------------------------------ the defect

TEST(StepBake, UncommittedReadIsDefect) {
  // C1's condition 2: a read the rule takes at the previous frame (a tie's), misclassified by
  // the evaluator's switch to this frame, reaches the other clip's sample before its group is
  // written: the stage fails with row 10's diagnostic, naming the stage, the clip and the frame,
  // and writes nothing. Without the switch the same package bakes.
  auto make = [](Steps& f) {
    const auto a = f.tracker(1), b = f.tracker(0);
    const auto ra = f.read_index(a), rb = f.read_index(b);
    const auto iv = f.span(0, 8);
    f.value_step(a, iv, f.p(1) + f.read(rb) * f.p(4), 5);
    f.value_step(b, iv, f.p(1) - f.read(ra) * f.p(4), 5);
    f.finish(10);
    return rb;
  };
  Steps f;
  const auto rb = make(f);
  auto b = before_steps(f);
  ASSERT_TRUE(b);
  const auto plan = plan_steps(*b->container->package());
  ASSERT_EQ(plan.size(), 2u);
  {
    auto e = stage_evaluator(*b);
    ASSERT_TRUE(e);
    ir::Diagnostics d;
    EXPECT_TRUE(run_step_bakes(*e, plan, d)) << messages(d);
  }
  auto e = stage_evaluator(*b);
  ASSERT_TRUE(e);
  impl_of(*e).step_misread = {true, 0, 0, rb, 3};
  ir::Diagnostics d;
  EXPECT_FALSE(run_step_bakes(*e, plan, d));
  ASSERT_EQ(d.items().size(), 1u) << messages(d);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(std::string(x.code->code), "BUILD_INTERNAL");
  EXPECT_EQ(x.message, "Tracker.value (the node at scene.py:11): the step bake read Tracker (node 2).value at "
                       "frame 3 before the StepClip at scene.py:200 (order 5) had written it: a defect of the engine, "
                       "not of the scene.");
  EXPECT_EQ(x.file, "scene.py");
  EXPECT_EQ(x.line, 200u);
  EXPECT_EQ(x.time_start, f.s.frame * 3);
}

// ------------------------------------------------------------------ property 2

TEST(Build, StepBakeThreads) {
  // C1's property 2: build_package's bytes at 1 and 8 threads, and with each order group run
  // in reverse, over property 1's scenes and one scene of springs, step clips and a morph whose
  // source follows a stepped value, under a stepped group: the .pldn files are byte-equal.
  const std::vector<StepScene> all = scenes();
  std::vector<std::function<void(Steps&)>> makes;
  for (const StepScene& scene : all) makes.push_back([&scene](Steps& f) { (void)scene.make(f); });
  makes.push_back([](Steps& f) {
    const auto x = f.tracker(), y = f.tracker();
    const auto rx = f.read_index(x);
    f.value_step(x, f.span(0, 12), f.p(1) + f.p(4), 0);
    f.value_step(y, f.span(0, 12), f.p(1) + f.read(rx), 0);  // a tie: x at the previous frame
    f.s.spring(f.tracker(), P::Value, f.span(0, 12), constant({1, 0}), 120, 8);
    const auto from = f.s.path(0, unit_square()), to = f.s.path(0, unit_square());
    f.s.step(from, P::Translation, f.span(0, 6), {(f.p(1) + f.p(5)).id, f.p(2).id, f.p(3).id});
    const auto iv = f.span(6, 6);
    S::MorphT m;
    m.source = from;
    m.target = to;
    m.interval = iv;
    S::Path2DT path;
    path.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    const auto g = f.s.group(0);  // a stepped group that holds the morph
    f.s.step(g, P::Translation, f.span(0, 12), {(f.p(1) + f.p(5)).id, f.p(2).id, f.p(3).id}, 1);
    const auto morph = f.s.add(std::move(k), g, "Morph");
    f.s.tween(morph, P::MorphProgress, iv, constant({0}), constant({1}));
    f.finish(14);
  });
  for (std::size_t i = 0; i < makes.size(); ++i) {
    SCOPED_TRACE(i);
    std::vector<std::vector<std::uint8_t>> files;
    for (const auto& [threads, reversed] : {std::pair(1u, false), std::pair(8u, false), std::pair(8u, true)}) {
      Steps f;
      makes[i](f);
      set_step_groups_reversed(reversed);
      ir::Diagnostics d;
      auto b = build_steps(f, d, threads);
      set_step_groups_reversed(false);
      ASSERT_TRUE(b) << messages(d);
      files.push_back(std::move(b->file));
    }
    EXPECT_EQ(files[0], files[1]);
    EXPECT_EQ(files[0], files[2]);
  }
}

// ------------------------------------------------------------------ property 3 (a)

/// One clip of `frames` reading, through a chain of `chain` untracked values, a tweened
/// tracker, among `unrelated` nodes of their own (tweened trackers): the evaluation steps the
/// stage runs.
std::uint64_t steps_for(std::int64_t frames, std::uint32_t chain, std::uint32_t unrelated) {
  Steps f;
  const auto t = f.tracker();
  f.s.tween(t, P::Value, f.span(0, frames + 2), constant({0, 0}), constant({1, 0}));
  std::uint32_t last = t;
  for (std::uint32_t k = 0; k < chain; ++k) {
    const auto n = f.tracker();
    f.value(n, f.read(f.read_index(last)) + 1.0);
    last = n;
  }
  const auto iv = f.span(1, frames);
  const auto other = f.span(0, frames + 2);
  for (std::uint32_t k = 0; k < unrelated; ++k)
    f.s.tween(f.tracker(), P::Value, other, constant({0, 0}), constant({double(k), 0}));
  const auto x = f.tracker();
  f.value_step(x, iv, f.p(1) + f.read(f.read_index(last)) * f.p(4), 0);
  f.finish(frames + 2);
  auto b = before_steps(f);
  EXPECT_TRUE(b);
  if (!b) return 0;
  StepBakeStats stats;
  ir::Diagnostics d;
  EXPECT_TRUE(bake_steps(*b->container, 1, d, &stats)) << messages(d);
  return stats.steps_run;
}

TEST(StepBake, CostIsFramesTimesThePlan) {
  // C1's property 3 (a): the count is the same among 10 unrelated nodes and among 10^4, and is
  // a + b N over N = 100, 200, 400 with b <= 2 (P + 1).
  constexpr std::uint32_t kChain = 4;
  EXPECT_EQ(steps_for(100, kChain, 10), steps_for(100, kChain, 10000));
  const std::uint64_t c100 = steps_for(100, kChain, 10), c200 = steps_for(200, kChain, 10),
                      c400 = steps_for(400, kChain, 10);
  ASSERT_GT(c200, c100);
  const std::uint64_t b = (c200 - c100) / 100;
  EXPECT_EQ(c200 - c100, b * 100);
  EXPECT_EQ(c400 - c200, b * 200);
  EXPECT_LE(b, 2 * (kChain + 1));
  RecordProperty("steps_per_frame", std::to_string(b));
  RecordProperty("steps_fixed", std::to_string(c100 - 100 * b));
}

// ------------------------------------------------------------------ property 5: refusal 2

TEST(StepBake, NotFinite) {
  // One diagnostic per clip, at its first bad frame: the code, the clip's file and line,
  // time_start and the frame in the message; no bake written. Each case rebuilt with the fix
  // (the recurrence bounded) bakes.
  struct Case {
    std::string name;
    std::function<void(Steps&, bool)> make;
    std::string message;
    std::int64_t frame;
  };
  const std::vector<Case> cases = {
      {"v * v from 2",
       [](Steps& f, bool fixed) {
         const auto x = f.tracker(2);
         const E sq = f.p(1) * f.p(1);
         f.value_step(x, f.span(3, 12), fixed ? min(sq, f.c(1e300)) : sq, 0);
         f.finish(16);
       },
       "Tracker.value (the node at scene.py:11): the StepClip at scene.py:200 [3, 15) is not finite at "
       "frame 13 (step 10 of 12): component 0 is inf; the value before it was 1.3407807929942597e+154.",
       13},
      {"a division by a tracker a tween takes through 0",
       [](Steps& f, bool fixed) {
         const auto t = f.tracker(), x = f.tracker();
         f.s.tween(t, P::Value, f.span(0, 20), constant({-1, 0}), constant({1, 0}));
         const E d = f.read(f.read_index(t));
         f.value_step(x, f.span(2, 14), f.p(1) + f.p(4) / (fixed ? d + 3.0 : d), 0);
         f.finish(22);
       },
       "Tracker.value (the node at scene.py:12): the StepClip at scene.py:200 [2, 16) is not finite at "
       "frame 10 (step 8 of 14): component 0 is inf; the value before it was -0.43214285714285716.",
       10},
      {"a neighbouring difference that overflows",
       [](Steps& f, bool fixed) {
         const auto x = f.tracker(1);
         const double big = fixed ? 1e307 : 1.5e308;
         f.value_step(x, f.span(0, 6), select(lt(f.p(1), f.c(0)), f.c(big), f.c(-big)), 0);
         f.finish(8);
       },
       "Tracker.value (the node at scene.py:11): the StepClip at scene.py:200 [0, 6) is not finite at "
       "frame 2 (step 2 of 6): component 0 is 1.5e+308; the value before it was -1.5e+308, and the change "
       "between them overflows.",
       2},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    {
      Steps f;
      c.make(f, false);
      ir::Diagnostics d;
      EXPECT_FALSE(build_steps(f, d));
      ASSERT_EQ(d.items().size(), 1u) << messages(d);
      const ir::Diagnostic& x = d.items()[0];
      EXPECT_EQ(std::string(x.code->code), "STEP_NOT_FINITE");
      EXPECT_EQ(x.message, c.message);
      EXPECT_EQ(x.file, "scene.py");
      EXPECT_EQ(x.line, 200u);
      EXPECT_EQ(x.time_start, f.s.frame * c.frame);
    }
    Steps f;
    c.make(f, true);
    ir::Diagnostics d;
    EXPECT_TRUE(build_steps(f, d)) << messages(d);
  }
}

// ------------------------------------------------------------------ refusals around the stage

TEST(StepBake, ASpringThatReadsASteppedValueIsRefused) {
  // Refusal 5, at validation, static over every instant: a spring's target that reads a
  // tracker stepped by a StepClip, or a value that depends on one. (A spring that reads at all
  // is refused beside it until the spring lift; without the step clip only that one remains.)
  for (const bool through : {false, true}) {
    for (const bool stepped : {true, false}) {
      Steps f;
      const auto x = f.tracker(), u = f.tracker(), sp = f.tracker();
      if (stepped) f.value_step(x, f.span(0, 8), f.p(1) + f.p(4), 0);
      f.value(u, f.read(f.read_index(x)) * 2.0);
      const auto r = f.read_index(through ? u : x);
      f.s.spring(sp, P::Value, f.span(0, 8), expr({f.read(r).id, f.c(0).id}), 100, 10);
      f.finish(10);
      ir::Diagnostics d;
      EXPECT_FALSE(build_steps(f, d));
      const std::string want = through ? "track " + std::to_string(stepped ? 1 : 0) +
                                             ", clip 0: the Spring on Tracker (node 3)'s value reads Tracker (node 2), "
                                             "which depends on Tracker (node 1), stepped by a StepClip; springs are "
                                             "baked before step clips, so the spring cannot read it"
                                       : "track " + std::to_string(stepped ? 1 : 0) +
                                             ", clip 0: the Spring on Tracker (node 3)'s value reads Tracker (node 1), "
                                             "stepped by a StepClip; springs are baked before step clips, so the "
                                             "spring cannot read it";
      EXPECT_EQ(messages(d).find(want) != std::string::npos, stepped) << messages(d);
      EXPECT_TRUE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << messages(d);
    }
  }
}

TEST(StepBake, ASpringThatStartsFromAStepClipsEndIsRefused) {
  // Refusal 6, at the track stage: directly, and through a clip that starts from the current
  // value. With the fix the message names (a set between them) it builds.
  for (const int how : {0, 1, 2}) {  // directly, through a from_current() tween, fixed by a set
    Steps f;
    const auto x = f.tracker(1);
    f.value_step(x, f.span(0, 6), f.p(1) + f.p(4), 0);
    std::int64_t at = 6;
    if (how == 1) {
      f.s.tween(x, P::Value, f.span(6, 4), from_current(), constant({3, 0}));
      at = 10;
    } else if (how == 2) {
      f.s.tween(x, P::Value, f.span(6, 0), constant({2, 0}), constant({2, 0}));
    }
    f.s.spring(x, P::Value, f.span(at, 8), constant({0, 0}), 100, 10);
    f.finish(20);
    ir::Diagnostics d;
    const bool ok = bool(build_steps(f, d));
    if (how == 2) {
      EXPECT_TRUE(ok) << messages(d);
      continue;
    }
    EXPECT_FALSE(ok);
    const std::string want =
        how == 0 ? "BAKE_INPUT_UNAVAILABLE: Tracker.value (the node at scene.py:11): the clip at scene.py:201 "
                   "[6, 14), a Spring, starts from the end of the clip at scene.py:200 [0, 6), a StepClip; springs "
                   "are baked before step clips. Set the property between them, or write the motion after the step "
                   "clip as a step clip.\n"
                 : "BAKE_INPUT_UNAVAILABLE: Tracker.value (the node at scene.py:11): the clip at scene.py:202 "
                   "[10, 18), a Spring, starts from the end of the clip at scene.py:200 [0, 6), a StepClip, through "
                   "the clip at scene.py:201 [6, 10); springs are baked before step clips. Set the property between "
                   "them, or write the motion after the step clip as a step clip.\n";
    EXPECT_EQ(messages(d), want);
  }
}

TEST(StepBake, AStepClipThatReachesAMorphIsRefusedBeforeAnyStep) {
  // Refusal 7: a step clip that would reach a Morph (whose bake is made after this stage), named
  // with the chain. Each case on its own scene; with the fix (reading the morph's source
  // instead) it builds.
  enum class How {
    ReadsItsProperty,
    ReadsItsWorld,
    // A World read of the morph's child answered in the morph's frame (Read.frame): a frame is
    // the target or its ancestor, so the target's reach names the morph, once.
    ReadsInItsFrame,
    OnTheMorph,
    ReadsTheBoxOfItsGroup,
    OnANodeThatReadsIt,
    Fix
  };
  for (const How how : {How::ReadsItsProperty, How::ReadsItsWorld, How::ReadsInItsFrame, How::OnTheMorph,
                        How::ReadsTheBoxOfItsGroup, How::OnANodeThatReadsIt, How::Fix}) {
    SCOPED_TRACE(int(how));
    Steps f;
    const bool grouped = how == How::ReadsTheBoxOfItsGroup;
    const auto g = grouped ? f.s.group(0) : 0u;
    const auto iv = f.span(0, 6);
    const auto morph = f.morph(g, iv);
    const auto from = morph - 2;
    const auto x = f.tracker();
    const auto child = how == How::ReadsInItsFrame ? f.s.path(morph, unit_square()) : 0u;
    const std::string at = "Morph (node " + std::to_string(morph) + ")";
    const std::string morph_says = at + " draws a Morph (its Path2D source) that is not baked yet: morphs are "
                                        "baked after this stage\n";
    const std::string tracker = "Tracker (node " + std::to_string(x) + ")";
    std::string want;
    if (how == How::OnTheMorph) {
      f.s.step(morph, P::Translation, f.span(0, 6), {(f.p(1) + f.p(5)).id, f.p(2).id, f.p(3).id});
      want = "BAKE_INPUT_UNAVAILABLE: track 1, clip 0: the StepClip on " + at + ".translation: " + morph_says;
    } else {
      const auto r = how == How::ReadsItsWorld ? f.read_index(morph, P::Translation, 12, false, S::ReadChannel::World)
                     : how == How::ReadsInItsFrame
                         ? f.read_index(child, P::Translation, 12, false, S::ReadChannel::World)
                     : grouped              ? f.read_index(g, P::Translation, 0, false, S::ReadChannel::AnchorBox)
                     : how == How::Fix      ? f.read_index(from, P::Translation, 0)
                                            : f.read_index(morph, P::Translation, 0);
      if (how == How::ReadsInItsFrame) f.s.pkg->composition->reads[r]->frame = morph;
      if (how == How::OnANodeThatReadsIt) f.value(x, f.read(r));  // its start reads the morph
      const E step = how == How::OnANodeThatReadsIt ? f.p(1) + f.p(4) : f.p(1) + f.read(r);
      f.value_step(x, f.span(0, 6), step, 0);
      const std::string head = "BAKE_INPUT_UNAVAILABLE: track 1, clip 0: the StepClip on " + tracker + ".value";
      want = how == How::OnANodeThatReadsIt
                 ? head + ": " + tracker + " reaches a value not baked yet, through " + tracker + " -> " + at + ": " +
                       morph_says
             : grouped ? head + " reads Group (node " + std::to_string(g) + "): " + morph_says
             : how == How::ReadsInItsFrame
                 ? head + " reads Path (node " + std::to_string(child) + "): Path (node " + std::to_string(child) +
                       ") reaches a value not baked yet, through Path (node " + std::to_string(child) + ") -> " + at +
                       ": " + morph_says
                                           : head + " reads " + at + ": " + morph_says;
    }
    f.finish(8);
    ir::Diagnostics d;
    const bool ok = bool(build_steps(f, d));
    if (how == How::Fix) {
      EXPECT_TRUE(ok) << messages(d);
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_EQ(messages(d), want);
  }
}

TEST(StepBake, AStepClipOnAGroupThatHoldsAMorphBuilds) {
  // Refusal 7 takes a node's subtree only for a box read: a step clip on a group with a morph
  // child, and a step that reads such a group's translation or its world, build, and their
  // samples are what evaluation of the finished package gives (property 1).
  enum class How { OnTheGroup, ReadsItsTranslation, ReadsItsWorld };
  for (const How how : {How::OnTheGroup, How::ReadsItsTranslation, How::ReadsItsWorld}) {
    SCOPED_TRACE(int(how));
    Steps f;
    const auto g = f.s.group(0);
    if (how != How::OnTheGroup)  // what the step reads moves
      f.s.tween(g, P::Translation, f.span(0, 16), constant({0, 0, 0}), constant({2, 1, 0}));
    f.morph(g, f.span(0, 16));
    Expect x;
    if (how == How::OnTheGroup) {
      x.clip = f.s.step(g, P::Translation, f.span(4, 8), {(f.p(1) * 0.5 + f.p(5)).id, f.p(2).id, f.p(3).id});
      x.track = f.track(g, P::Translation);
    } else {
      const auto r = how == How::ReadsItsWorld ? f.read_index(g, P::Translation, 12, false, S::ReadChannel::World)
                                               : f.read_index(g, P::Translation, 0);
      const auto t = f.tracker();
      x.clip = f.value_step(t, f.span(2, 10), f.p(1) + f.read(r) * f.p(4), 0);
      x.track = f.track(t, P::Value);
      x.reads = {{r, false}};
    }
    f.finish(18);
    auto b = must_build(f);
    ASSERT_TRUE(b);
    samples_equal_evaluation(*b, x);
  }
}

TEST(StepBake, ADivergenceEndsTheLoopAtItsFrame) {
  // Refusal 2 stops the loop at the end of the frame where it first happens: A diverges at frame
  // 13, and B, which copies A from the frame before (a tie), would meet A's inf at frame 14. One
  // STEP_NOT_FINITE, and it names A.
  Steps f;
  const auto a = f.tracker(2), b = f.tracker();
  const auto ra = f.read_index(a);
  const auto iv = f.span(3, 12);
  f.value_step(a, iv, f.p(1) * f.p(1), 0);
  f.value_step(b, iv, f.read(ra), 0);
  f.finish(16);
  ir::Diagnostics d;
  EXPECT_FALSE(build_steps(f, d));
  ASSERT_EQ(d.items().size(), 1u) << messages(d);
  EXPECT_EQ(std::string(d.items()[0].code->code), "STEP_NOT_FINITE");
  EXPECT_EQ(d.items()[0].message.rfind("Tracker.value (the node at scene.py:11): ", 0), 0u) << messages(d);
  EXPECT_NE(d.items()[0].message.find("is not finite at frame 13 (step 10 of 12)"), std::string::npos) << messages(d);
}

TEST(StepBake, AMorphWhoseSourceIsSteppedByAReadingStepBakes) {
  // The morph bake's clip roots (morph_bake.cpp each_clip_root) list no StepClip's step: at the
  // morph bake a step clip's value is its samples, and refusal 7 keeps a morph
  // out of its step. A run through those call sites: the morph's source is stepped by a
  // step that reads a tweened tracker, the morph starting while the step is in force; the same
  // track ends in a spring after a set (so check_springs_before_morphs walks the step clip's
  // track too). Through the whole bake stage: the build has no diagnostic, the step's samples
  // are what evaluation gives (property 1), the morph is baked, and at its start (progress 0)
  // it draws the source where the step has put it.
  Steps f;
  const auto t = f.tracker();
  f.s.tween(t, P::Value, f.span(0, 16), constant({0, 0}), constant({3, 0}));
  const std::int64_t m0 = 4;
  const auto morph = f.morph(0, f.span(m0, 8));
  const auto from = morph - 2;
  const auto r = f.read_index(t);
  const auto c = f.s.step(from, P::Translation, f.span(0, 10),
                          {(f.p(1) + f.read(r) * f.p(5)).id, (f.p(2) + f.p(5)).id, f.p(3).id});
  f.s.tween(from, P::Translation, f.span(10, 0), constant({1, 1, 0}), constant({1, 1, 0}));
  f.s.spring(from, P::Translation, f.span(10, 6), constant({0, 0, 0}), 120, 8);
  f.finish(18);
  ir::Diagnostics d;
  auto built = build_steps(f, d);
  ASSERT_TRUE(built) << messages(d);
  EXPECT_TRUE(d.items().empty()) << messages(d);
  auto b = built_of(std::move(*built));
  ASSERT_TRUE(b);
  samples_equal_evaluation(*b, {f.track(from, P::Translation), c, {{r, false}}});
  const auto* morphs = b->container->package()->baked()->morphs();
  ASSERT_TRUE(morphs);
  ASSERT_EQ(morphs->size(), 1u);
  EXPECT_EQ(morphs->Get(0)->node(), morph);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(e->grid().frame_start(m0));
  const std::vector<double> v = samples_of(*b, f.track(from, P::Translation), c);
  ASSERT_GE(v.size(), std::size_t(3 * (m0 + 1)));
  EXPECT_GT(v[3 * m0], 0.0);  // the read moved it: the tracker is above 0 after frame 0
  EXPECT_TRUE(same_bits(at.nodes[from][P::Translation][0], v[3 * m0]));
  const Bounds& mb = at.nodes[morph].bounds;
  const Bounds& sb = at.nodes[from].bounds;
  ASSERT_FALSE(mb.empty());
  for (int k = 0; k < 2; ++k) {
    EXPECT_NEAR(mb.min[k], sb.min[k], 1e-12) << k;
    EXPECT_NEAR(mb.max[k], sb.max[k], 1e-12) << k;
  }
}

TEST(StepBake, TheRangeEvaluatorRefusesAStepClipsHeldEnd) {
  // C3 AD13, refusal 8 by the range evaluator's held-end way in (range.cpp end_point): b reads
  // a's x after a's step clip has ended, where a holds the clip's end value, v[N], its bake.
  // At layout no step clip is baked: BAKE_INPUT_UNAVAILABLE, naming the StepClip and its end
  // value (RangeRefusals.AStepClipInTheChainIsNamedWithTheChain is the in-force way in).
  Steps f;
  const auto a = f.s.path(0, unit_square());
  f.s.step(a, P::Translation, f.span(0, 6), {(f.p(1) + f.p(5)).id, f.p(2).id, f.p(3).id});
  const auto g = f.s.group(0);
  f.s.base(g, P::Translation,
           expr({f.read(f.read_index(a, P::Translation, 0)).id, f.c(0).id, f.c(0).id}));
  f.finish(12);
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = staged(f, wire, d);
  ASSERT_TRUE(pb && ir::entity_stage(*pb, d)) << messages(d);
  auto so_far = pb->closed_so_far(d);
  ASSERT_TRUE(so_far) << messages(d);
  auto b = built_of(std::move(*so_far));
  ASSERT_TRUE(b);
  auto r = RangeEvaluator::create(*b->container, d);
  ASSERT_TRUE(r) << messages(d);
  ir::Diagnostics q;
  EXPECT_FALSE(r->property(g, P::Translation, 0, f.s.frame * 8, f.s.frame * 10, q));
  bool named = false;
  for (const ir::Diagnostic& x : q.items())
    named = named || (std::string(x.code->code) == "BAKE_INPUT_UNAVAILABLE" &&
                      x.message.find("the end value of") != std::string::npos &&
                      x.message.find("is a StepClip, whose values are its bake") != std::string::npos);
  EXPECT_TRUE(named) << messages(q);
}

// ------------------------------------------------------------------ the Manim frame clock

// Scene(frame_clock="manim") translates a Manim updater's dt as one step clip per root child,
// the clips consecutive: dt = where(progress == 1, 0, frame period), value <- value + dt. Its
// zero step on each child's first frame holds only if a clip's progress is exactly 1 at its
// last sample and below 1 at every sample before, whatever its length in frames.
TEST(StepBake, ProgressIsOneAtTheLastSampleOnly) {
  const std::vector<std::int64_t> lengths = {1,   2,   3,    23,   24,   31,   32,   47,     122,
                                             123, 245, 246, 1799, 1800, 1801, 9973, 108000, 108001};
  for (const std::int64_t fps : {30, 60, 24}) {
    SCOPED_TRACE(std::to_string(fps) + " fps");
    Steps f(fps);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> clips;  // (tracker, clip)
    std::int64_t total = 0;
    for (std::size_t n = 0; n < lengths.size(); ++n) {
      const std::int64_t from = std::int64_t(n * 7 % 13);  // start frames other than 0 too
      const auto x = f.tracker();
      clips.emplace_back(x, f.value_step(x, f.span(from, lengths[n]), f.p(0), 0));  // records progress
      total = std::max(total, from + lengths[n]);
    }
    f.finish(total);
    auto b = must_build(f);
    ASSERT_TRUE(b);
    for (std::size_t n = 0; n < lengths.size(); ++n) {
      const std::int64_t N = lengths[n];
      SCOPED_TRACE(std::to_string(N) + " frames");
      const std::vector<double> v = samples_of(*b, f.track(clips[n].first, P::Value), clips[n].second);
      ASSERT_EQ(v.size(), std::size_t(N + 1) * 2);
      for (std::int64_t j = 1; j < N; ++j)
        ASSERT_LT(v[std::size_t(j) * 2], 1.0) << "progress at sample " << j << " of " << N;
      EXPECT_TRUE(same_bits(v[std::size_t(N) * 2], 1.0)) << "progress at the last sample is " << v[std::size_t(N) * 2];
    }
  }
}

/// SHA-256 of 64-bit words, each little-endian, in order.
std::string sha256_hex(const std::vector<std::uint64_t>& words) {
  std::vector<std::uint8_t> bytes;
  bytes.reserve(words.size() * 8);
  for (const std::uint64_t w : words)
    for (int b = 0; b < 8; ++b) bytes.push_back(std::uint8_t(w >> (8 * b)));
  std::string hex;
  for (const std::uint8_t b : curve::sha256(bytes)) {
    char two[3];
    std::snprintf(two, sizeof two, "%02x", b);
    hex += two;
  }
  return hex;
}

/// SHA-256 of doubles as little-endian IEEE-754 binary64, in order.
std::string sha256_hex(const std::vector<double>& xs) {
  std::vector<std::uint64_t> words;
  for (const double x : xs) words.push_back(std::bit_cast<std::uint64_t>(x));
  return sha256_hex(words);
}

std::string hexd(double x) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%a", x);
  return buf;
}

// Manim 0.20.1's run of one dt updater across play 0.5 s, wait 0.5 s, play 0.5 s at 30 fps, as
// Scene(frame_clock="manim") translates it: one step clip per root child, dt = where(progress == 1,
// 0, j T - (j - 1) T), j = floor(elapsed / T + 0.5), T the frame period (the long run below says why
// that form). The reference is Manim's own doubles: clock_hex.py
// (docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/, run in the pinned 0.20.1 venv)
// reran clock.py's scene and wrote each frame's dt and accumulated dt as hex (clock_hex.out). A
// child's first frame steps by 0, so frame k of child i holds about (k - i)/30; the engine's
// values must equal Manim's bit for bit at every frame, and evaluation must show the bake.
TEST(StepBake, ManimFrameClockAcrossPlayWaitPlay) {
  // Manim's accumulated dt at each of the 45 frames, and its dt at a child's frames 0..14 (the
  // same in each of the three 15-frame children).
  static constexpr double manim[45] = {
      0x0.0p+0,              0x1.1111111111111p-5,  0x1.1111111111111p-4,  0x1.999999999999ap-4,
      0x1.1111111111111p-3,  0x1.5555555555555p-3,  0x1.999999999999ap-3,  0x1.ddddddddddddep-3,
      0x1.1111111111111p-2,  0x1.3333333333333p-2,  0x1.5555555555555p-2,  0x1.7777777777777p-2,
      0x1.999999999999ap-2,  0x1.bbbbbbbbbbbbcp-2,  0x1.ddddddddddddep-2,  0x1.ddddddddddddep-2,
      0x1.0000000000000p-1,  0x1.1111111111111p-1,  0x1.2222222222222p-1,  0x1.3333333333333p-1,
      0x1.4444444444444p-1,  0x1.5555555555555p-1,  0x1.6666666666666p-1,  0x1.7777777777777p-1,
      0x1.8888888888888p-1,  0x1.9999999999999p-1,  0x1.aaaaaaaaaaaaap-1,  0x1.bbbbbbbbbbbbcp-1,
      0x1.ccccccccccccdp-1,  0x1.ddddddddddddep-1,  0x1.ddddddddddddep-1,  0x1.eeeeeeeeeeeefp-1,
      0x1.0000000000000p+0,  0x1.0888888888889p+0,  0x1.1111111111112p+0,  0x1.199999999999ap+0,
      0x1.2222222222223p+0,  0x1.2aaaaaaaaaaacp+0,  0x1.3333333333334p+0,  0x1.3bbbbbbbbbbbcp+0,
      0x1.4444444444444p+0,  0x1.4ccccccccccccp+0,  0x1.5555555555555p+0,  0x1.5dddddddddddep+0,
      0x1.6666666666666p+0};
  static constexpr double manim_dt[15] = {
      0x0.0p+0,             0x1.1111111111111p-5, 0x1.1111111111111p-5, 0x1.1111111111112p-5,
      0x1.1111111111110p-5, 0x1.1111111111110p-5, 0x1.1111111111114p-5, 0x1.1111111111110p-5,
      0x1.1111111111110p-5, 0x1.1111111111110p-5, 0x1.1111111111110p-5, 0x1.1111111111110p-5,
      0x1.1111111111118p-5, 0x1.1111111111110p-5, 0x1.1111111111110p-5};
  Steps f(30);
  const auto x = f.tracker();
  const std::uint32_t children[3] = {f.s.frames(15, "play 0.5 s"), f.s.frames(15, "wait 0.5 s"),
                                     f.s.frames(15, "play 0.5 s")};
  f.s.t().root = f.s.seq({children[0], children[1], children[2]});
  const E T = f.p(4), j = floor(f.p(3) / T + 0.5);
  const E dt = select(eq(f.p(0), f.c(1)), f.c(0), j * T - (j - 1.0) * T);
  std::uint32_t clips[3];
  for (int i = 0; i < 3; ++i) clips[i] = f.s.step(x, P::Value, children[i], {(f.p(1) + dt).id, dt.id});
  auto b = must_build(f);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::uint32_t t = f.track(x, P::Value);
  const double period = FrameGrid::seconds(e->grid().frame_start(1));
  double constant_sum = 0;  // the constant-period form: k - i additions of the period
  int constant_apart = 0;
  for (std::int64_t k = 0; k < 45; ++k) {
    const std::int64_t i = k / 15, q = k - 15 * i;  // child i, its sample q
    SCOPED_TRACE("frame " + std::to_string(k) + ", child " + std::to_string(i));
    const std::vector<double> v = samples_of(*b, t, clips[i]);
    ASSERT_EQ(v.size(), 16u * 2);
    const double baked = v[std::size_t(q) * 2], baked_dt = v[std::size_t(q) * 2 + 1];
    EXPECT_TRUE(same_bits(baked, manim[k])) << "engine " << hexd(baked) << ", Manim " << hexd(manim[k]);
    EXPECT_TRUE(same_bits(baked_dt, manim_dt[q])) << "dt: engine " << hexd(baked_dt) << ", Manim " << hexd(manim_dt[q]);
    const double shown = e->evaluate(e->grid().frame_start(k)).nodes[x].properties[std::size_t(P::Value)][0];
    EXPECT_TRUE(same_bits(shown, baked)) << "evaluated " << hexd(shown) << ", baked " << hexd(baked);
    if (q > 0) constant_sum += period;
    constant_apart += !same_bits(constant_sum, manim[k]);
  }
  EXPECT_EQ(constant_apart, 22) << "frames where a constant-period sum differs from Manim's (clock_hex.out)";
}

// Manim hands an updater dt = t_q - t_{q-1} over np.arange's times, not a constant period, and its
// accumulated sum drifts from a sum of 1/30 by thousands of ulp over a long scene: enough that a
// timer `acc >= n` fires a frame apart from Manim's at 313 of 600 whole seconds. Written with the
// step clip's parameters, dt = j T - (j - 1) T, j = floor(elapsed / T + 0.5), T the frame period,
// is Manim's arithmetic; one step clip per root child, 0 at progress 1 (the child's last sample,
// so the zero step lands on the next child's first frame).
//
// The reference is Manim's own run, not a formula: drift_hex.py (beside drift.py in
// docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/, run in the pinned 0.20.1 venv)
// reran drift.py's scene, six children, 18,026 frames at 30 fps, and wrote every frame's dt and
// accumulated dt as hex doubles (drift_hex.out). Embedded here: the frame count, each child's
// frames, SHA-256 of the 18,026 dt doubles and of the 18,026 accumulated doubles (each as little-endian binary64 in
// frame order), spot values, and SHA-256 of the frames where `acc >= n` first holds (int64 LE).
//
// On a mismatch the test says where: it recomputes Manim's values by the np.arange rule
// (numpy fills arange(0, r, step) as start + i * delta, start 0 and delta fl(step), so
// t_q = fl(q T); dt_q = t_q - t_{q-1}, 0 on a child's first frame), which drift_hex.py found
// bit-identical to Manim's at every frame here, and names the first frame that differs with
// both hex values. The digests are the reference; the rule only locates a difference.
//
// Architecture: every double the engine produces here comes from single IEEE operations: the
// period is FrameGrid::seconds(23,520,000 Flicks) = 23520000.0 / 705600000.0, the correctly
// rounded 1/30 (Python's 1/30, 0x1.1111111111111p-5, asserted below); elapsed is the same
// division of local Flicks; then a division, an add, floor, two products, a difference and the
// sum. cmake/Palladion.cmake compiles all C and C++ with -ffp-contract=off -fno-fast-math (root
// I3), so no product is fused into the difference. A host that fused a multiply-add, or rounded
// elapsed / T or j T differently, would change some double and with it a digest: this test then
// fails by name on that host (it runs on arm64 here and on x86-64 in the gate's unit job).
TEST(StepBake, ManimFrameClockBitIdenticalOverALongRun) {
  constexpr std::int64_t kFrames = 18026;
  constexpr std::int64_t kChildren[6] = {15, 15, 15, 6000, 3002, 8979};  // play .5, wait .5, play .5, play 200,
                                                                         // wait 100.05, play 299.3
  const std::string kManimDt = "146103f23ab09c8a6a40703a058df01828cba20a46ac1f633d6ecd5cefe69be7";
  const std::string kManimAcc = "8cae57c63be5097ee5d188c5a46dc8f14dbd85440a79711106226050fa37856d";
  const std::string kManimFired = "e66cc8c023f0b3cb67aca0dd317415fa7a14f50481a51ac309b6317d729166aa";
  struct Spot {
    std::int64_t k;
    double dt, acc;
  };
  const Spot kSpots[] = {{0, 0x0.0p+0, 0x0.0p+0},
                         {1, 0x1.1111111111111p-5, 0x1.1111111111111p-5},
                         {14, 0x1.1111111111110p-5, 0x1.ddddddddddddep-2},
                         {15, 0x0.0p+0, 0x1.ddddddddddddep-2},
                         {16, 0x1.1111111111111p-5, 0x1.0000000000000p-1},
                         {44, 0x1.1111111111110p-5, 0x1.6666666666666p+0},
                         {45, 0x0.0p+0, 0x1.6666666666666p+0},
                         {46, 0x1.1111111111111p-5, 0x1.6eeeeeeeeeeefp+0},
                         {6044, 0x1.1111111111000p-5, 0x1.92bbbbbbbbbb3p+7},
                         {6045, 0x0.0p+0, 0x1.92bbbbbbbbbb3p+7},
                         {6046, 0x1.1111111111111p-5, 0x1.92cccccccccc4p+7},
                         {9046, 0x1.1111111111000p-5, 0x1.2d6666666650cp+8},
                         {9047, 0x0.0p+0, 0x1.2d6666666650cp+8},
                         {9048, 0x1.1111111111111p-5, 0x1.2d6eeeeeeed95p+8},
                         {18025, 0x1.1111111110000p-5, 0x1.2c55555554fc4p+9}};

  Steps f(30);
  const auto clock = f.tracker(), timer = f.tracker(), constant_timer = f.tracker();
  std::vector<std::uint32_t> children;
  for (const std::int64_t n : kChildren) children.push_back(f.s.frames(n));
  f.s.t().root = f.s.seq(children);
  const E last = eq(f.p(0), f.c(1)), T = f.p(4);
  const E j = floor(f.p(3) / T + 0.5);
  const E dt = select(last, f.c(0), j * T - (j - 1.0) * T);
  const E acc = f.p(1) + dt, constant_acc = f.p(1) + select(last, f.c(0), T);
  // A timer counting whole seconds crossed: its count steps from n - 1 to n where acc >= n first holds.
  auto count = [&](E a) { return f.p(2) + select(lt(a, f.p(2) + 1.0), f.c(0), f.c(1)); };
  std::vector<std::uint32_t> clock_clips, timer_clips, constant_clips;
  for (const std::uint32_t iv : children) {
    clock_clips.push_back(f.s.step(clock, P::Value, iv, {acc.id, dt.id}));
    timer_clips.push_back(f.s.step(timer, P::Value, iv, {acc.id, count(acc).id}));
    constant_clips.push_back(f.s.step(constant_timer, P::Value, iv, {constant_acc.id, count(constant_acc).id}));
  }
  auto b = must_build(f);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const double period = FrameGrid::seconds(e->grid().frame_start(1));
  EXPECT_TRUE(same_bits(period, 1.0 / 30)) << hexd(period);
  EXPECT_TRUE(same_bits(period, 0x1.1111111111111p-5)) << hexd(period);

  // A tracker's component at every absolute frame: frame k of child i shows its clip's sample k - start.
  auto per_frame = [&](std::uint32_t node, const std::vector<std::uint32_t>& clips, std::uint32_t component) {
    std::vector<double> out;
    for (std::size_t i = 0; i < clips.size(); ++i) {
      const std::vector<double> v = samples_of(*b, f.track(node, P::Value), clips[i]);
      EXPECT_EQ(v.size(), std::size_t(kChildren[i] + 1) * 2);
      for (std::int64_t q = 0; q < kChildren[i] && std::size_t(q * 2 + component) < v.size(); ++q)
        out.push_back(v[std::size_t(q) * 2 + component]);
    }
    return out;
  };
  const std::vector<double> engine_dt = per_frame(clock, clock_clips, 1), engine_acc = per_frame(clock, clock_clips, 0);
  ASSERT_EQ(std::int64_t(engine_dt.size()), kFrames);
  ASSERT_EQ(std::int64_t(engine_acc.size()), kFrames);

  // Manim's values by the np.arange rule, to locate a difference only.
  std::vector<double> rule_dt, rule_acc;
  double sum = 0;
  for (const std::int64_t n : kChildren)
    for (std::int64_t q = 0; q < n; ++q) {
      const double d = q == 0 ? 0.0 : double(q) * period - double(q - 1) * period;
      rule_dt.push_back(d);
      rule_acc.push_back(sum += d);
    }
  auto first_difference = [&](const std::vector<double>& engine, const std::vector<double>& rule, const char* what) {
    for (std::int64_t k = 0; k < kFrames; ++k)
      if (!same_bits(engine[std::size_t(k)], rule[std::size_t(k)]))
        return std::string(what) + " first differs at frame " + std::to_string(k) + ": engine " +
               hexd(engine[std::size_t(k)]) + ", the np.arange rule " + hexd(rule[std::size_t(k)]);
    return std::string(what) + " equals the np.arange rule at every frame";
  };
  const std::string rule_note = sha256_hex(rule_dt) == kManimDt && sha256_hex(rule_acc) == kManimAcc
                                    ? " (the rule's digests equal Manim's on this host)"
                                    : " (the rule's own digests differ from Manim's on this host)";
  EXPECT_EQ(sha256_hex(engine_dt), kManimDt) << first_difference(engine_dt, rule_dt, "dt") << rule_note;
  EXPECT_EQ(sha256_hex(engine_acc), kManimAcc) << first_difference(engine_acc, rule_acc, "accumulated dt") << rule_note;
  for (const Spot& s : kSpots) {
    EXPECT_TRUE(same_bits(engine_dt[std::size_t(s.k)], s.dt))
        << "dt at frame " << s.k << ": engine " << hexd(engine_dt[std::size_t(s.k)]) << ", Manim " << hexd(s.dt);
    EXPECT_TRUE(same_bits(engine_acc[std::size_t(s.k)], s.acc))
        << "accumulated dt at frame " << s.k << ": engine " << hexd(engine_acc[std::size_t(s.k)]) << ", Manim "
        << hexd(s.acc);
  }

  // The timer: the frame where its count reaches n, for each whole second n.
  auto fired = [&](std::uint32_t node, const std::vector<std::uint32_t>& clips) {
    const std::vector<double> c = per_frame(node, clips, 1);
    std::vector<std::int64_t> out;
    for (std::size_t k = 1; k < c.size(); ++k)
      if (c[k] != c[k - 1]) out.push_back(std::int64_t(k));
    return out;
  };
  const std::vector<std::int64_t> form = fired(timer, timer_clips), constant = fired(constant_timer, constant_clips);
  ASSERT_EQ(form.size(), 600u);
  ASSERT_EQ(constant.size(), 600u);
  const std::vector<std::uint64_t> frames(form.begin(), form.end());  // as int64 LE
  EXPECT_EQ(sha256_hex(frames), kManimFired) << "the form's timer fires apart from Manim's";
  std::size_t apart = 0;
  for (std::size_t n = 0; n < form.size(); ++n) apart += form[n] != constant[n];
  EXPECT_EQ(apart, 313u) << "seconds where a constant-period sum's timer fires apart from Manim's";
}

// The first child of a span under Scene(frame_clock="manim") (the frame-clock plan, section 5's
// boundary rows): Manim calls an updater once with dt = 0 before the span's first frame is
// written (attach_first_frame.out: (0, 1, 1) at the scene's start). Form (2), at t = 0: the
// property's base is the updater traced once over its authored value with dt = 0, its reads of
// other nodes kept live, and the step clip from t = 0 has no predecessor, so its v[0] is that base
// taken at frame 0 with the read evaluated there (captures.cpp's ClipGraph::plan Start). Here the
// updater is fn(v, r, dt) = v / 2 + r + dt over a tracker a tween moves from 1.5, with Manim's dt
// (the form of the long run above).
//
// "Evaluated there" is state 2 of instant 0 (captures.h): a clip of positive length that starts at
// 0 is not yet active, so the read sees the tracker's value before the tween. Manim's call reads
// the tween at alpha 0. The two agree where the tween starts from the value in force (the first
// case, a ValueTracker's own animation), and part where an animation starting at frame 0 has an
// authored start of its own (the second case: Manim's call would read 1.5): what form (2) writes
// against.
TEST(StepBake, ManimFrameClockFirstChildAtTheStartReadsLive) {
  for (const double before : {1.5, 0.25}) {  // the tracker's value before its tween from 1.5
    SCOPED_TRACE("the tracker's value before its tween: " + std::to_string(before));
    Steps f(30);
    const auto t = f.tracker(before), x = f.tracker();
    const std::uint32_t children[2] = {f.s.frames(15, "play 0.5 s"), f.s.frames(15, "play 0.5 s")};
    f.s.t().root = f.s.seq({children[0], children[1]});
    f.s.tween(t, P::Value, children[0], constant({1.5, 0}), constant({4.5, 0}));
    const auto r = f.read_index(t);
    auto fn = [&](E v, E dt) { return v * 0.5 + f.read(r) + dt; };
    f.value(x, fn(f.c(0.5), f.c(0)));  // the authored 0.5, the updater applied once with dt = 0
    const E T = f.p(4), j = floor(f.p(3) / T + 0.5);
    const E dt = select(eq(f.p(0), f.c(1)), f.c(0), j * T - (j - 1.0) * T);
    std::uint32_t clips[2];
    for (int i = 0; i < 2; ++i) clips[i] = f.s.step(x, P::Value, children[i], {fn(f.p(1), dt).id, f.p(2).id});
    auto b = must_build(f);
    ASSERT_TRUE(b);
    const std::uint32_t track = f.track(x, P::Value);
    const std::vector<double> first = samples_of(*b, track, clips[0]), second = samples_of(*b, track, clips[1]);
    ASSERT_EQ(first.size(), 16u * 2);
    ASSERT_EQ(second.size(), 16u * 2);
    const double want = 0.5 * 0.5 + before + 0.0;  // fn(authored, the read at t = 0 in state 2, 0)
    EXPECT_TRUE(same_bits(first[0], want)) << "v[0] " << hexd(first[0]) << ", fn over the read " << hexd(want);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const double shown = e->evaluate(0).nodes[x].properties[std::size_t(P::Value)][0];
    EXPECT_TRUE(same_bits(shown, want)) << "frame 0 shows " << hexd(shown);
    EXPECT_TRUE(same_bits(second[0], first[30])) << "the second child starts from the first's v[N]";
    // Each later sample is the updater over the sample before, the read taken at its own frame.
    for (int i = 0; i < 2; ++i) samples_equal_evaluation(*b, {track, clips[i], {{r, false}}});
  }
}

// Form (3), the fallback where form (1)'s clip from f0 - 1 meets PROPERTY_CONFLICT (a play that
// animates the property ends at f0, the attachment's frame): the span's first step applies fn twice,
// first with dt = 0, as where(elapsed < 1.5 T, fn(fn(v, 0), dt), fn(v, dt)). Frame f0 shows the value
// before the first call, a one-frame named difference (the plan's section 10); from f0 + 1 on, every
// frame equals Manim's: m[f0] = fn(v, 0), m[k] = fn(m[k - 1], dt_k), dt_k = q T - (q - 1) T over
// np.arange's times (attach_first_frame.out: mid-scene (5, 1, 0) then (6, 1, 1)).
TEST(StepBake, ManimFrameClockFirstChildMidSceneFallback) {
  constexpr std::int64_t kF0 = 15, kN = 15;
  auto make = [&](Steps& f, bool early) {
    const auto x = f.tracker(0.25);
    const std::uint32_t played = f.s.frames(kF0, "play animating x");
    const std::uint32_t after = early ? f.s.frames(kN + 1, "form (1): from f0 - 1") : f.s.frames(kN, "play after");
    f.s.t().root = early ? f.s.par({played, f.s.seq({f.s.frames(kF0 - 1), after})}) : f.s.seq({played, after});
    f.s.tween(x, P::Value, played, constant({0.25, 0}), constant({3, 0}));
    auto fn = [&](E v, E dt) { return v * 0.5 + 1.0 + dt; };
    const E T = f.p(4), j = floor(f.p(3) / T + 0.5);
    const E dt = select(eq(f.p(0), f.c(1)), f.c(0), j * T - (j - 1.0) * T);
    const E step = early ? fn(f.p(1), dt) : select(lt(f.p(3), T * 1.5), fn(fn(f.p(1), f.c(0)), dt), fn(f.p(1), dt));
    return std::pair{x, f.s.step(x, P::Value, after, {step.id, f.p(2).id})};
  };
  {  // form (1) here: its first frame is the play's last, where the tween writes the property
    Steps f(30);
    make(f, true);
    ir::Diagnostics d;
    EXPECT_FALSE(build_steps(f, d));
    EXPECT_TRUE(d.contains("PROPERTY_CONFLICT")) << messages(d);
  }
  Steps f(30);
  const auto [x, clip] = make(f, false);
  auto b = must_build(f);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::vector<double> v = samples_of(*b, f.track(x, P::Value), clip);
  ASSERT_EQ(v.size(), std::size_t(kN + 1) * 2);
  const double T = FrameGrid::seconds(e->grid().frame_start(1));
  auto fn = [](double s, double dt) { return s * 0.5 + 1.0 + dt; };
  auto shown = [&](std::int64_t k) { return e->evaluate(e->grid().frame_start(k)).nodes[x].properties[std::size_t(P::Value)][0]; };
  EXPECT_TRUE(same_bits(v[0], 3.0)) << "v[0] " << hexd(v[0]);
  EXPECT_TRUE(same_bits(shown(kF0), 3.0)) << "frame f0 shows " << hexd(shown(kF0)) << ", the unstepped value";
  double manim = fn(3.0, 0.0);  // Manim's frame f0: the first call, with dt = 0
  EXPECT_FALSE(same_bits(shown(kF0), manim)) << "the named difference at f0 does not show here";
  for (std::int64_t q = 1; q < kN; ++q) {
    manim = fn(manim, double(q) * T - double(q - 1) * T);
    SCOPED_TRACE("frame f0 + " + std::to_string(q));
    EXPECT_TRUE(same_bits(v[std::size_t(q) * 2], manim)) << "engine " << hexd(v[std::size_t(q) * 2]) << ", Manim " << hexd(manim);
    EXPECT_TRUE(same_bits(shown(kF0 + q), manim)) << "evaluated " << hexd(shown(kF0 + q)) << ", Manim " << hexd(manim);
  }
  // The last sample is the zero step, on the next child's first frame.
  EXPECT_TRUE(same_bits(v[std::size_t(kN) * 2], fn(manim, 0.0))) << hexd(v[std::size_t(kN) * 2]);
}

// ------------------------------------------------------------------ property 6's fixture

TEST(StepBake, ArithmeticOnlyFixture) {
  // C1's property 6: the test-fixture package of the cross-host statement (step_bake.h), an
  // arithmetic-only step over a linearly tweened tracker. Its package hash is what the gate's
  // cross job compares between hosts; here it is printed, and the build is repeated in the
  // process and must give the same bytes.
  auto make = [](Steps& f) {
    const auto t = f.tracker(), x = f.tracker(0.125);
    f.s.tween(t, P::Value, f.span(0, 120), constant({0, 0}), constant({7, 0}));
    const E v = f.p(1), r = f.read(f.read_index(t)), dt = f.p(4);
    // A damped follower: v + (r - v) dt 6 - v dt dt, with a division and a square root.
    f.value_step(x, f.span(0, 120), v + (r - v) * dt * 6.0 - v * dt * dt + sqrt(abs(r)) * dt / (1.0 + f.p(0)), 0);
    f.finish(120);
  };
  Steps a, b;
  make(a);
  make(b);
  ir::Diagnostics d;
  auto x = build_steps(a, d), y = build_steps(b, d);
  ASSERT_TRUE(x && y) << messages(d);
  EXPECT_EQ(x->file, y->file);
  auto built = built_of(std::move(*x));
  ASSERT_TRUE(built);
  std::printf("step-clip cross-host fixture: package %s\n", built->container->package_hash.hex().c_str());
}


// ------------------------------------------------------------------ a constant table read at the step's frame

// A StepClip that plays back a table computed elsewhere (a per-frame bake made in Python, say)
// reads it at its own frame index, j = floor(elapsed / period + 0.5) from the step's own params.
// Sampled's rule (expr_ops.cpp sampled_value) takes s = (x - lo) / (hi - lo) * (n - 1): over
// [0, 2^m] with 2^m + 1 samples both the quotient and the product are exact, so s = j, f = +0
// and the read is a + 0 * (b - a), which is a bit for bit except for a = -0 with b - a >= +0
// (-0 + +0 = +0). Over a domain whose length is not a power of two s can miss j by an ulp and
// the read mixes in the next sample. The table's non-finite samples, and neighbours whose
// difference overflows, are refused by the build (resources.cpp sampled_expression_problem), so
// the NaN 0 * (b - a) would give cannot reach a step.
//
// Alignment: sample s_j, j >= 1, is the step at frame f0 + j, whose elapsed seconds are j frame
// periods, so it reads table index j; s_0 is the property's value at f0, here its base value,
// set to the table's sample 0. A clip of N < 2^m frames pads the table with its last sample.

/// A sampled table added to a package as one resource, its samples by (index, component).
struct Table {
  std::uint32_t dims = 1;
  std::vector<double> v;
  std::uint32_t resource = 0;
  std::shared_ptr<const SampledTable> table;
  double at(std::size_t j, std::uint32_t c) const { return v[j * dims + c]; }
};

Table add_table(Package& s, double lo, double hi, std::uint32_t dims, std::vector<double> v) {
  Table t;
  t.dims = dims;
  t.v = std::move(v);
  std::vector<std::uint8_t> bytes = sampled_function(lo, hi, dims, t.v);
  const auto parsed = sampled_table(bytes);
  if (parsed) t.table = std::make_shared<const SampledTable>(*parsed);
  t.resource = s.resource(std::move(bytes));
  return t;
}

/// A clip's step that reads `t` at its own frame index: one Sampled node per component of a
/// property of `dims` components, all on the one table.
std::vector<std::uint32_t> table_step(Steps& f, const Table& t, std::uint32_t dims) {
  const E j = floor(f.p(dims + 1) / f.p(dims + 2) + 0.5);
  std::vector<std::uint32_t> out;
  for (std::uint32_t c = 0; c < dims; ++c) out.push_back(f.s.b.sampled(t.table, t.resource, j, c).id);
  return out;
}

/// Random finite samples from `seed`, by bit pattern so that every host draws the same: any
/// sign, any biased exponent up to 2045 (|v| < 2^1022, so a neighbour's difference stays
/// finite), subnormals included; every fourth sample an ordinary number in [1, 2) times a sign,
/// beside which its neighbours differ wildly in magnitude. Never -0 (the known exception).
std::vector<double> random_samples(std::size_t count, std::uint64_t seed) {
  std::mt19937_64 g(seed);
  std::vector<double> v(count);
  for (std::size_t k = 0; k < count; ++k) {
    const std::uint64_t r = g(), sign = r >> 63, mantissa = g() & ((std::uint64_t(1) << 52) - 1);
    std::uint64_t exponent = k % 4 == 3 ? 1023 : (g() % 2046);
    std::uint64_t bits = (sign << 63) | (exponent << 52) | mantissa;
    if ((bits << 1) == 0) bits = 1;  // a zero becomes the smallest subnormal
    v[k] = std::bit_cast<double>(bits);
  }
  return v;
}

/// The bake of a step clip, as playback reads it.
const S::BakedTrackData* baked_of(const Built& b, std::uint32_t track, std::uint32_t clip) {
  const S::ScenePackage& pkg = *b.container->package();
  const auto* rows = pkg.baked() ? pkg.baked()->tracks() : nullptr;
  for (std::uint32_t k = 0; rows && k < rows->size(); ++k)
    if (const S::BakedTrack* row = rows->Get(k); row->track() == track && row->clip() == clip)
      return flatbuffers::GetRoot<S::BakedTrackData>(b.container->resource(row->data()->index()).data());
  return nullptr;
}

/// What one clip should give: samples 0..n of `t`, `dims` components each.
struct Want {
  std::string name;
  std::uint32_t track = 0, clip = 0;
  P property = P::Translation;
  std::int64_t n = 0;
  const Table* t = nullptr;
};

/// The clip's baked samples and its playback by sample_step at whole frames, bit for bit
/// against the table's samples 0..n; the mismatches counted, the first few named.
void bakes_the_table(const Built& b, const Want& w) {
  SCOPED_TRACE(w.name);
  const std::uint32_t dims = property_info(w.property)->components;
  const S::BakedTrackData* data = baked_of(b, w.track, w.clip);
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(data->dims(), dims);
  ASSERT_EQ(data->values()->size(), std::size_t(w.n + 1) * dims);
  std::size_t baked_misses = 0, played_misses = 0;
  std::array<double, 4> out{};
  for (std::int64_t j = 0; j <= w.n; ++j) {
    sample_step(*data, w.property, j * data->step(), std::span<double>(out.data(), dims));
    for (std::uint32_t c = 0; c < dims; ++c) {
      const double want = w.t->at(std::size_t(j), c), got = data->values()->Get(std::uint32_t(j * dims + c));
      if (!same_bits(got, want) && ++baked_misses <= 5)
        ADD_FAILURE() << "sample " << j << " component " << c << ": baked " << got << ", table " << want;
      if (!same_bits(out[c], want) && ++played_misses <= 5)
        ADD_FAILURE() << "played at frame " << j << " component " << c << ": " << out[c] << ", table " << want;
    }
  }
  EXPECT_EQ(baked_misses, 0u);
  EXPECT_EQ(played_misses, 0u);
}

/// Translation and Visible stepped on one node in one order group (one updater's writes), and
/// a z_index on another at a lower order starting at frame 3 (a padded table); each read at
/// its frame index from a table of 2^m + 1 samples over [0, 2^m]. The scene evaluator also
/// shows the samples for the smallest table.
void exact_form(std::uint32_t m) {
  SCOPED_TRACE("2^" + std::to_string(m) + " + 1 samples");
  const std::int64_t n = std::int64_t(1) << m, late = 3, nz = n - late;
  const double hi = double(n);
  Steps f;
  const auto a = f.s.path(0, unit_square()), z = f.s.path(0, unit_square());
  const Table tt = add_table(f.s, 0, hi, 3, random_samples(std::size_t(n + 1) * 3, 0x9e3779b97f4a7c15ull + m));
  const Table tv = add_table(f.s, 0, hi, 1, random_samples(std::size_t(n + 1), 0x2545f4914f6cdd1dull + m));
  std::vector<double> zs = random_samples(std::size_t(nz + 1), 0x5851f42d4c957f2dull + m);
  zs.resize(std::size_t(n + 1), zs.back());  // padded with the last sample
  const Table tz = add_table(f.s, 0, hi, 1, std::move(zs));
  ASSERT_TRUE(tt.table && tv.table && tz.table);
  f.s.base(a, P::Translation, constant({tt.at(0, 0), tt.at(0, 1), tt.at(0, 2)}));
  f.s.base(a, P::Visible, constant({tv.at(0, 0)}));
  f.s.base(z, P::ZIndex, constant({tz.at(0, 0)}));
  const auto ct = f.s.step(a, P::Translation, f.span(0, n), table_step(f, tt, 3), 1);
  const auto cv = f.s.step(a, P::Visible, f.span(0, n), table_step(f, tv, 1), 1);
  const auto cz = f.s.step(z, P::ZIndex, f.span(late, nz), table_step(f, tz, 1), 0);
  f.finish(n);
  auto b = must_build(f);
  ASSERT_TRUE(b);
  const std::vector<Want> wants{{"translation", f.track(a, P::Translation), ct, P::Translation, n, &tt},
                                {"visible", f.track(a, P::Visible), cv, P::Visible, n, &tv},
                                {"z_index", f.track(z, P::ZIndex), cz, P::ZIndex, nz, &tz}};
  for (const Want& w : wants) bakes_the_table(*b, w);
  if (m > 4) return;
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t k = 0; k < n; ++k) {
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(k));
    for (std::uint32_t c = 0; c < 3; ++c)
      EXPECT_TRUE(same_bits(sc.nodes[a][P::Translation][c], tt.at(std::size_t(k), c))) << "frame " << k << " c " << c;
    EXPECT_TRUE(same_bits(sc.nodes[a][P::Visible][0], tv.at(std::size_t(k), 0))) << "frame " << k;
    if (k >= late) EXPECT_TRUE(same_bits(sc.nodes[z][P::ZIndex][0], tz.at(std::size_t(k - late), 0))) << "frame " << k;
  }
}

TEST(StepBake, ConstantTableReadIsExact) {
  for (std::uint32_t m : {4u, 14u, 17u}) exact_form(m);
}

TEST(StepBake, ConstantTableReadMissesOffAPowerOfTwo) {
  // The same read over [0, 25] with 26 samples: (7 / 25) * 25 is 7 + 2^-50 and (14 / 25) * 25
  // is 14 + 2^-49, so samples 7 and 14 mix in their next sample; every other sample is exact.
  // The same samples padded to 33 over [0, 32] are exact everywhere.
  std::vector<double> v(26);
  for (std::size_t j = 0; j < v.size(); ++j) v[j] = double(j);
  v[8] = 1e6;
  v[15] = -1e6;
  for (const bool power : {false, true}) {
    SCOPED_TRACE(power ? "over [0, 32]" : "over [0, 25]");
    Steps f;
    const auto z = f.s.path(0, unit_square());
    std::vector<double> samples = v;
    if (power) samples.resize(33, v.back());
    const Table t = add_table(f.s, 0, power ? 32 : 25, 1, samples);
    ASSERT_TRUE(t.table);
    f.s.base(z, P::ZIndex, constant({v[0]}));
    const auto c = f.s.step(z, P::ZIndex, f.span(0, 25), table_step(f, t, 1));
    f.finish(25);
    auto b = must_build(f);
    ASSERT_TRUE(b);
    const std::vector<double> got = samples_of(*b, f.track(z, P::ZIndex), c);
    ASSERT_EQ(got.size(), 26u);
    std::vector<std::size_t> missed;
    for (std::size_t j = 0; j < got.size(); ++j)
      if (!same_bits(got[j], v[j])) missed.push_back(j);
    EXPECT_EQ(missed, (power ? std::vector<std::size_t>{} : std::vector<std::size_t>{7, 14}));
    if (!power) {
      std::printf("over [0, 25]: sample 7 reads %.17g, sample 14 reads %.17g\n", got[7], got[14]);
      EXPECT_FALSE(same_bits(got[7], 7.0));
    }
  }
}

TEST(StepBake, ConstantTableReadTurnsANegativeZeroBeforeALargerSamplePositive) {
  // The known exception: a sample of -0 followed by one >= it reads back +0 (-0 + 0 * (b - a)
  // with b - a >= +0 is -0 + +0); followed by a negative one it stays -0 (-0 + -0), and as the
  // last sample (read at the domain's end, never interpolated) it stays -0.
  constexpr std::int64_t n = 16;
  std::vector<double> v = random_samples(std::size_t(n + 1) * 3, 7);
  v[5 * 3 + 0] = -0.0, v[6 * 3 + 0] = 1.0;    // -0, then larger: +0
  v[8 * 3 + 0] = -0.0, v[9 * 3 + 0] = -0.0;   // -0, then -0: +0
  v[10 * 3 + 0] = -3.0;                       // so the second -0, then smaller: -0
  v[10 * 3 + 1] = -0.0, v[11 * 3 + 1] = 0.0;  // -0, then +0: +0
  v[12 * 3 + 1] = -0.0, v[13 * 3 + 1] = -1.0; // -0, then smaller: -0
  v[n * 3 + 2] = -0.0;                        // the last: -0
  Steps f;
  const auto a = f.s.path(0, unit_square());
  const Table t = add_table(f.s, 0, double(n), 3, v);
  ASSERT_TRUE(t.table);
  f.s.base(a, P::Translation, constant({v[0], v[1], v[2]}));
  const auto c = f.s.step(a, P::Translation, f.span(0, n), table_step(f, t, 3));
  f.finish(n);
  auto b = must_build(f);
  ASSERT_TRUE(b);
  const std::vector<double> got = samples_of(*b, f.track(a, P::Translation), c);
  ASSERT_EQ(got.size(), std::size_t(n + 1) * 3);
  std::vector<std::size_t> differ;
  for (std::size_t k = 0; k < got.size(); ++k)
    if (!same_bits(got[k], v[k])) differ.push_back(k);
  EXPECT_EQ(differ, (std::vector<std::size_t>{5 * 3 + 0, 8 * 3 + 0, 10 * 3 + 1}));
  for (std::size_t k : {5 * 3 + 0, 8 * 3 + 0, 10 * 3 + 1}) EXPECT_TRUE(same_bits(got[k], 0.0)) << k;
  EXPECT_TRUE(same_bits(got[9 * 3 + 0], -0.0));
  EXPECT_TRUE(same_bits(got[12 * 3 + 1], -0.0));
  EXPECT_TRUE(same_bits(got[std::size_t(n) * 3 + 2], -0.0));
}

TEST(StepBake, ConstantTableWithANonFiniteNeighbourIsRefused) {
  // A non-finite sample would make 0 * (b - a) NaN for its predecessor's read, and so would
  // neighbours whose difference overflows; the build refuses either table before any step,
  // so neither read reaches a bake.
  struct Case {
    const char* name;
    double next;
    double here;
    const char* says;
  };
  const double inf = std::numeric_limits<double>::infinity();
  for (const Case& x : {Case{"inf after a sample", inf, 1.0, "holds a sample that is not finite"},
                        Case{"NaN after a sample", std::numeric_limits<double>::quiet_NaN(), 1.0,
                             "holds a sample that is not finite"},
                        Case{"a difference that overflows", 1.5e308, -1.5e308, "difference overflows"}}) {
    SCOPED_TRACE(x.name);
    Steps f;
    const auto z = f.s.path(0, unit_square());
    std::vector<double> v(17, 0.5);
    v[4] = x.here;
    v[5] = x.next;
    const Table t = add_table(f.s, 0, 16, 1, v);
    EXPECT_FALSE(t.table);
    f.s.step(z, P::ZIndex, f.span(0, 16), table_step(f, t, 1));
    f.finish(16);
    ir::Diagnostics d;
    EXPECT_FALSE(build_steps(f, d));
    const std::string m = messages(d);
    EXPECT_NE(m.find("PACKAGE_INVALID"), std::string::npos) << m;
    EXPECT_NE(m.find(x.says), std::string::npos) << m;
    EXPECT_EQ(m.find("STEP_NOT_FINITE"), std::string::npos) << m;
  }
}


// ------------------------------------------------------------------ the first sample from an instant at the start

// A StepClip starts from its predecessor's end value (tracks.h: the latest absolute writer
// ending at or before its start, by latest end, then latest start), else the base value. So a
// zero-length absolute constant Tween at the clip's start, from == to == table[0] (what the
// SDK's instant writes emit: timeline/presence.py `node.tween(prop, start=v, to=v, during=step)`
// over a beat of length 0), makes s_0 table[0] whatever the base value, and the step clip then
// plays the table back exactly from there.

/// What a first-sample scene holds besides the instant and the step clips.
struct FirstSample {
  std::int64_t f0 = 0;
  bool prior = false;   // (a) a positive absolute clip of each property ending at f0
  bool lower = false;   // (b) a lower-order step clip on another node starting at f0
  int second = 0;       // a second instant of translation at f0: 1 equal value, 2 a different one
  bool released = false;  // (f) the translation instant released
};

/// A zero-length interval at frame `from`, its length fixed.
std::uint32_t instant_at(Steps& f, std::int64_t from) {
  const std::uint32_t iv = f.s.frames(0);
  f.roots.push_back(from == 0 ? iv : f.s.seq({f.s.frames(from), iv}));
  return iv;
}

struct FirstSampleScene {
  Steps f;
  std::uint32_t a = 0, z = 0, ct = 0, cv = 0, cz = 0;
  std::int64_t n = 0;
  Table tt, tv, tz;
};

void first_sample_scene(FirstSampleScene& x, const FirstSample& w, std::uint32_t m) {
  Steps& f = x.f;
  x.n = std::int64_t(1) << m;
  const double hi = double(x.n);
  x.a = f.s.path(0, unit_square());
  x.tt = add_table(f.s, 0, hi, 3, random_samples(std::size_t(x.n + 1) * 3, 0x9e3779b97f4a7c15ull + m + 100));
  x.tv = add_table(f.s, 0, hi, 1, random_samples(std::size_t(x.n + 1), 0x2545f4914f6cdd1dull + m + 100));
  // Base values unlike table[0].
  f.s.base(x.a, P::Translation, constant({9.5, -8.25, 7.125}));
  f.s.base(x.a, P::Visible, constant({0.375}));
  const auto t0 = constant({x.tt.at(0, 0), x.tt.at(0, 1), x.tt.at(0, 2)});
  const auto v0 = constant({x.tv.at(0, 0)});
  if (w.prior) {  // ending at f0, writing something else
    const auto iv = f.span(w.f0 - 3, 3);
    f.s.tween(x.a, P::Translation, iv, constant({1, 2, 3}), constant({-4.5, 5.5, -6.5}));
    f.s.tween(x.a, P::Visible, iv, constant({0.5}), constant({0.625}));
  }
  const std::uint32_t at = instant_at(f, w.f0);
  const auto first = f.s.tween(x.a, P::Translation, at, t0, t0);
  if (w.released) f.s.track(x.a, P::Translation).clips[first]->release = true;
  f.s.tween(x.a, P::Visible, at, v0, v0);
  if (w.second == 1) f.s.tween(x.a, P::Translation, instant_at(f, w.f0), t0, t0);
  if (w.second == 2) {
    // One ulp away: a value that differs in its bytes at all (equal_steps.h) is another write.
    const double up = std::nextafter(x.tt.at(0, 0), std::numeric_limits<double>::infinity());
    const auto other = constant({up, x.tt.at(0, 1), x.tt.at(0, 2)});
    f.s.tween(x.a, P::Translation, instant_at(f, w.f0), other, other);
  }
  x.ct = f.s.step(x.a, P::Translation, f.span(w.f0, x.n), table_step(f, x.tt, 3), 1);
  x.cv = f.s.step(x.a, P::Visible, f.span(w.f0, x.n), table_step(f, x.tv, 1), 1);
  if (w.lower) {
    x.z = f.s.path(0, unit_square());
    x.tz = add_table(f.s, 0, hi, 1, random_samples(std::size_t(x.n + 1), 0x5851f42d4c957f2dull + m + 100));
    f.s.base(x.z, P::ZIndex, constant({x.tz.at(0, 0)}));
    x.cz = f.s.step(x.z, P::ZIndex, f.span(w.f0, x.n), table_step(f, x.tz, 1), 0);
  }
  f.finish(w.f0 + x.n);
}

/// The scene builds; every sample, s_0 included, is the table's, baked and played; and the
/// scene evaluator shows table[0] at f0 and table[j] at f0 + j (for the small table).
void first_sample_is_the_instants(const FirstSample& w, std::uint32_t m) {
  SCOPED_TRACE("f0 " + std::to_string(w.f0) + (w.prior ? ", a clip ending at f0" : "") +
               (w.lower ? ", a lower order" : "") + (w.second ? ", an equal second instant" : "") + ", 2^" +
               std::to_string(m) + " + 1 samples");
  FirstSampleScene x;
  first_sample_scene(x, w, m);
  Steps& f = x.f;
  auto b = must_build(f);
  ASSERT_TRUE(b);
  std::vector<Want> wants{{"translation", f.track(x.a, P::Translation), x.ct, P::Translation, x.n, &x.tt},
                          {"visible", f.track(x.a, P::Visible), x.cv, P::Visible, x.n, &x.tv}};
  if (w.lower) wants.push_back({"z_index", f.track(x.z, P::ZIndex), x.cz, P::ZIndex, x.n, &x.tz});
  for (const Want& y : wants) bakes_the_table(*b, y);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t last = m > 4 ? 0 : x.n - 1;
  for (std::int64_t j = 0; j <= last; ++j) {
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(w.f0 + j));
    for (std::uint32_t c = 0; c < 3; ++c)
      EXPECT_TRUE(same_bits(sc.nodes[x.a][P::Translation][c], x.tt.at(std::size_t(j), c)))
          << "frame f0 + " << j << " c " << c << ": " << sc.nodes[x.a][P::Translation][c];
    EXPECT_TRUE(same_bits(sc.nodes[x.a][P::Visible][0], x.tv.at(std::size_t(j), 0)))
        << "frame f0 + " << j << ": " << sc.nodes[x.a][P::Visible][0];
  }
}

TEST(StepBake, FirstSampleFromAnInstantAtTheStart) {
  for (std::uint32_t m : {4u, 14u}) first_sample_is_the_instants({}, m);
}

TEST(StepBake, FirstSampleFromAnInstantBeatsAClipEndingThere) {  // (a), under a nonzero f0 (c)
  first_sample_is_the_instants({.f0 = 5, .prior = true}, 4);
}

TEST(StepBake, FirstSampleFromAnInstantBesideALowerOrder) {  // (b)
  first_sample_is_the_instants({.lower = true}, 4);
  first_sample_is_the_instants({.f0 = 5, .prior = true, .lower = true}, 4);
}

TEST(StepBake, FirstSampleFromAnInstantUnderANonzeroStart) {  // (c)
  first_sample_is_the_instants({.f0 = 5}, 4);
  first_sample_is_the_instants({.f0 = 7}, 14);
}

TEST(StepBake, FirstSampleFromTwoEqualInstantsIsOneWrite) {  // (e)
  first_sample_is_the_instants({.second = 1}, 4);
  first_sample_is_the_instants({.f0 = 5, .second = 1}, 4);
}

/// The build's refusal of a first-sample scene, its messages.
std::string first_sample_refusal(const FirstSample& w) {
  FirstSampleScene x;
  first_sample_scene(x, w, 4);
  ir::Diagnostics d;
  EXPECT_FALSE(build_steps(x.f, d));
  return messages(d);
}

TEST(StepBake, FirstSampleFromTwoDifferentInstantsIsAmbiguous) {  // (d)
  for (std::int64_t f0 : {0, 5}) {
    const std::string m = first_sample_refusal({.f0 = f0, .second = 2});
    EXPECT_NE(m.find("AMBIGUOUS_PREDECESSOR: "), std::string::npos) << m;
    EXPECT_NE(m.find("both end last before it and neither comes first"), std::string::npos) << m;
    std::printf("two different instants at f0 = %lld:\n%s", static_cast<long long>(f0), m.c_str());
  }
}

TEST(StepBake, FirstSampleFromAReleasedInstantIsRefused) {  // (f)
  for (std::int64_t f0 : {0, 5}) {
    const std::string m = first_sample_refusal({.f0 = f0, .released = true});
    EXPECT_NE(m.find("PACKAGE_INVALID: "), std::string::npos) << m;
    EXPECT_NE(m.find("is released and solves to zero length"), std::string::npos) << m;
    std::printf("a released instant at f0 = %lld:\n%s", static_cast<long long>(f0), m.c_str());
  }
}

}  // namespace
}  // namespace palladion::eval::test
