// The Sampled expression op (K1.h) in built packages: its table travels as a
// SampledFunction resource that the build sorts and hashes like any other, the
// scene evaluator binds it from the package alone, the package hash and frame keys
// follow its samples, and the build refuses a table, component or resource it
// cannot evaluate, and a parametric surface (a GPU kernel) that reaches one.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>

#include "palladion/eval/resources.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// Sampled's rule (expr_ops.h), written out: component `c` of a table over [lo, hi]
/// at x inside it.
double rule(double lo, double hi, std::uint32_t dims, const std::vector<double>& v, std::uint32_t c, double x) {
  const std::uint32_t n = std::uint32_t(v.size() / dims);
  if (x <= lo) return v[c];
  if (x >= hi) return v[(n - 1) * dims + c];
  const double s = (x - lo) / (hi - lo) * double(n - 1);
  const std::uint32_t i = std::min(std::uint32_t(std::floor(s)), n - 2);
  const double f = s - double(i);
  const double a = v[i * dims + c], b = v[(i + 1) * dims + c];
  return std::min(std::max(a + f * (b - a), std::min(a, b)), std::max(a, b));
}

/// A table of `dims` components added to the package as a resource, and its node.
E sampled(Package& s, double lo, double hi, std::uint32_t dims, const std::vector<double>& v, E x,
          std::uint32_t component = 0) {
  std::vector<std::uint8_t> bytes = sampled_function(lo, hi, dims, v);
  const auto table = sampled_table(bytes);
  const std::uint32_t r = s.resource(std::move(bytes));
  return s.b.sampled(table ? std::make_shared<const SampledTable>(*table) : nullptr, r, x, component);
}

/// Two shapes, each translated along a table of time over the scene's second: one
/// table of two components, one of one; a path resource ahead of both, so the
/// build's sort by hash moves their indices.
struct Lookup {
  Package s;
  std::uint32_t pair_shape, single_shape;
  std::vector<double> pair{0, 1, 0.5, -1, 2, 0.25, 1.5, 3, -0.5, 2};  // 5 samples x 2
  std::vector<double> single{4, 3, 7, 1};                              // 4 samples

  explicit Lookup(double last = -0.5) {
    pair[8] = last;
    s.t().root = s.seq({s.frames(60, "all")});
    pair_shape = s.path(0, unit_square());
    single_shape = s.path(0, unit_square());
    const E t = s.b.time();
    const E zero = s.b.constant(0);
    const E px = sampled(s, 0, 1, 2, pair, t, 0), py = sampled(s, 0, 1, 2, pair, t, 1);
    s.base(pair_shape, P::Translation, expr({px.id, py.id, zero.id}));
    const E sx = sampled(s, 0.25, 0.75, 1, single, t);
    s.base(single_shape, P::Translation, expr({sx.id, zero.id, zero.id}));
  }
};

TEST(SampledInPackages, ValuesComeThroughTheBuildFromThePackageAlone) {
  Lookup l;
  auto b = build(l.s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 1, 7, 14, 15, 16, 29, 30, 44, 45, 46, 59}) {
    const double x = FrameGrid::seconds(e->grid().frame_start(f));
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f));
    const auto& p = sc.nodes[l.pair_shape][P::Translation];
    const auto& q = sc.nodes[l.single_shape][P::Translation];
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p[0]), std::bit_cast<std::uint64_t>(rule(0, 1, 2, l.pair, 0, x))) << f;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p[1]), std::bit_cast<std::uint64_t>(rule(0, 1, 2, l.pair, 1, x))) << f;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(q[0]), std::bit_cast<std::uint64_t>(rule(0.25, 0.75, 1, l.single, 0, x)))
        << f;
  }
}

TEST(SampledInPackages, OneSampleMovesThePackageHashAndOnlyTheFramesItReaches) {
  Lookup l, m(-0.25);  // the pair table's last sample of component 0 differs
  auto bl = build(l.s), bm = build(m.s);
  ASSERT_TRUE(bl && bm);
  EXPECT_NE(bl->container->package_hash, bm->container->package_hash);
  auto el = evaluator(*bl), em = evaluator(*bm);
  ASSERT_TRUE(el && em);
  // The last sample is reached by the last segment, [0.75, 1): frames 45 .. 59, of
  // which frame 45 takes sample 3 alone (f = 0).
  for (std::int64_t f = 0; f < 60; ++f) {
    const ir::SectionHashes hl = ir::section_hashes(root(snapshot_of(*el, f)));
    const ir::SectionHashes hm = ir::section_hashes(root(snapshot_of(*em, f)));
    if (f <= 45) {
      EXPECT_EQ(hl, hm) << f;
    } else {
      EXPECT_NE(hl.overlay, hm.overlay) << f;
      EXPECT_EQ(hl.tier1, hm.tier1) << f;
      EXPECT_EQ(hl.view, hm.view) << f;
    }
  }
}

std::string refusal(const std::function<void(Package&)>& add) {
  Package s;
  s.t().root = s.seq({s.frames(10)});
  add(s);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return messages(d);
}

TEST(SampledInPackages, TheBuildRefusesATableItCannotEvaluate) {
  auto translate = [](Package& s, E x) {
    const E zero = s.b.constant(0);
    s.base(s.path(0, unit_square()), P::Translation, expr({x.id, zero.id, zero.id}));
  };
  const std::string short_table =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 1, {0.5}, s.b.time())); });
  EXPECT_NE(short_table.find("PACKAGE_INVALID"), std::string::npos) << short_table;
  EXPECT_NE(short_table.find("(Sampled)"), std::string::npos) << short_table;
  EXPECT_NE(short_table.find("fewer than 2 samples"), std::string::npos) << short_table;

  const std::string component =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 2, {0, 1, 2, 3}, s.b.time(), 2)); });
  EXPECT_NE(component.find("PACKAGE_INVALID"), std::string::npos) << component;
  EXPECT_NE(component.find("component 2"), std::string::npos) << component;

  const std::string wide = refusal([&](Package& s) { translate(s, sampled(s, -1e308, 1e308, 1, {0, 1}, s.b.time())); });
  EXPECT_NE(wide.find("finite width"), std::string::npos) << wide;
  const std::string steep =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 2, {0, -1e308, 1, 1e308}, s.b.time(), 1)); });
  EXPECT_NE(steep.find("difference overflows"), std::string::npos) << steep;

  const std::string kind = refusal([&](Package& s) {
    const std::uint32_t r = s.resource(unit_square());
    translate(s, s.b.sampled(nullptr, r, s.b.time()));
  });
  EXPECT_NE(kind.find("PACKAGE_INVALID"), std::string::npos) << kind;
  EXPECT_NE(kind.find("(Sampled)"), std::string::npos) << kind;
}

TEST(SampledInPackages, AParametricSurfaceThatReachesATableIsRefused) {
  std::uint32_t surface = 0, at = 0;
  const std::string m = refusal([&](Package& s) {
    const E u = s.b.param(0), v = s.b.param(1);
    const E table = sampled(s, 0, 1, 1, {0, 1, 0}, u);
    at = table.id;
    surface = s.surface(0, u, v, table * 0.5);
  });
  EXPECT_NE(m.find("EXPR_SAMPLED_IN_KERNEL"), std::string::npos) << m;
  EXPECT_NE(m.find("(node " + std::to_string(surface) + ")"), std::string::npos) << m;
  EXPECT_NE(m.find("expression node " + std::to_string(at)), std::string::npos) << m;
}

}  // namespace
}  // namespace palladion::eval::test
