// C3's redraw floor evaluated (package.fbs PathChoice, PathAlt, SampleMode; path_place.h): a redraw slot
// draws the alternate its Choice k selects (alternates[k - 1], 1 <= k <= n) and nothing at any other
// value; the chosen alternate's points are its place applied per point, never fused or composed with the
// node's transform; at the identity place it draws and reads exactly as the same PathData on a
// PathResource node; a box read counts the chosen alternate's placed points and nothing at the empty
// choice; a held StepClip is one value per frame at any shutter step count. What validation refuses that
// needs the package's resources is refused at build and at load.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/path_place.h"
#include "palladion/eval/range.h"
#include "palladion/eval/validate.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;
using Place = std::array<double, 6>;

constexpr Place kIdentity = {1, 0, 0, 1, 0, 0};

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, std::uint32_t frame = kWorldFrame) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = P::Translation;
  r->component = component;
  r->frame = frame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

/// A slot under `parent` whose alternates are `data` (each a PathData's bytes) placed by `places`.
std::uint32_t slot(Package& s, std::uint32_t parent, const std::vector<std::vector<std::uint8_t>>& data,
                   const std::vector<Place>& places) {
  S::PathChoiceT choice;
  for (std::size_t k = 0; k < data.size(); ++k)
    choice.alternates.emplace_back(s.ref(data[k]), S::Affine2d(flatbuffers::span<const double, 6>(places[k])));
  S::Path2DT p;
  p.source.Set(std::move(choice));
  S::NodeKindUnion kind;
  kind.Set(std::move(p));
  return s.add(std::move(kind), parent, "Slot");
}

/// Fill and stroke shown, so that a frame draws the node.
void shown(Package& s, std::uint32_t node) {
  s.base(node, P::FillOpacity, constant({1}));
  s.base(node, P::StrokeOpacity, constant({1}));
  s.base(node, P::StrokeWidth, constant({0.04}));
}

std::vector<std::uint8_t> triangle() { return path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 2, 0, 1, 3}); }
std::vector<std::uint8_t> curve() {
  return path_data({V::MoveTo, V::QuadTo, V::CubicTo}, {-1, 0, 0, 2, 1, 0, 1.5, -1, 2.5, -1, 3, 0.25});
}

/// A Choice StepClip over `frames` frames whose samples the test writes (hand_bake), track `t`.
void choice_step(Package& s, std::uint32_t node, std::uint32_t interval) {
  s.step(node, P::Choice, interval, {s.b.param(1).id});  // its samples replaced by the test's
}

/// The bake row of track `t`'s clip 0: `values`, one per frame.
HandBake hand_bake(const Package& s, std::uint32_t t, std::vector<double> values) {
  HandBake h;
  h.track = t;
  h.step = s.frame;
  h.values = std::move(values);
  return h;
}

bool same_bits(std::span<const double> a, std::span<const double> b) {
  if (a.size() != b.size()) return false;
  for (std::size_t k = 0; k < a.size(); ++k)
    if (std::bit_cast<std::uint64_t>(a[k]) != std::bit_cast<std::uint64_t>(b[k])) return false;
  return true;
}

std::vector<double> points_of(const std::vector<std::uint8_t>& bytes) {
  const auto* d = flatbuffers::GetRoot<S::PathData>(bytes.data());
  return {d->points()->begin(), d->points()->end()};
}

/// A draw's bytes but its entity.
std::vector<std::uint8_t> draw_bytes(const S::Draw2D& d) {
  auto t = std::unique_ptr<S::Draw2DT>(d.UnPack());
  t->entity = 0;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::Draw2D::Pack(fbb, t.get()));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

/// A frame's draws by overlay step.
std::vector<std::vector<const S::Draw2D*>> step_draws(const std::vector<std::uint8_t>& snap) {
  std::vector<std::vector<const S::Draw2D*>> out;
  if (const auto* steps = root(snap).overlay() ? root(snap).overlay()->steps() : nullptr)
    for (const S::OverlayStep* st : *steps) {
      out.emplace_back();
      if (st->draws())
        for (const S::Draw2D* d : *st->draws()) out.back().push_back(d);
    }
  return out;
}

std::vector<const S::Draw2D*> draws(const std::vector<std::uint8_t>& snap) {
  std::vector<const S::Draw2D*> out;
  if (const auto* steps = root(snap).overlay() ? root(snap).overlay()->steps() : nullptr)
    for (const S::OverlayStep* st : *steps)
      if (st->draws())
        for (const S::Draw2D* d : *st->draws()) out.push_back(d);
  return out;
}

// ------------------------------------------------------------------ the shared placement helper

TEST(RedrawPlacement, EachOperationIsRoundedByItselfSoFusedHostsAgree) {
  // a x + c y with a = x = 1 + 2^-30, c = 1, y = -1: the product a x is 1 + 2^-29 + 2^-60, which rounds
  // to 1 + 2^-29, so the sum is 2^-29; fused, a x + c y is 2^-29 + 2^-60. The same on y' through b and d.
  const double a = 1 + 0x1p-30, x = 1 + 0x1p-30, y = -1;
  const Place m = {a, a, 1, 1, 0, 0};
  ASSERT_NE(std::fma(a, x, 1 * y), 0x1p-29);  // the fixture tells the two apart
  const double in[2] = {x, y};
  double out[2] = {};
  place_points(in, m, out);
  EXPECT_EQ(out[0], 0x1p-29);
  EXPECT_EQ(out[1], 0x1p-29);
  // The offset is added last, rounded by itself: (2^-29) + 1 rounds to 1 + 2^-29, not (a x) + (c y + e).
  const Place offset = {a, a, 1, 1, 1, 1};
  place_points(in, offset, out);
  EXPECT_EQ(out[0], 0x1p-29 + 1.0);
  EXPECT_EQ(out[1], 0x1p-29 + 1.0);
}

TEST(RedrawPlacement, AtTheIdentityPlacementIsThePointsThemselves) {
  // placed_path at a place bit-identical to the identity is the PathData's points as they are, -0.0
  // included; the formula alone (place_points) gives the same values there, but +0.0 for -0.0: equal in
  // value, not in bytes, which is why placement is the points themselves at the identity.
  const auto bytes = path_data({V::MoveTo, V::LineTo}, {-0.0, -0.0, 0.5, -0.0});
  const auto& data = *flatbuffers::GetRoot<S::PathData>(bytes.data());
  ASSERT_TRUE(identity_place(kIdentity));
  const EvaluatedPath placed = placed_path(data, kIdentity);
  EXPECT_TRUE(same_bits(placed.points, points_of(bytes)));
  std::vector<double> formula(4);
  place_points(points_of(bytes), kIdentity, formula);
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_EQ(formula[k], placed.points[k]);  // in value
    if (placed.points[k] == 0) EXPECT_FALSE(std::signbit(formula[k])) << k;
  }
  EXPECT_FALSE(same_bits(formula, placed.points));  // not in bytes
  // -0.0 in a term is not the identity: the formula then applies.
  EXPECT_FALSE(identity_place({1, -0.0, 0, 1, 0, 0}));
  EXPECT_FALSE(identity_place({1, 0, 0, 1, 0, -0.0}));
}

TEST(RedrawPlacement, SelectionIsAnIntegerFromOneToTheAlternates) {
  EXPECT_EQ(slot_choice(1, 3), 0u);
  EXPECT_EQ(slot_choice(3, 3), 2u);
  for (const double v : {0.0, -0.0, 4.0, 1.5, -1.0, std::numeric_limits<double>::quiet_NaN(),
                         std::numeric_limits<double>::infinity()})
    EXPECT_FALSE(slot_choice(v, 3)) << v;
  EXPECT_FALSE(slot_choice(1, 0));
}

// ------------------------------------------------------------------ what a slot draws

TEST(RedrawSlot, EachFrameDrawsTheAlternateItsChoiceSelects) {
  // Entries A, A, B, none, A, C over frames 0 to 5 (then C held): A at the identity, B placed, C the
  // curve placed. Each frame's geometry is the alternate's, at the identity its resource by hash, else
  // its placed points; at the empty choice no geometry and no bounds.
  Package s;
  const auto iv = s.frames(6);
  s.t().root = iv;
  const Place place_b = {0.5, 0.25, -0.75, 2, 1.25, -3};
  const Place place_c = {-1, 0, 0, 1, 0.125, 0};
  const auto n = slot(s, 0, {triangle(), triangle(), curve()}, {kIdentity, place_b, place_c});
  const auto reference = s.path(0, triangle());
  shown(s, n);
  shown(s, reference);
  choice_step(s, n, iv);
  auto b = build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {hand_bake(s, 0, {1, 1, 2, 0, 1, 3, 3})}); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto tri_bytes = triangle();
  const auto& tri = *flatbuffers::GetRoot<S::PathData>(tri_bytes.data());
  const auto cur_bytes = curve();
  const auto& cur = *flatbuffers::GetRoot<S::PathData>(cur_bytes.data());
  const EvaluatedPath placed_b = placed_path(tri, place_b), placed_c = placed_path(cur, place_c);
  const int expect[] = {1, 1, 2, 0, 1, 3, 3};
  std::shared_ptr<const EvaluatedPath> first_b;
  for (std::int64_t f = 0; f < 7; ++f) {
    SCOPED_TRACE(f);
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f));
    const EvaluatedNode& x = sc.nodes[n];
    ASSERT_EQ(x[P::Choice][0], double(expect[f]));
    switch (expect[f]) {
      case 0:
        EXPECT_EQ(x.geometry.kind, NodeGeometry::Kind::None);
        EXPECT_TRUE(x.bounds.empty());
        EXPECT_TRUE(draws(snapshot_of(*e, f)).size() == 2u);  // the reference's fill and stroke alone
        break;
      case 1:
        EXPECT_EQ(x.geometry.kind, NodeGeometry::Kind::PathResource);
        EXPECT_EQ(x.geometry.resource, sc.nodes[reference].geometry.resource);
        break;
      case 2:
      case 3: {
        const EvaluatedPath& want = expect[f] == 2 ? placed_b : placed_c;
        ASSERT_EQ(x.geometry.kind, NodeGeometry::Kind::Path);
        EXPECT_EQ(x.geometry.path->verbs, want.verbs);
        EXPECT_TRUE(same_bits(x.geometry.path->points, want.points));
        if (expect[f] == 2) {  // made once: the same object at every frame that selects it
          if (!first_b) first_b = x.geometry.path;
          EXPECT_EQ(x.geometry.path.get(), first_b.get());
        }
        Bounds want_bounds;
        for (std::size_t k = 0; k + 1 < want.points.size(); k += 2)
          for (int axis = 0; axis < 2; ++axis) {
            want_bounds.min[axis] = std::min(want_bounds.min[axis], want.points[k + axis]);
            want_bounds.max[axis] = std::max(want_bounds.max[axis], want.points[k + axis]);
          }
        EXPECT_EQ(x.local_bounds.min[0], want_bounds.min[0]);
        EXPECT_EQ(x.local_bounds.max[1], want_bounds.max[1]);
        break;
      }
    }
  }
}

TEST(RedrawSlot, AtTheIdentityPlaceItDrawsAndReadsAsTheSamePathResource) {
  // The floor's raw form, kept for the differential against Manim CE: a slot whose chosen alternate is
  // placed by the identity, beside a PathResource node of the same PathData, the same transform and
  // style: the same geometry, bounds, draws (bytes but the entity) at 1 and 8 shutter steps, and box
  // reads, world and in a frame. Over SDK-normalised data (no -0.0); the helper's own row covers it.
  Package s;
  const auto iv = s.frames(3);
  s.t().root = iv;
  const auto g = s.group();
  s.base(g, P::Translation, constant({0.5, -1, 0}));
  s.base(g, P::Rotation, constant({0, 0, 0.3826834323650898, 0.9238795325112867}));
  const auto a = s.path(g, curve());
  const auto n = slot(s, g, {triangle(), curve()}, {{2, 0, 0, 2, 0, 0}, kIdentity});
  for (const auto x : {a, n}) {
    shown(s, x);
    s.base(x, P::Translation, constant({1.5, 0.25, 0}));
    s.base(x, P::Scale, constant({1.25, 0.75, 1}));
    s.tween(x, P::Angle, iv, constant({0}), constant({1}));
  }
  s.base(n, P::Choice, constant({2}));
  std::vector<E> boxes;
  for (const auto x : {a, n})
    for (const C ch : {C::AnchorBox, C::PointsBox})
      for (const std::uint32_t frame : {kWorldFrame, g})
        for (std::uint32_t c = 0; c < 6; ++c) boxes.push_back(read(s, x, ch, c, frame));
  // Each read taken live: a probe's opacity sums them (any consumer takes them all).
  E sum = s.b.constant(0);
  for (const E& r : boxes) sum = sum + r;
  const auto probe = s.group();
  s.base(probe, P::Opacity, expr({sum.id}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 3; ++f) {
    SCOPED_TRACE(f);
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f) + s.frame / 3);
    const EvaluatedNode &x = sc.nodes[a], &y = sc.nodes[n];
    ASSERT_EQ(y.geometry.kind, NodeGeometry::Kind::PathResource);
    EXPECT_EQ(x.geometry.resource, y.geometry.resource);
    EXPECT_EQ(std::memcmp(&x.bounds, &y.bounds, sizeof x.bounds), 0);
    EXPECT_EQ(std::memcmp(&x.local_bounds, &y.local_bounds, sizeof x.local_bounds), 0);
    const std::size_t half = boxes.size() / 2;
    for (std::size_t r = 0; r < half; ++r) {
      ASSERT_TRUE(sc.has_read[r] && sc.has_read[half + r]) << r;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(sc.reads[r]), std::bit_cast<std::uint64_t>(sc.reads[half + r])) << r;
    }
    for (const std::uint32_t steps : {1u, 8u}) {
      for (const auto& d : step_draws(snapshot_of(*e, f, steps))) {
        ASSERT_EQ(d.size(), 4u);  // a's fill and stroke, then the slot's (node order)
        for (std::size_t k = 0; k < 2; ++k) EXPECT_EQ(draw_bytes(*d[k]), draw_bytes(*d[2 + k])) << steps << " " << k;
      }
    }
  }
}

TEST(RedrawSlot, ABoxReadCountsTheChosenAlternatesPlacedPointsAndNothingForNone) {
  // A group of a slot and a square: its box over the square and the slot's chosen alternate placed and
  // carried through the slot's transform; at the empty choice the square's alone; the slot's own box
  // at the empty choice Manim's empty box (zeros), world and in a frame.
  Package s;
  const auto iv = s.frames(3);
  s.t().root = iv;
  const auto g = s.group();
  const auto sq = s.path(g, unit_square());
  const Place place = {0.5, 0, 0, 0.5, 3, 4};  // the triangle's (0, 0) (2, 0) (1, 3) at (3, 4) (4, 4) (3.5, 5.5)
  const auto n = slot(s, g, {triangle()}, {place});
  s.base(n, P::Translation, constant({1, 0, 0}));
  choice_step(s, n, iv);
  std::vector<E> reads;
  for (const std::uint32_t frame : {kWorldFrame, g}) {
    for (std::uint32_t c = 0; c < 6; ++c) reads.push_back(read(s, g, C::PointsBox, c, frame));
    for (std::uint32_t c = 0; c < 6; ++c) reads.push_back(read(s, n, C::AnchorBox, c, frame));
  }
  E sum = s.b.constant(0);
  for (const E& r : reads) sum = sum + r;
  const auto probe = s.group();
  s.base(probe, P::Opacity, expr({sum.id}));
  s.base(g, P::Translation, constant({0, 1, 0}));
  auto b = build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {hand_bake(s, 0, {1, 0, 1, 1})}); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  (void)sq;
  for (std::int64_t f = 0; f < 2; ++f) {
    SCOPED_TRACE(f);
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f));
    const bool none = f == 1;
    for (int framed = 0; framed < 2; ++framed) {
      const double up = framed ? 0 : 1;  // the group's translation, in world answers only
      const std::size_t at = std::size_t(framed) * 12;
      // The group's points box: the square's, and the triangle placed then moved by 1 in x.
      const std::array<double, 6> group = none ? std::array<double, 6>{-1, -1 + up, 0, 1, 1 + up, 0}
                                               : std::array<double, 6>{-1, -1 + up, 0, 5, 5.5 + up, 0};
      for (std::size_t c = 0; c < 6; ++c) EXPECT_EQ(sc.reads[at + c], group[c]) << framed << " " << c;
      const std::array<double, 6> own = none ? std::array<double, 6>{0, 0, 0, 0, 0, 0}
                                             : std::array<double, 6>{4, 4 + up, 0, 5, 5.5 + up, 0};
      for (std::size_t c = 0; c < 6; ++c) EXPECT_EQ(sc.reads[at + 6 + c], own[c]) << framed << " " << c;
    }
  }
}

TEST(RedrawSlot, AHeldPoseIsOnePerFrameAtAnyShutterStepCount) {
  // A slot whose Choice steps every frame and whose Translation is a held StepClip: every shutter
  // step of frame k draws frame k's entry at frame k's position, at 1 and 8 steps.
  Package s;
  const auto iv = s.frames(4);
  s.t().root = iv;
  const Place p2 = {1, 0, 0, 1, 0.5, 0};
  const auto n = slot(s, 0, {triangle(), triangle()}, {kIdentity, p2});
  shown(s, n);
  choice_step(s, n, iv);
  s.step(n, P::Translation, iv, {(s.b.param(1) + 1.0).id, s.b.param(2).id, s.b.param(3).id});
  s.pkg->composition->tracks[1]->clips[0]->content.AsStepClip()->sample_mode = S::SampleMode::Hold;
  auto b = build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {hand_bake(s, 0, {1, 2, 1, 2, 1})}); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 4; ++f) {
    SCOPED_TRACE(f);
    const EvaluatedScene start = e->evaluate(e->grid().frame_start(f));
    for (int k = 1; k < 8; ++k) {
      const EvaluatedScene at = e->evaluate(e->grid().frame_start(f) + s.frame * k / 8);
      EXPECT_EQ(at.nodes[n][P::Choice][0], start.nodes[n][P::Choice][0]);
      EXPECT_EQ(at.nodes[n][P::Translation][0], start.nodes[n][P::Translation][0]);
      EXPECT_EQ(at.nodes[n].geometry.kind, start.nodes[n].geometry.kind);
      EXPECT_EQ(at.nodes[n].geometry.path.get(), start.nodes[n].geometry.path.get());
    }
    const auto one = draws(snapshot_of(*e, f, 1)), eight = draws(snapshot_of(*e, f, 8));
    ASSERT_FALSE(one.empty());
    ASSERT_EQ(eight.size() % one.size(), 0u);
    for (std::size_t k = 0; k < eight.size(); ++k)
      EXPECT_EQ(draw_bytes(*eight[k]), draw_bytes(*one[k % one.size()])) << k;
  }
}

// ------------------------------------------------------------------ refused with the resources

/// `later` writes the package after the build's validation, as a later stage would: the build's
/// publication (finish) refuses it with `message`, and so does loading the package closed without
/// finish's checks (closed_so_far), the scene evaluator's creation and the range evaluator's alike.
void expect_refused_after_validation(Package& s, const std::function<void(ir::PackageBuild&)>& later,
                                     const std::string& message) {
  const std::vector<std::uint8_t> wire = s.wire();
  ir::Diagnostics d;
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
              ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d))
      << messages(d);
  later(*pb);
  {
    ir::Diagnostics f;
    EXPECT_FALSE(pb->finish(f));
    EXPECT_NE(messages(f).find(message), std::string::npos) << messages(f);
  }
  auto so_far = pb->closed_so_far(d);
  ASSERT_TRUE(so_far) << messages(d);
  Built b;
  b.file = std::move(so_far->file);
  b.container = ir::parse_container(b.file, ir::Verify::Full, d);
  ASSERT_TRUE(b.container) << messages(d);
  {
    ir::Diagnostics e;
    EXPECT_FALSE(SceneEvaluator::create(*b.container, e));
    EXPECT_NE(messages(e).find(message), std::string::npos) << messages(e);
  }
  {
    ir::Diagnostics r;
    EXPECT_FALSE(RangeEvaluator::create(*b.container, r));
    EXPECT_NE(messages(r).find(message), std::string::npos) << messages(r);
  }
}

TEST(RedrawSlot, WhatTheResourcesShowIsRefusedAtBuildAndAtLoad) {
  // An alternate with no points, a point that is not finite: at build (the validate stage) and at load
  // (a package written after it). A Choice sample that selects no alternate: at load (the bake is a
  // later stage's), as 4 of 3 alternates, 1.5 and NaN.
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::string empty_message =
      "PACKAGE_INVALID: Slot (node 1): a redraw slot's alternates[1] has no points (resource ";
  const std::string nan_message = "PACKAGE_INVALID: Slot (node 1): a redraw slot's alternates[1] holds a point that "
                                  "is not finite (resource ";
  for (const bool empty : {true, false}) {
    auto make = [&](Package& s) {
      s.t().root = s.frames(2);
      return slot(s, 0, {triangle(), empty ? path_data({}, {}) : path_data({V::MoveTo}, {nan, 0})},
                  {kIdentity, kIdentity});
    };
    {  // at build
      Package s;
      make(s);
      ir::Diagnostics d;
      EXPECT_FALSE(ir::build_package(s.wire(), d));
      EXPECT_NE(messages(d).find(empty ? empty_message : nan_message), std::string::npos) << messages(d);
    }
    {  // written after validation, as a later stage would: refused by the build's publication, and at load
      Package s;
      s.t().root = s.frames(2);
      const auto n = slot(s, 0, {triangle(), triangle()}, {kIdentity, kIdentity});
      auto later = [&](ir::PackageBuild& pb) {
        const auto bytes = empty ? path_data({}, {}) : path_data({V::MoveTo}, {nan, 0});
        const std::uint32_t r = pb.add_resource(std::vector<std::uint8_t>(bytes));
        pb.object().composition->nodes[n]->kind.AsPath2D()->source.AsPathChoice()->alternates[1] =
            S::PathAlt(S::ResourceRef(r), S::Affine2d(flatbuffers::span<const double, 6>(kIdentity)));
      };
      expect_refused_after_validation(s, later, empty ? empty_message : nan_message);
    }
  }
  for (const double v : {4.0, 1.5, nan}) {
    SCOPED_TRACE(v);
    Package s;
    const auto iv = s.frames(3);
    s.t().root = iv;
    const auto n = slot(s, 0, {triangle(), triangle(), curve()}, {kIdentity, kIdentity, kIdentity});
    choice_step(s, n, iv);
    char text[32];
    const std::string shown_v = std::isnan(v) ? "nan" : std::string(text, std::to_chars(text, text + 32, v).ptr);
    expect_refused_after_validation(
        s, [&](ir::PackageBuild& pb) { add_bakes(pb, {hand_bake(s, 0, {1, 2, v, 3})}); },
        "PACKAGE_INVALID: Slot (node 1): Composition.tracks[0].clips[0]'s sample 2 is " + shown_v +
            ", which selects no alternate: a redraw slot's Choice sample is an integer from 0 (none) to 3, the number "
            "of its alternates (C3's redraw floor)");
  }
}

TEST(RedrawSlot, APackageWithoutASlotOrAHeldClipIsUnchanged) {
  // No slot and no held clip: the evaluator holds no slot state, and every StepClip mixes as before
  // (scene_test's AHeldStepClip... covers the values; this, that nothing is prepared for the floor).
  Package s;
  const auto iv = s.frames(3);
  s.t().root = iv;
  const auto a = s.path(0, unit_square());
  s.step(a, P::Opacity, iv, {(s.b.param(1) * 0.5).id});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto& impl = impl_of(*e);
  for (const NodePrep& p : impl.nodes) {
    EXPECT_FALSE(p.slot);
    EXPECT_FALSE(p.entries);
  }
  for (const TrackEval& tr : impl.tracks)
    for (const ClipEval& c : tr.clips) EXPECT_FALSE(c.copies);
}

// ------------------------------------------------------------------ performance (run by hand)

/// A polygon of `points` points, rotated by `k` (no two alternates alike).
std::vector<std::uint8_t> polygon(std::uint32_t points, std::uint32_t k) {
  std::vector<V> verbs{V::MoveTo};
  std::vector<double> xy;
  for (std::uint32_t j = 0; j < points; ++j) {
    const double a = 6.283185307179586 * (double(j) / points) + 1e-4 * k;
    xy.push_back(std::cos(a));
    xy.push_back(std::sin(a));
    if (j) verbs.push_back(V::LineTo);
  }
  verbs.push_back(V::Close);
  return path_data(verbs, xy);
}

TEST(RedrawSlotPerf, DISABLED_TenThousandAlternatesChangingEveryFrame) {
  // A slot of 10,000 alternates (64-point polygons, placed), its Choice a new one each frame, against a
  // PathResource node of one such polygon whose Translation steps every frame: evaluation per frame
  // (first pass: each entry placed at its first selection; second: memoised), a box read per read, and
  // the memo's resident bytes.
  constexpr std::uint32_t kAlternates = 10'000, kPoints = 64;
  auto run = [&](bool slotted) {
    Package s;
    const auto iv = s.frames(kAlternates);
    s.t().root = iv;
    std::uint32_t n = 0;
    std::vector<double> samples{1};
    if (slotted) {
      std::vector<std::vector<std::uint8_t>> data;
      std::vector<Place> places;
      for (std::uint32_t k = 0; k < kAlternates; ++k) {
        data.push_back(polygon(kPoints, k));
        places.push_back({1.5, 0.25, -0.25, 1.5, 0.001 * k, -0.002 * k});
      }
      n = slot(s, 0, data, places);
      choice_step(s, n, iv);
      for (std::uint32_t k = 1; k <= kAlternates; ++k) samples.push_back(double(k));
    } else {
      n = s.path(0, polygon(kPoints, 0));
      s.step(n, P::Translation, iv, {(s.b.param(1) + 0.001).id, s.b.param(2).id, s.b.param(3).id});
    }
    std::vector<E> reads;
    for (std::uint32_t c = 0; c < 6; ++c) reads.push_back(read(s, n, C::AnchorBox, c));
    E sum = s.b.constant(0);
    for (const E& r : reads) sum = sum + r;
    s.base(s.group(), P::Opacity, expr({sum.id}));
    auto b = slotted ? build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {hand_bake(s, 0, samples)}); }) : build(s);
    if (!b) return;
    auto e = evaluator(*b);
    if (!e) return;
    using Clock = std::chrono::steady_clock;
    double pass[2] = {};
    for (int k = 0; k < 2; ++k) {
      const auto t0 = Clock::now();
      for (std::uint32_t f = 0; f < kAlternates; ++f) (void)e->evaluate(e->grid().frame_start(f));
      pass[k] = std::chrono::duration<double, std::micro>(Clock::now() - t0).count() / kAlternates;
    }
    // A box read per read, over one evaluated frame: the read's computation alone.
    const auto& impl = impl_of(*e);
    EvaluatedScene sc = e->evaluate(e->grid().frame_start(kAlternates / 2));
    const std::uint32_t r = 0;
    constexpr int kReads = 200'000;
    double sink = 0;
    const auto t0 = Clock::now();
    for (int k = 0; k < kReads; ++k) sink += impl.read_box(impl.read_entries[r], StepScene(sc), Activation{})[0];
    const double per_read = std::chrono::duration<double, std::nano>(Clock::now() - t0).count() / kReads;
    std::size_t memo = 0;
    if (slotted)
      for (std::uint32_t k = 0; k < kAlternates; ++k)
        if (const auto& placed = impl.nodes[n].entries[k].placed)
          memo += sizeof(EvaluatedPath) + placed->verbs.capacity() + placed->points.capacity() * sizeof(double);
    std::printf("%s: eval %.3f us/frame (first pass), %.3f us/frame (memoised); box read %.1f ns/read; memo %zu bytes"
                " (sink %g)\n",
                slotted ? "slot of 10,000 alternates" : "one PathResource node", pass[0], pass[1], per_read, memo,
                sink);
  };
  run(false);
  run(true);
}

/// The validation scan a slot's pool costs at each boundary that runs check_redraw_slots (validation at
/// load and at build, the build's publication, the range evaluator's creation): `alternates` distinct
/// polygons of `points` points, timed alone and beside the build and the evaluator's creation it is part of.
void scan_row(std::uint32_t alternates, std::uint32_t points) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  Package s;
  const auto iv = s.frames(4);
  s.t().root = iv;
  std::vector<std::vector<std::uint8_t>> data;
  std::vector<Place> places;
  std::size_t bytes = 0;
  for (std::uint32_t k = 0; k < alternates; ++k) {
    data.push_back(polygon(points, k));
    bytes += data.back().size();
    places.push_back({1, 0, 0, 1, 0.001 * k, 0});
  }
  const auto n = slot(s, 0, data, places);
  s.base(n, P::Choice, constant({1}));
  data.clear();
  auto t0 = Clock::now();
  auto b = build(s);
  const double built = ms(t0);
  if (!b) return;
  const PackageResources resources{[&](std::uint32_t r) { return b->container->resource(r); },
                                   std::uint32_t(b->container->resources.size())};
  double scan = 1e300;
  for (int k = 0; k < 3; ++k) {
    ir::Diagnostics d;
    t0 = Clock::now();
    const bool ok = check_redraw_slots(*b->container->package(), d, &resources);
    scan = std::min(scan, ms(t0));
    if (!ok) std::printf("refused: %s\n", messages(d).c_str());
  }
  double structural = 1e300;
  for (int k = 0; k < 3; ++k) {
    ir::Diagnostics d;
    t0 = Clock::now();
    check_redraw_slots(*b->container->package(), d, nullptr);
    structural = std::min(structural, ms(t0));
  }
  t0 = Clock::now();
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b->container, d);
  const double created = ms(t0);
  std::printf("pool of %u alternates x %u points (%.1f MB of PathData): scan with points %.2f ms, structural only "
              "%.2f ms; C++ build %.1f ms; evaluator creation %.1f ms (%s)\n",
              alternates, points, double(bytes) / 1e6, scan, structural, built, created, e ? "ok" : "refused");
}

TEST(RedrawSlotPerf, DISABLED_TheValidationScanAtEachBoundary) {
  scan_row(10'000, 64);     // the 10,000-alternate fixture
  scan_row(10'000, 1'100);  // about 177 MB of PathData: the largest owner scene's pool (S14_Payoff's fit)
}

}  // namespace
}  // namespace palladion::eval::test
