// A part of an open sea on the card: at rest it is a mirror, waves go through it as they go round it, its box goes along, and it is the same in one go and stopped.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <numbers>

#include "palladion/gpu/testkit.h"
#include "palladion/ir/schema.h"
#include "palladion/sim/run.h"
#include "vessel.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;
constexpr double kCell = .05, kAcross = 2, kLevel = .3;
constexpr std::int32_t kWide = 40;  // no power of two: where a cell below 0 lies in what comes round is then told wrong by who takes its remainder as an unsigned one's

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-sea-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
struct Told {
  std::uint32_t steps = 8;
  double high = 0;                                            // of a wave as long as the box
  double goes = 0, current = 0;                               // its box, and the sea as a whole, metres a second along x
  std::function<double(double)> ball = {};                    // how high a ball's middle is
  double grows = 0;                                           // the current, metres a second in a second
};
constexpr double kK = 2 * std::numbers::pi / kAcross;
double turns() { return std::sqrt(9.81 * kK); }
double middle_at(const Told& t, double s) { return 3 + t.goes * s; }
std::unique_ptr<Plan> plan_of(const Told& t) {
  Liquid l;
  l.cell = kCell, l.steps = t.steps;
  l.sea = {.level = kLevel, .high = t.high * 1.2, .wide = {kAcross, kAcross, .8}};
  if (t.high > 0) l.sea.waves = {{.kx = float(kK), .turns = float(turns()), .re = float(t.high)}};
  if (t.ball) l.shapes.resize(1), l.shapes[0].kind = GasShape::Kind::Ball, l.shapes[0].size = {.15f, 0, 0}, l.bodies = {0};
  return liquid_plan(l, [t](std::uint32_t n) {
    LiquidGiven g;
    const double s0 = (n - 1) / 24., s1 = n / 24.;
    const auto gone = [&](double s) { return t.current * s + t.grows * s * s / 2; };
    for (const double s : {s0, s1}) {  // how fast it goes is the step's mean at both its ends, as a scene says it
      LiquidSeaAt a;
      a.at = {middle_at(t, s), 0}, a.drift = {gone(s), 0}, a.drift_by = {t.current + t.grows * (s0 + s1) / 2, 0}, a.amount[0] = 1, a.seconds[0] = s;
      g.sea.push_back(a);
    }
    if (t.ball) {
      GasPose p;
      p.at0 = tipped(0, middle_at(t, s0), 0, t.ball(s0)), p.at1 = tipped(0, middle_at(t, s1), 0, t.ball(s1));
      for (std::size_t i = 0; i < 12; ++i) p.rate0[i] = p.rate1[i] = (p.at1[i] - p.at0[i]) * 24;
      g.poses = {p};
    }
    return g;
  });
}
struct Shown {
  std::vector<Digest> digests;
  std::vector<LiquidMesh> meshes, thin;  // what is dark, and what is seen through
  std::vector<std::vector<float>> tops, foams;
  float foam = 0;  // the most that there is of it
};
Shown shown(const fs::path& at, const Plan& plan) {
  const Names names(plan);
  const List list(at, plan.start());
  Shown out;
  for (const ir::Hash& n : names.names)
    if (const Entry* e = list.find(n)) {
      std::vector<std::vector<std::uint8_t>> of;
      for (const auto& s : e->samples) out.digests.push_back(s.digest), of.push_back(*Store{at}.get(s.digest, fs::file_size(Store{at}.path(s.digest))));
      EXPECT_EQ(of.size(), 5u);
      out.meshes.push_back(liquid_mesh(of.at(0), of.at(1))), out.thin.push_back(liquid_mesh(of.at(2), of.at(3)));
      const auto* high = flatbuffers::GetRoot<schema::ColumnData>(of.at(4).data())->singles();
      auto &top = out.tops.emplace_back(), &foam = out.foams.emplace_back();
      for (std::uint32_t k = 0; k < high->size(); k += 3) top.push_back(high->Get(k)), foam.push_back(high->Get(k + 1)), out.foam = std::max(out.foam, foam.back());
    }
  return out;
}
Progress go(const fs::path& at, const Plan& plan, gpu::Device& d, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  return Runner(plan, names, {at}, "test").run(list, &d, stop);
}
/// The most that the water stands off from `high(x)` over the cells of the box that are `in` or more from its sides.
double off(const Told& t, const std::vector<float>& tops, double s, std::int32_t in, const std::function<double(double)>& high) {
  const std::int32_t x0 = std::int32_t(std::lround(middle_at(t, s) / kCell - kWide / 2.)), y0 = -kWide / 2;
  double most = 0;
  for (std::int32_t y = y0 + in; y < y0 + kWide - in; ++y)
    for (std::int32_t x = x0 + in; x < x0 + kWide - in; ++x)
      most = std::max(most, std::abs(tops.at(std::size_t((x % kWide + kWide) % kWide + kWide * ((y % kWide + kWide) % kWide))) - high((x + .5) * kCell)));
  return most;
}

TEST(LiquidSea, AtRestItIsAMirrorWhateverItsBoxDoes) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const Told& t : {Told{.steps = 6}, Told{.steps = 6, .goes = 4}, Told{.steps = 6, .goes = -1, .current = 1.5}}) {
    const Folder f;
    const auto plan = plan_of(t);
    EXPECT_TRUE(go(f.at, *plan, *d).whole);
    EXPECT_EQ(d->errorCount(), 0u);
    const Shown all = shown(f.at, *plan);
    ASSERT_EQ(all.tops.size(), t.steps + 1u);
    for (std::uint32_t n = 0; n <= t.steps; ++n) EXPECT_LT(off(t, all.tops[n], n / 24., 0, [](double) { return 0; }), .02 * kCell) << n << ", box at " << t.goes;
    EXPECT_LT(all.foam, .01) << "nothing breaks";
    const LiquidMesh& m = all.meshes.back();
    ASSERT_FALSE(m.faces.empty());
    double lo = 1e9, hi = -1e9, area = 0, off_ = 0;
    for (const auto& q : m.faces) {
      const auto &a = m.points[q[0]].x, &b = m.points[q[1]].x, &c = m.points[q[2]].x;
      area += .5 * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
      for (const std::uint32_t i : q) lo = std::min(lo, double(m.points[i].x[2])), hi = std::max(hi, double(m.points[i].x[2])), off_ = std::max(off_, std::abs(m.points[i].v[0] - t.current));
    }
    EXPECT_NEAR(lo, kLevel, .02 * kCell) << "it has neither sides nor a bottom";
    EXPECT_NEAR(hi, kLevel, .02 * kCell);
    EXPECT_LT(off_, .02);
    EXPECT_EQ(all.thin.back().faces.size(), 1u) << "nothing is thin: a face without a size";
    EXPECT_GT(area, .2 * kAcross * kAcross);
    EXPECT_LT(area, .8 * kAcross * kAcross);
  }
}
TEST(LiquidSea, WavesGoThroughItAsTheyGoRoundIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const Told& t : {Told{.steps = 24, .high = .04}, Told{.steps = 24, .high = .04, .goes = 1}}) {
  const Folder f;
  const auto plan = plan_of(t);
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  const Shown all = shown(f.at, *plan);
  EXPECT_LT(all.foam, .05) << "a slight wave doesn't break";
  for (const std::uint32_t n : {0u, 6u, 12u, 24u}) {
    const auto wave = [&](double x) {
      double rest = x;
      for (int i = 0; i < 20; ++i) rest = x + t.high * std::sin(kK * rest - turns() * n / 24.);  // to and fro as far as up and down
      return t.high * std::cos(kK * rest - turns() * n / 24.);
    };
    EXPECT_LT(off(t, all.tops.at(n), n / 24., 0, wave), n == 0 ? .1 * t.high : .25 * t.high) << n << ", box at " << t.goes;
  }
  }
}
TEST(LiquidSea, WhatFallsIntoItIsTheSameInOneGoAndStopped) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Told t{.steps = 10, .high = .03, .goes = 2, .ball = [](double s) { return kLevel + .2 - 2 * s; }, .grows = 3};
  const Folder whole, parts;
  const auto plan = plan_of(t);
  EXPECT_TRUE(go(whole.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u);
  for (Progress q; !q.whole;) {
    int asked = 0;
    q = go(parts.at, *plan, *d, [&] { return ++asked > 3; });
    ASSERT_EQ(q.differed, 0u);
  }
  const Shown a = shown(whole.at, *plan), b = shown(parts.at, *plan);
  EXPECT_EQ(a.digests, b.digests);
  EXPECT_GT(a.foam, .2) << "a splash is white";
  float beside = 0;
  for (const auto& foam : a.foams)
    for (std::int32_t y : {0, 1, 2, 3, 4, 5, kWide - 6, kWide - 5, kWide - 4, kWide - 3, kWide - 2, kWide - 1})
      for (std::int32_t x = 0; x < kWide; ++x) beside = std::max(beside, foam.at(std::size_t(x + kWide * ((y + kWide / 2) % kWide))));
  EXPECT_LT(beside, .05) << "and white where it is, not at the sides";
  std::size_t clear = 0;
  for (const LiquidMesh& m : a.thin) clear = std::max(clear, m.faces.size());
  EXPECT_GT(clear, 50u) << "and what flies up is thin";
  EXPECT_GT(off(t, a.tops.back(), 10 / 24., 8, [](double) { return 0; }), .04) << "it opened";
}

/// The sea's own sheet goes over into the water of the box by how high that stands, and what flies above isn't it.
TEST(LiquidSea, ACrownOverItsRimIsntHowHighItStands) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Told t{.steps = 12, .ball = [](double s) { return kLevel + .25 - 6 * s; }};
  const Folder at;
  const auto plan = plan_of(t);
  EXPECT_TRUE(go(at.at, *plan, *d).whole);
  const Shown a = shown(at.at, *plan);
  float high = 0, dark = 0, flies = 0;
  for (std::size_t n = 0; n < a.tops.size(); ++n) {
    for (const float z : a.tops[n]) high = std::max(high, z);
    for (const LiquidPoint& p : a.meshes[n].points) dark = std::max(dark, float(p.x[2] - kLevel));
    for (const LiquidPoint& p : a.thin[n].points) flies = std::max(flies, float(p.x[2] - kLevel));
  }
  EXPECT_LT(high, dark + kCell) << "no higher than what is drawn as the sea";
  EXPECT_GT(flies, high + 3 * kCell) << "over which its crown stands";
}

}  // namespace
}  // namespace palladion::sim
