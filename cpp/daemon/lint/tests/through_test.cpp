#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "../src/solids.h"
#include "palladion/daemon/lint/lint.h"
#include "scene_build.h"
#include "table_build.h"

namespace {

namespace lint = palladion::daemon::lint;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace et = palladion::eval::test;
using et::constant;
using P = S::PropertyId;

constexpr std::int64_t kSecond = 60;

std::uint32_t mesh(et::Package& p, const std::vector<double>& points, const std::vector<std::uint32_t>& corners, std::uint32_t parent = 0) {
  const std::uint32_t n = p.mesh(parent);
  p.pkg->composition->nodes[n]->kind.AsSurface()->source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(p.ref(et::mesh_data(points, corners)));
  return n;
}

/// A box about its own origin, its faces to the outside.
std::uint32_t box(et::Package& p, double x, double y, double z, std::uint32_t parent = 0) {
  std::vector<double> points;
  for (int k = 0; k < 8; ++k) points.insert(points.end(), {k & 1 ? x / 2 : -x / 2, k & 2 ? y / 2 : -y / 2, k & 4 ? z / 2 : -z / 2});
  return mesh(p, points, {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5}, parent);
}

/// A sheet in the plane of x and y, facing up.
std::uint32_t sheet(et::Package& p, double x, double y) {
  return mesh(p, {-x / 2, -y / 2, 0, x / 2, -y / 2, 0, x / 2, y / 2, 0, -x / 2, y / 2, 0}, {0, 1, 2, 0, 2, 3});
}

/// A camera at (6, -9, 5), z up, looking at the origin.
std::uint32_t camera(et::Package& p) {
  const double back[3] = {6 / std::sqrt(142.), -9 / std::sqrt(142.), 5 / std::sqrt(142.)};
  const double l = std::hypot(back[0], back[1]), right[3] = {-back[1] / l, back[0] / l, 0};
  const double up[3] = {back[1] * right[2] - back[2] * right[1], back[2] * right[0] - back[0] * right[2], back[0] * right[1] - back[1] * right[0]};
  const double w = std::sqrt(1 + right[0] + up[1] + back[2]) / 2;
  const std::uint32_t c = p.camera();
  p.base(c, P::Translation, constant({6, -9, 5}));
  p.base(c, P::Rotation, constant({(up[2] - back[1]) / (4 * w), (back[0] - right[2]) / (4 * w), (right[1] - up[0]) / (4 * w), w}));
  p.base(c, P::VerticalFov, constant({.7}));
  return c;
}

ir::Diagnostics lint_of(et::Package& p) {
  ir::Diagnostics d;
  auto built = et::build(p);
  if (!built) return d;
  auto e = et::evaluator(*built);
  if (e) lint::lint(*built->container, *e, d);
  return d;
}
std::vector<ir::Diagnostic> found(et::Package& p) {
  std::vector<ir::Diagnostic> out;
  const ir::Diagnostics d = lint_of(p);
  EXPECT_FALSE(d.has_errors()) << et::messages(d);
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == "GOES_THROUGH") out.push_back(x);
  return out;
}

/// `node` goes from x = `from` to x = `to` in a second, and stays there for two.
void go(et::Package& p, std::uint32_t node, double from, double to, double y = 0, double z = 0) {
  const std::uint32_t first = p.frames(kSecond), rest = p.frames(2 * kSecond);
  p.t().root = p.seq({first, rest});
  p.tween(node, P::Translation, first, constant({from, y, z}), constant({to, y, z}));
}

/// Plates that a formula holds back have all their triangles in one point: thousands in a leaf of the tree, each held against as
/// many of another such surface, took minutes a film.
TEST(Through, WhatHasNoAreaIsNotInTheTree) {
  const lint::Shape plates(145, 400, [](std::span<const lint::Shape::Place> places, std::span<double> out) {
    for (std::size_t i = 0; i < places.size(); ++i) {
      const auto [a, b] = places[i];
      const double r = b == 1 || b == 2 ? 1 : 0, w = 2 * M_PI * a / 144;
      out[3 * i] = r * std::cos(w), out[3 * i + 1] = r * std::sin(w), out[3 * i + 2] = double(b / 2);
    }
  });
  const auto& tree = plates.tree();
  EXPECT_EQ(plates.triangles(), 144u * 399 * 2);
  EXPECT_EQ(tree.order.size(), 144u * 4);  // two faces, and a rim of two to a side
  for (const auto& n : tree.nodes) EXPECT_LE(n.count, 4u);
  // However small beside the whole: a point far off is nothing to the others.
  const std::vector<double> points{0, 0, 0, 1, 0, 0, 0, 1, 0, 1e9, 0, 0};
  const std::vector<std::uint32_t> corners{0, 1, 2};
  EXPECT_EQ(lint::Shape(points, corners, false).tree().order.size(), 1u);
}

TEST(Through, APlateThatGoesThroughAWall) {
  et::Package p;
  camera(p);
  const std::uint32_t wall = box(p, .3, 3, 2), plate = box(p, 1, .1, 1);
  p.pkg->composition->nodes[wall]->provenance = et::at_line(12);
  p.pkg->composition->nodes[plate]->provenance = et::at_line(34);
  go(p, plate, -3, 3, 0, 1);  // along the upper edge of the wall, where one sees it from both sides
  const auto d = found(p);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_EQ(d[0].line, 34u);
  EXPECT_NE(d[0].message.find(":12)"), std::string::npos) << d[0].message;
  EXPECT_GT(d[0].measured, .03);
  EXPECT_GE(d[0].time_start, 0);
}

TEST(Through, NotWhatOnlyDipsIn) {
  et::Package p;
  camera(p);
  box(p, 2, 3, 2);
  const std::uint32_t plate = box(p, 1, .1, 1);
  const std::uint32_t in = p.frames(kSecond), out = p.frames(kSecond);
  p.t().root = p.seq({in, out});
  p.tween(plate, P::Translation, in, constant({3, 0, 1}), constant({1.2, 0, 1}));
  p.tween(plate, P::Translation, out, constant({1.2, 0, 1}), constant({3, 0, 1}));
  EXPECT_TRUE(found(p).empty());
}

TEST(Through, NotWhatComesToRestThere) {
  et::Package p;
  camera(p);
  box(p, .3, 3, 2);
  go(p, box(p, 1, .1, 1), -3, 0, 0, 1);
  EXPECT_TRUE(found(p).empty());
}

TEST(Through, NotWhatStandsInEachOtherFromTheStart) {
  et::Package p;
  camera(p);
  box(p, .3, 3, 2);
  go(p, box(p, 1, .1, 1), 0, 3, 0, 1);
  EXPECT_TRUE(found(p).empty());

  et::Package q;  // in the middle of a large triangle, far from its sides
  camera(q);
  q.base(sheet(q, 8, 8), P::Rotation, constant({0, std::sqrt(.5), 0, std::sqrt(.5)}));
  go(q, box(q, .8, .8, .8), 0, 3, -2, 1);
  EXPECT_TRUE(found(q).empty());
}

TEST(Through, NotWhatStaysInEachOtherForSeconds) {
  for (const bool longer : {true, false}) {
    et::Package p;
    camera(p);
    box(p, .3, 3, 2);
    const std::uint32_t bar = box(p, 6, .3, .3), t = p.frames((longer ? 12 : 4) * kSecond);
    p.t().root = p.seq({t});
    p.tween(bar, P::Translation, t, constant({-5, 0, .8}), constant({5, 0, .8}));
    EXPECT_EQ(found(p).empty(), longer);
  }
}

TEST(Through, NotWhatFallsIntoTheGround) {
  for (const bool ground : {true, false}) {
    et::Package p;
    camera(p);
    const std::uint32_t floor = sheet(p, 8, 8);
    if (!ground) p.base(floor, P::Rotation, constant({0, std::sqrt(.5), 0, std::sqrt(.5)}));  // stands on its edge: a curtain
    const std::uint32_t ball = box(p, .8, .8, .8);
    const std::uint32_t t = p.frames(kSecond);
    p.t().root = p.seq({t});
    p.tween(ball, P::Translation, t, ground ? constant({0, 0, 2}) : constant({2, -3, 0}), ground ? constant({0, 0, -2}) : constant({-2, -3, 0}));
    EXPECT_EQ(found(p).empty(), ground);
  }
}

TEST(Through, NotWhatNobodySees) {
  et::Package p;
  camera(p);
  box(p, .3, 3, 2);
  go(p, box(p, 1, .1, 1), -3, 3, 0, 1);
  const std::uint32_t screen = box(p, 6, .1, 6);
  p.base(screen, P::Translation, constant({2, -4, 2}));
  EXPECT_TRUE(found(p).empty());
}

TEST(Through, NotWhatLiesBeyondWhatTheCameraSees) {
  for (const bool beyond : {true, false}) {
    et::Package p;
    p.base(camera(p), P::FarClip, constant({beyond ? 8. : 30.}));
    box(p, .3, 3, 2);
    go(p, box(p, 1, .1, 1), -3, 3, 0, 1);
    EXPECT_EQ(found(p).empty(), beyond);
  }
}

TEST(Through, AtAnyRateOfFrames) {
  for (const std::uint32_t rate : {24u, 50u}) {
    et::Package p;
    p.pkg->frame_rate = std::make_unique<S::Rational>(rate, 1);
    camera(p);
    box(p, .3, 3, 2);
    const std::uint32_t plate = box(p, 1, .1, 1), t = p.frames(3 * kSecond);  // nearly all of it in the wall
    p.t().root = p.seq({t});
    p.tween(plate, P::Translation, t, constant({-.68, 0, 1}), constant({.68, 0, 1}));
    EXPECT_EQ(found(p).size(), 1u) << rate;
  }
}

TEST(Through, OnceForThePartsOfAGroup) {
  et::Package p;
  camera(p);
  const std::uint32_t wall = p.group(0), flock = p.group(0);
  box(p, .3, 3, 2, wall);
  for (const double y : {-1., 0., 1.}) p.base(box(p, 1, .1, 1, flock), P::Translation, constant({0, y, 0}));
  go(p, flock, -3, 3, 0, 1);
  const auto d = found(p);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_NE(d[0].message.find("2 more pairs"), std::string::npos) << d[0].message;
}

TEST(Through, OneCopyThroughAnother) {
  et::Rows p;
  camera(p);
  // A row lies across the other's way, a quarter turned, and the other goes through it.
  const double q = std::sqrt(.5);
  const std::uint32_t table = p.table(2);
  p.formula(table, "place", {p.b.param(0) * (p.b.time() * 6 - 3), p.b.constant(0), p.b.constant(1)}, S::ColumnKind::Place);
  p.constants(table, "turn", S::ColumnKind::Turn, 4, {0, 0, float(q), float(q), 0, 0, 0, 1});
  p.constants(table, "size", S::ColumnKind::Number, 1, {1, .6f});
  S::CopiesT c;
  c.table = table, c.place = 0, c.turn = 1, c.size = 2;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  box(p, 2, .2, 2, p.add(std::move(k), 0, "Copies"));
  const auto d = found(p);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_NE(d[0].message.find("copy 1 of"), std::string::npos) << d[0].message;
  EXPECT_NE(d[0].message.find("copy 0 of"), std::string::npos) << d[0].message;
}

TEST(Through, ASurfaceWhoseFormulaMovesIt) {
  et::Package p;
  camera(p);
  box(p, 1, .6, .6);
  p.t().root = p.seq({p.frames(kSecond)});
  auto& b = p.b;
  const std::uint32_t sheet = p.surface(0, b.time() * 4 - 2, b.param(0) * 2 - 1, b.param(1) - 1);
  p.pkg->composition->nodes[sheet]->kind.AsSurface()->double_sided = true;
  EXPECT_EQ(found(p).size(), 1u);
}

}  // namespace
