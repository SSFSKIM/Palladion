// A surface coloured by value (C5; package.fbs ColorBy) from a package to a frame's snapshot: the range the build finds
// where the author states none, what a frame holds, and what is refused by name.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::SurfaceValue;

S::SurfaceT& surface_of(Package& s, std::uint32_t n) { return *s.pkg->composition->nodes[n]->kind.AsSurface(); }

S::ColorByT& color(Package& s, std::uint32_t n, V value, bool automatic = true, double low = 0, double high = 0) {
  auto c = std::make_unique<S::ColorByT>();
  c->value = value;
  c->palette = {S::PaletteStop(0, S::Vec3(0, 0, 1)), S::PaletteStop(1, S::Vec3(1, .5, 0))};
  c->automatic = automatic;
  c->low = low;
  c->high = high;
  surface_of(s, n).color_by = std::move(c);
  return *surface_of(s, n).color_by;
}

/// Over u in [0, 1] and v in [0, 2]: the point (u, v, z).
std::uint32_t sheet(Package& s, const std::function<E(Builder&, E, E)>& z) {
  const E u = s.b.param(0), v = s.b.param(1);
  return s.surface(0, u, v, z(s.b, u, v), 33);
}

const S::ColorRange* range(const ir::Container& c) {
  const auto* r = c.package()->baked()->color_ranges();
  return r && r->size() == 1 ? r->Get(0) : nullptr;
}

TEST(ColorBy, TheRangeIsTheScenesAndLeavesOutAThirtiethAtEitherEnd) {
  Package s;
  const std::uint32_t n = sheet(s, [](Builder& b, E u, E) { return u * b.time(); });
  s.camera();
  color(s, n, V::Z);
  s.t().root = s.frames(61);
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const S::ColorRange* r = range(*b->container);
  ASSERT_TRUE(r);
  EXPECT_EQ(r->node(), n);
  EXPECT_GE(r->low(), 0);
  EXPECT_LT(r->low(), 0.02);
  EXPECT_GT(r->high(), 0.6);  // of a height that ends at 1, reached at one edge of the last frame
  EXPECT_LT(r->high(), 1.0);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 30, 60}) {
    const auto bytes = snapshot_of(*e, f);
    EXPECT_EQ(messages(ir::validate_snapshot(bytes, 1)), "");
    const S::Material* m = root(bytes).tier1()->draws()->Get(0)->material();
    ASSERT_TRUE(m->color_by());
    EXPECT_EQ(m->color_by()->low(), float(r->low()));
    EXPECT_EQ(m->color_by()->high(), float(r->high()));
    EXPECT_EQ(m->color_by()->stops()->places()->size(), 2u);
    EXPECT_EQ(m->base_color()->x(), 0);
  }
}

TEST(ColorBy, AFarValueOnLittleAreaTakesNoPartOfTheRange) {
  Package s;
  const std::uint32_t n = sheet(s, [](Builder& b, E u, E) { return b.constant(1.0) / (u + b.constant(1e-6)); });
  s.camera();
  color(s, n, V::Z);
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b && range(*b->container));
  EXPECT_LT(range(*b->container)->high(), 1e7);
  EXPECT_TRUE(std::isfinite(range(*b->container)->low()));
}

TEST(ColorBy, TheRangeIsOfTheFramesThatShowTheSurfaceHoweverFew) {
  // Shown on the 20 frames from 1010 of 2000, between two instants of an even grid, while it grows from 0 to 1.
  for (const P property : {P::Visible, P::Opacity}) {
    Package s;
    const std::uint32_t n = sheet(s, [](Builder& b, E u, E) { return u * (b.time() * 60 - 1010) / 20; });
    s.camera();
    color(s, n, V::Z);
    s.base(n, property, constant({0}));
    const auto before = s.frames(1010), during = s.frames(20), after = s.frames(970);
    s.tween(n, property, during, constant({1}), constant({1}));
    s.tween(n, property, after, constant({0}), constant({0}));
    s.t().root = s.seq({before, during, after});
    const auto b = build(s);
    ASSERT_TRUE(b && b->container);
    const S::ColorRange* r = range(*b->container);
    ASSERT_TRUE(r);
    EXPECT_NEAR(r->low(), .01, .02);
    EXPECT_GT(r->high(), .6);
    EXPECT_LT(r->high(), 1);
  }
}

TEST(ColorBy, ABumpOnAFlatSheetHasAColourOfItsOwn) {
  Package s;
  const std::uint32_t n = sheet(s, [](Builder& b, E u, E v) { return max(u + v - 2.98, b.constant(0)); });
  s.camera();
  color(s, n, V::Z);
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b && range(*b->container));
  EXPECT_EQ(range(*b->container)->low(), 0);
  EXPECT_NEAR(range(*b->container)->high(), .02, 1e-9);
}

TEST(ColorBy, WhatRoundingLeavesOfAFlatSheetIsNoRange) {
  // r cos(pi / 2), and cos^2 + sin^2 - 1: flat as written, not as computed.
  const std::function<E(Builder&, E, E)> flat[] = {
      [](Builder& b, E u, E) { return u * cos(b.constant(std::acos(-1.0) / 2)); },
      [](Builder&, E u, E) { return cos(u * 6) * cos(u * 6) + sin(u * 6) * sin(u * 6) - 1; },
      [](Builder&, E u, E) { return u * 1e-7; },
  };
  for (const auto& z : flat) {
    Package s;
    color(s, sheet(s, z), V::Z);
    s.camera();
    s.t().root = s.frames(1);
    const auto b = build(s);
    ASSERT_TRUE(b && range(*b->container));
    EXPECT_EQ(range(*b->container)->low(), range(*b->container)->high());
  }
  Package s;  // a low one is still a range
  color(s, sheet(s, [](Builder&, E u, E) { return u * 1e-4; }), V::Z);
  s.camera();
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b && range(*b->container));
  EXPECT_GT(range(*b->container)->high(), .9e-4);
}

TEST(ColorBy, ASnapshotOfAValueThatIsNotDrawnIsRefused) {
  Package s;
  color(s, sheet(s, [](Builder&, E u, E) { return u; }), V::Z);
  s.camera();
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto says = [&](const std::function<void(S::ValueColorT&)>& change) {
    std::unique_ptr<S::FrameSnapshotT> t(root(bytes).UnPack());
    change(*t->tier1->draws[0]->material->color_by);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::FrameSnapshot::Pack(fbb, t.get()));
    return messages(ir::validate_snapshot(std::span<const std::uint8_t>(fbb.GetBufferPointer(), fbb.GetSize()), 1));
  };
  EXPECT_EQ(says([](S::ValueColorT&) {}), "");
  EXPECT_NE(says([](S::ValueColorT& c) { c.value = V::Vertex; }).find("color_by.value"), std::string::npos);
  EXPECT_NE(says([](S::ValueColorT& c) { c.low = std::nanf(""); }).find("color_by.low"), std::string::npos);
  EXPECT_NE(says([](S::ValueColorT& c) { std::swap(c.stops->places[0], c.stops->places[1]); }).find("color_by.stops"),
            std::string::npos);
  EXPECT_NE(says([](S::ValueColorT& c) { c.stops->places[1] = 2; }).find("color_by.stops"), std::string::npos);
}

TEST(ColorBy, AFormulasOwnNumberIsMeasuredAndIsAnOutputOfItsKernel) {
  Package s;
  const std::uint32_t n = sheet(s, [](Builder&, E u, E) { return u; });
  color(s, n, V::Formula).formula = (s.b.param(1) * 10 + s.b.time()).id;
  s.camera();
  s.t().root = s.frames(1);
  const auto b = build(s);
  ASSERT_TRUE(b && range(*b->container));
  EXPECT_NEAR(range(*b->container)->low(), .6, .7);  // v from 0 to 2, and a grid's rows
  EXPECT_NEAR(range(*b->container)->high(), 19.4, .7);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const KernelInfo& k = impl_of(*e).nodes[n].kernel;
  EXPECT_NE(k.value, kNone);
  EXPECT_EQ(k.leaves.size(), 1u);  // the time, which the shape does not read
  EXPECT_TRUE(impl_of(*e).nodes[n].surface_varies);
}

TEST(ColorBy, AMeshIsMeasuredByTheNumbersOfItsVertices) {
  for (const bool numbers : {true, false}) {
    Package s;
    const std::uint32_t n = s.mesh(0);
    flatbuffers::FlatBufferBuilder fb;
    const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0}, values{-3, 5, 1};
    const std::vector<std::uint32_t> at{0, 1, 2};
    fb.Finish(S::CreateMeshDataDirect(fb, &p, nullptr, nullptr, &at, numbers ? &values : nullptr));
    surface_of(s, n).source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
    color(s, n, V::Vertex);
    s.camera();
    s.t().root = s.frames(1);
    if (numbers) {
      const auto b = build(s);
      ASSERT_TRUE(b && range(*b->container));
      EXPECT_EQ(range(*b->container)->low(), -3);
      EXPECT_EQ(range(*b->container)->high(), 5);
      continue;
    }
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find("its mesh has no numbers"), std::string::npos) << messages(d);
  }
}

TEST(ColorBy, ASceneTellsWhichMeshHasColoursAtItsVertices) {
  for (const bool colored : {true, false}) {
    Package s;
    s.mesh(0);
    const std::uint32_t n = s.mesh(0);
    s.camera();
    s.t().root = s.frames(1);
    S::MeshDataT mesh;
    mesh.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0}, mesh.indices = {0, 1, 2};
    if (colored) mesh.colors = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(S::MeshData::Pack(fb, &mesh));
    surface_of(s, n).source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    EXPECT_EQ(e->colored_by_vertices(), colored ? std::int32_t(n) : -1);
  }
}

TEST(ColorBy, AMeshIsMeasuredByItsVerticesAndAStatedRangeIsKept) {
  Package s;
  const std::uint32_t a = s.mesh(0);
  s.camera();
  color(s, a, V::X);
  s.t().root = s.frames(1);
  auto b = build(s);
  ASSERT_TRUE(b && range(*b->container));
  EXPECT_EQ(range(*b->container)->low(), 0);
  EXPECT_EQ(range(*b->container)->high(), 1);
  Package t;
  color(t, t.mesh(0), V::Y, false, 4, -2);
  t.camera();
  t.t().root = t.frames(1);
  b = build(t);
  ASSERT_TRUE(b && b->container);
  EXPECT_FALSE(range(*b->container));
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* c = root(bytes).tier1()->draws()->Get(0)->material()->color_by();
  EXPECT_EQ(c->low(), 4);
  EXPECT_EQ(c->high(), -2);
}

TEST(ColorBy, WhatCannotBeReadIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(S::ColorByT&)> change;
  };
  const Case cases[] = {
      {"has no colours", [](S::ColorByT& c) { c.palette.clear(); }},
      {"before the one it follows", [](S::ColorByT& c) { std::swap(c.palette[0], c.palette[1]); }},
      {"outside [0, 1]", [](S::ColorByT& c) { c.palette[1] = S::PaletteStop(1, S::Vec3(1.5, 0, 0)); }},
      {"not finite", [](S::ColorByT& c) { c.automatic = false, c.high = std::nan(""); }},
      {"beside the build's", [](S::ColorByT& c) { c.high = 1; }},
      {"has no formula", [](S::ColorByT& c) { c.value = V::Formula; }},
      {"has a formula that nothing reads", [](S::ColorByT& c) { c.formula = 0; }},
      {"a surface of this kind has not", [](S::ColorByT& c) { c.value = V::Vertex; }},
  };
  for (const Case& c : cases) {
    Package s;
    c.change(color(s, sheet(s, [](Builder&, E u, E) { return u; }), V::Z));
    s.camera();
    s.t().root = s.frames(1);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find("SURFACE_COLOR_INVALID"), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
