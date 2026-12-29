// A liquid on the card: the same bits in one go, stopped and gone on with, and whatever the memory held before; what is drawn of it is closed
// and holds what was poured; and it stands still.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <span>

#include "palladion/gpu/testkit.h"
#include "palladion/sim/run.h"
#include "vessel.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;
constexpr std::uint32_t kSteps = 12;
constexpr double kCell = .01;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-liquid-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
/// Half a litre in a cup that is turned by `tip` within half a second, over a floor. As `thick` as it is said, pascal seconds.
std::unique_ptr<Plan> plan_of(double tip, std::uint32_t steps = kSteps, double thick = 0, const LiquidHeap& heap = {}) {
  Liquid l;
  l.heap = heap;
  l.thick = thick, l.tension = thick > 0 ? .06 : 0;
  l.cell = kCell, l.steps = steps;
  l.shapes = {cup(.05, .1, .003), {}}, l.bodies = {0, 1};
  l.shapes[1].kind = GasShape::Kind::Box, l.shapes[1].size = {5, 5, .1f};
  l.fills = {{.shape = -1, .from = {0, 0, .23f}, .litres = .5}};
  const auto way = [tip](double t) { return tipped(tip * std::clamp(2 * t, 0., 1.), 0, 0, .2); };
  return liquid_plan(l, [way](std::uint32_t n) {
    LiquidGiven g;
    GasPose p;
    p.at0 = way((n - 1) / 24.), p.at1 = way(n / 24.);
    for (std::size_t i = 0; i < 12; ++i) p.rate0[i] = p.rate1[i] = (p.at1[i] - p.at0[i]) * 24;
    g.poses = {p, {}};
    g.poses[1].at0 = g.poses[1].at1 = tipped(0, 0, 0, -.1);
    return g;
  });
}
std::vector<LiquidMesh> drawn(const fs::path& at, const Plan& plan, std::vector<Digest>& digests) {
  const Names names(plan);
  const List list(at, plan.start());
  std::vector<LiquidMesh> out;
  digests.clear();
  for (const ir::Hash& n : names.names)
    if (const Entry* e = list.find(n)) {
      digests.push_back(e->samples.at(0).digest);
      const Digest faces = e->samples.at(1).digest;
      const auto read = [&](const Digest& d) { return *Store{at}.get(d, fs::file_size(Store{at}.path(d))); };
      out.push_back(liquid_mesh(read(digests.back()), read(faces)));
      digests.push_back(faces);
    }
  return out;
}
Progress go(const fs::path& at, const Plan& plan, gpu::Device& d, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  return Runner(plan, names, {at}, "test").run(list, &d, stop);
}
/// Whether each side of a face is met by one that goes the other way, and how many litres it holds.
double held(const LiquidMesh& m) {
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> sides;
  double v = 0;
  for (const auto& f : m.faces) {
    for (std::size_t i = 0; i < 3; ++i) {
      const std::uint32_t a = f[i], b = f[(i + 1) % 3];
      EXPECT_LT(a, m.points.size());
      if (a >= m.points.size() || b >= m.points.size()) return 0;
      sides[{std::min(a, b), std::max(a, b)}] += a < b ? 1 : -1;
    }
    const auto &a = m.points[f[0]].x, &b = m.points[f[1]].x, &c = m.points[f[2]].x;
    v += (double(a[0]) * (double(b[1]) * c[2] - double(b[2]) * c[1]) + double(a[1]) * (double(b[2]) * c[0] - double(b[0]) * c[2]) + double(a[2]) * (double(b[0]) * c[1] - double(b[1]) * c[0])) / 6;
  }
  EXPECT_EQ(std::count_if(sides.begin(), sides.end(), [](const auto& s) { return s.second != 0; }), 0);
  for (const auto& p : m.points) {
    const double n = std::hypot(p.n[0], p.n[1], p.n[2]);
    EXPECT_NEAR(n, 1, 1e-3);
    if (std::abs(n - 1) > 1e-3) break;
  }
  return v * 1e3;
}

void the_same_stopped(double thick, const LiquidHeap& heap = {}) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder whole, parts;
  const auto plan = plan_of(1.9, kSteps, thick, heap);
  EXPECT_TRUE(go(whole.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << gpu::testkit::options().adapter;
  std::uint32_t turns = 0;
  for (Progress q; !q.whole && turns < 60; ++turns) {
    int asked = 0;
    q = go(parts.at, *plan, *d, [&] { return ++asked > 3; });
    EXPECT_EQ(q.differed, 0u);
  }
  EXPECT_GT(turns, 2u);
  std::vector<Digest> a, b;
  const auto meshes = drawn(whole.at, *plan, a);
  drawn(parts.at, *plan, b);
  EXPECT_EQ(a, b);
  ASSERT_EQ(a.size(), 2 * (kSteps + 1u));
  for (const LiquidMesh& m : meshes) EXPECT_NEAR(held(m), .5, heap.is ? .14 : .06);  // where grains fly apart what is drawn is less
  // Some of it falls, and none of it is below the floor.
  float low = 1, fast = 0;
  for (const auto& p : meshes.back().points) low = std::min(low, p.x[2]), fast = std::max(fast, -p.v[2]);
  EXPECT_LT(low, thick > 0 ? .19 : .15);
  EXPECT_GT(low, -.01);
  EXPECT_GT(fast, thick > 0 || heap.is ? .1 : .5);
}
TEST(Liquid, WhatIsSpiltIsTheSameInOneGoStoppedAndGoneOnWith) { the_same_stopped(0); }
TEST(Liquid, AThickOneToo) { the_same_stopped(3); }
TEST(Heap, WhatIsTippedOutIsTheSameInOneGoStoppedAndGoneOnWith) { the_same_stopped(0, {.is = true, .friction = .5, .cohesion = 200, .pull = 100, .cap = 2000, .hard = 8, .brittle = 5, .lump = .03}); }

/// A long drop that nothing pulls, two centimetres in radius: at each forty-eighth of a second how much longer it is than wide, by its own size.
std::vector<double> swings(gpu::Device& d, double thick, std::uint32_t steps) {
  constexpr double R = .02;
  std::vector<std::array<double, 2>> line;
  for (int i = 0; i <= 32; ++i) line.push_back({R / std::sqrt(1.2) * std::sin(M_PI * i / 32), -1.2 * R * std::cos(M_PI * i / 32)});
  line.front()[0] = line.back()[0] = 0;
  Liquid l;
  l.cell = R / 8, l.step = 1. / 48, l.steps = steps, l.tension = .0728, l.thick = thick;
  l.shapes = {turned(line, 64, float(R / 40))}, l.fills = {{.shape = 0}};
  const auto plan = liquid_plan(l, [](std::uint32_t) {
    LiquidGiven g;
    g.gravity = 0, g.poses.resize(1), g.poses[0].at0 = g.poses[0].at1 = tipped(0, .001, .0007, 0);
    return g;
  });
  const Folder f;
  go(f.at, *plan, d);
  std::vector<Digest> digests;
  std::vector<double> out;
  for (const LiquidMesh& m : drawn(f.at, *plan, digests)) {
    double lo[3]{1, 1, 1}, hi[3]{-1, -1, -1};
    for (const auto& p : m.points)
      for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], double(p.x[a])), hi[a] = std::max(hi[a], double(p.x[a]));
    out.push_back((hi[2] - lo[2] - (hi[0] - lo[0] + hi[1] - lo[1]) / 2) / (2 * R));
  }
  return out;
}
// Lord Rayleigh's drop: its tension takes it through a ball's shape and back in 2 pi / sqrt(8 sigma / rho R^3) = .736 s; and by Lamb a thick one's
// swing is less by exp(-5 nu t / R^2).
TEST(Liquid, ItsTensionSwingsADropAndItsThicknessStillsIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto thin = swings(*d, 0, 38), thick = swings(*d, .05, 38);
  const auto turn = [](const std::vector<double>& v) { return std::size_t(std::ranges::min_element(v) - v.begin()); };
  std::fprintf(stderr, "[liquid] thin: %.3f at first, %.3f at %.3f s, %.3f at the end; thick: %.3f, %.3f at %.3f s, %.3f\n", thin.front(), thin[turn(thin)], turn(thin) / 48., thin.back(), thick.front(), thick[turn(thick)], turn(thick) / 48.,
               thick.back());
  EXPECT_NEAR(turn(thin) / 48., .368, .04);
  EXPECT_LT(thin[turn(thin)], -.7 * thin.front());
  const double less = std::exp(-5 * .05e-3 * .368 / 4e-4);  // .79
  EXPECT_NEAR(thick[turn(thick)] / thin[turn(thin)], less, .1);
}

TEST(Liquid, ItStandsStillAndLevel) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder f;
  const auto plan = plan_of(0, 8);
  go(f.at, *plan, *d);
  std::vector<Digest> digests;
  const std::vector<LiquidMesh> all = drawn(f.at, *plan, digests);
  for (const LiquidMesh* its : {&all.front(), &all.back()}) {  // from its first moment on it lies against the glass, a hair in it
    double least = 1, most = 0;
    for (const auto& p : its->points)
      if (p.x[2] > .21 && p.x[2] < .25) least = std::min(least, double(std::hypot(p.x[0], p.x[1]))), most = std::max(most, double(std::hypot(p.x[0], p.x[1])));
    EXPECT_NEAR(least, .05 + .1 * kCell, 2e-4);
    EXPECT_NEAR(most, .05 + .1 * kCell, 2e-4);
  }
  const LiquidMesh& m = all.back();
  EXPECT_NEAR(held(m), .5 + 1e3 * .1 * kCell * (M_PI * .05 * .05 + 2 * .5e-3 / .05), .015);  // it reaches a hair into what it wets
  double lo = 1e9, hi = -1e9, fast = 0;
  for (const auto& p : m.points) {
    fast = std::max(fast, double(std::hypot(p.v[0], p.v[1], p.v[2])));
    if (p.n[2] > .7) lo = std::min(lo, double(p.x[2])), hi = std::max(hi, double(p.x[2]));
  }
  EXPECT_NEAR(lo, .2 + .5e-3 / (M_PI * .05 * .05), 1e-3);
  EXPECT_LT(hi - lo, 1e-4);
  EXPECT_LT(fast, 5e-3);
}

/// A cylinder of dry sand let go on a floor: it runs out by 1.24 times its height (Lube and others, J. Fluid Mech. 508, 2004), and what is left of it is a heap
/// that lies still.
TEST(Heap, ACylinderOfSandRunsOutAsFarAsInTheLaboratoryAndLiesStill) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Liquid l;
  l.cell = .0125, l.steps = 36, l.weight = 1600, l.heap.is = true;
  l.shapes = {turned({{0, .0001}, {.05, .0001}, {.1, .0001}, {.1, .075}, {.1, .15}, {.05, .15}, {0, .15}}, 64, .006f), {}}, l.bodies = {1};
  l.shapes[1].kind = GasShape::Kind::Box, l.shapes[1].size = {5, 5, .1f}, l.fills = {{.shape = 0}};
  const auto plan = liquid_plan(l, [](std::uint32_t) {
    LiquidGiven g;
    g.poses.resize(2);
    g.poses[0].at0 = g.poses[0].at1 = tipped(0, 0, 0, 0), g.poses[1].at0 = g.poses[1].at1 = tipped(0, 0, 0, -.1);
    return g;
  });
  const auto solver = plan->solver(d.get());
  solver->begin();
  const auto far = [&] {
    std::vector<double> r;
    for (const auto& x : dynamic_cast<LiquidState&>(*solver).seen().particles) r.push_back(std::hypot(x[0], x[1]));
    std::ranges::nth_element(r, r.begin() + std::ptrdiff_t(r.size() * 995 / 1000));
    return r[r.size() * 995 / 1000];
  };
  for (std::uint32_t k = 1; k <= 24; ++k) solver->step(plan->given(k), {});
  const double ran = far();
  EXPECT_GT(ran, .25);
  EXPECT_LT(ran, .30);
  for (std::uint32_t k = 25; k <= 36; ++k) solver->step(plan->given(k), {});
  EXPECT_NEAR(far(), ran, .002);
  double fast = 0;
  const LiquidSeen s = dynamic_cast<LiquidState&>(*solver).seen();
  for (const auto& v : s.speeds) fast += std::hypot(v[0], v[1], v[2]) / double(s.speeds.size());
  EXPECT_LT(fast, 1e-3);
  held(liquid_mesh(solver->samples().at(0).bytes, solver->samples().at(1).bytes));  // it is closed
}

// Round the foot of a glass, where the gap to the table goes to nothing, no flow feeds itself: a block of water that falls apart beside it goes nowhere
// faster than its height lets it.
TEST(Liquid, AGapThatGoesToNothingMakesNoJets) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Liquid l;
  l.cell = .004, l.steps = 14, l.tension = .0728;
  l.shapes = {turned({{0, 0}, {.03, 0}, {.03, .05}, {0, .05}}, 32, .002f), turned({{0, 0}, {.0252, 0}, {.036, .0015}, {.036, .06}, {0, .06}}, 48, .001f), {}}, l.bodies = {1, 2};
  l.shapes[2].kind = GasShape::Kind::Box, l.shapes[2].size = {5, 5, .1f};
  l.fills = {{.shape = 0}};
  const auto plan = liquid_plan(l, [](std::uint32_t) {
    LiquidGiven g;
    g.poses.resize(3);
    const auto stands = [&](std::size_t i, double x, double z) { g.poses[i].at0 = g.poses[i].at1 = tipped(0, x, 0, z); };
    stands(0, .068, .001), stands(1, 0, 0), stands(2, 0, -.1);
    return g;
  });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  std::vector<Digest> digests;
  float fast = 0;
  for (const LiquidMesh& m : drawn(f.at, *plan, digests))
    for (const auto& p : m.points) fast = std::max(fast, std::hypot(p.v[0], p.v[1], p.v[2]));
  std::fprintf(stderr, "[liquid] round a foot: %.2f m/s at most\n", fast);
  EXPECT_LT(fast, 2.5f);
}

// With nothing beneath it, it falls out of all that matters: then there is none of it, and the run goes on to its end.
TEST(Liquid, WhatFallsForeverIsLetGo) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Liquid l;
  l.cell = kCell, l.steps = 10;
  l.shapes = {turned({{0, -.03}, {.03, -.03}, {.03, .03}, {0, .03}}, 32, .003f)}, l.fills = {{.shape = 0}};
  const auto plan = liquid_plan(l, [](std::uint32_t) {
    LiquidGiven g;
    g.gravity = 60, g.poses.resize(1), g.poses[0].at0 = g.poses[0].at1 = tipped(0, 0, 0, 0);
    return g;
  });
  const Folder whole, parts;
  EXPECT_TRUE(go(whole.at, *plan, *d).whole);
  for (int turns = 0; turns < 60; ++turns) {
    int asked = 0;
    if (go(parts.at, *plan, *d, [&] { return ++asked > 3; }).whole) break;
  }
  std::vector<Digest> a, b;
  const auto meshes = drawn(whole.at, *plan, a);
  drawn(parts.at, *plan, b);
  EXPECT_EQ(a, b);
  ASSERT_EQ(meshes.size(), 11u);
  EXPECT_GT(held(meshes.front()), .1);
  EXPECT_EQ(meshes.back().faces.size(), 1u);
}

TEST(Liquid, ATapGivesAsMuchAsComesThroughItsMouth) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Liquid l;  // into a tub, for half a second from the third step on, out of nothing before that
  l.cell = kCell, l.steps = 24, l.tension = .07;
  l.shapes = {cup(.09, .12, .004)}, l.bodies = {0}, l.taps = {{.radius = .02, .unrest = .1}};
  const auto plan = liquid_plan(l, [](std::uint32_t n) {
    LiquidGiven g;
    g.poses.resize(1), g.poses[0].at0 = g.poses[0].at1 = tipped(0, 0, 0, .2);
    LiquidFlow f;
    f.pose.at0 = f.pose.at1 = tipped(0, .01, .013, .4), f.v0 = f.v1 = {0, 0, -.8f}, f.open0 = f.open1 = n > 2 && n <= 14 ? 1.f : 0.f;
    g.flows = {f};
    return g;
  });
  const Folder whole, parts;
  EXPECT_TRUE(go(whole.at, *plan, *d).whole);
  for (int turns = 0; turns < 60; ++turns) {
    int asked = 0;
    if (go(parts.at, *plan, *d, [&] { return ++asked > 3; }).whole) break;
  }
  std::vector<Digest> a, b;
  const auto meshes = drawn(whole.at, *plan, a);
  drawn(parts.at, *plan, b);
  EXPECT_EQ(a, b);
  ASSERT_EQ(meshes.size(), 25u);
  EXPECT_EQ(meshes[2].faces.size(), 1u);
  const double litres = M_PI * .02 * .02 * .8 * .5 * 1e3;
  std::printf("[liquid] a tap: %.3f litres came out, %.3f are drawn at the end and %.3f as it is shut\n", litres, held(meshes.back()), held(meshes[14]));
  EXPECT_NEAR(held(meshes.back()), litres, .12 * litres);
}

/// A tap alone, over nothing: in one go and stopped again and again the same. What is drawn at each moment.
std::vector<LiquidMesh> alone(gpu::Device& d, std::uint32_t steps, const std::function<LiquidFlow(std::uint32_t)>& flow, double radius = .02, double thick = 0) {
  Liquid l;
  l.cell = kCell, l.steps = steps, l.taps = {{.radius = float(radius)}}, l.thick = thick, l.tension = thick > 0 ? .06 : 0;
  const auto plan = liquid_plan(l, [flow](std::uint32_t n) {
    LiquidGiven g;
    g.flows = {flow(n)};
    return g;
  });
  const Folder whole, parts;
  EXPECT_TRUE(go(whole.at, *plan, d).whole);
  for (int turns = 0; turns < 60; ++turns) {
    int asked = 0;
    if (go(parts.at, *plan, d, [&] { return ++asked > 3; }).whole) break;
  }
  std::vector<Digest> a, b;
  const auto meshes = drawn(whole.at, *plan, a);
  drawn(parts.at, *plan, b);
  EXPECT_EQ(a, b);
  EXPECT_EQ(meshes.size(), steps + 1);
  return meshes;
}
TEST(Liquid, ATapThatDripsForgetsNoneOfItWhereItStops) {  // for more than a second nothing comes, and all it is given is the same
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto meshes = alone(*d, 48, [](std::uint32_t) {
    LiquidFlow f;
    f.pose.at0 = f.pose.at1 = tipped(0, 0, 0, .4), f.v0 = f.v1 = {0, 0, -.0035f}, f.open0 = f.open1 = 1;
    return f;
  });
  EXPECT_EQ(meshes[30].faces.size(), 1u);
  EXPECT_GT(meshes.back().faces.size(), 1u);
}
TEST(Liquid, ATapThatIsFlungLosesNothing) {  // open for one step alone, and going aside at 8 m/s
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto meshes = alone(*d, 6, [](std::uint32_t n) {
    LiquidFlow f;
    f.pose.at0 = tipped(0, 8. * (n - 1) / 24, 0, .4), f.pose.at1 = tipped(0, 8. * n / 24, 0, .4), f.pose.rate0[3] = f.pose.rate1[3] = 8;
    f.v0 = f.v1 = {0, 0, -.8f}, f.open0 = f.open1 = n == 2;
    return f;
  });
  EXPECT_EQ(meshes[1].faces.size(), 1u);
  EXPECT_NEAR(held(meshes.back()), M_PI * .02 * .02 * .8 / 24 * 1e3, .4 * M_PI * .02 * .02 * .8 / 24 * 1e3);
}

/// What hangs together, each from where down to where, the highest first.
std::vector<std::pair<float, float>> pieces(const LiquidMesh& m) {
  std::vector<std::uint32_t> to(m.points.size());
  for (std::uint32_t i = 0; i < to.size(); ++i) to[i] = i;
  const auto first = [&](std::uint32_t i) { while (to[i] != i) i = to[i] = to[to[i]]; return i; };
  for (const auto& f : m.faces)
    for (int k = 0; k < 2; ++k) to[first(f[k])] = first(f[k + 1]);
  std::map<std::uint32_t, std::pair<float, float>> by;
  for (const auto& f : m.faces)
    for (const std::uint32_t i : f) {
      const float z = m.points[i].x[2];
      auto& p = by.try_emplace(first(i), z, z).first->second;
      p = {std::max(p.first, z), std::min(p.second, z)};
    }
  std::vector<std::pair<float, float>> out;
  for (const auto& [_, p] : by) out.push_back(p);
  std::ranges::sort(out, std::greater{});
  return out;
}
TEST(Liquid, AThreadOfHoneyIsOneHoweverThin) {  // as wide as a cell where it begins, and five times as fast at its end
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto meshes = alone(*d, 8, [](std::uint32_t) {
    LiquidFlow f;
    f.pose.at0 = f.pose.at1 = tipped(0, 0, 0, .4), f.v0 = f.v1 = {0, 0, -.8f}, f.open0 = f.open1 = 1;
    return f;
  }, .01, 20);
  for (const LiquidMesh& m : std::span(meshes).subspan(1)) {
    std::printf("[liquid] a thread of honey: %.4f litres drawn; from down to:", held(m));
    for (const auto& [from, to] : pieces(m)) std::printf(" %.3f %.3f,", from, to);
    std::printf("\n");
  }
  // Beside it at most what comes out of the mouth just then; at its end it is half a cell in radius.
  const auto last = pieces(meshes.back());
  EXPECT_LE(last.size(), 2u);
  EXPECT_GT(last.back().first - last.back().second, .55);
  EXPECT_GT(held(meshes.back()), .07);  // of .084
}

// A tap has run into a bowl, and is shut: two seconds later it lies there as a mirror, and no drop of all that was beaten up lies on it as a bead.
TEST(Liquid, WhatWasStirredComesToRestAsAMirror) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Liquid l;
  l.cell = .005, l.steps = 120, l.tension = .0728;
  l.shapes = {cup(.07, .1, .004)}, l.bodies = {0}, l.taps = {{.radius = .01, .unrest = .1}};
  const auto plan = liquid_plan(l, [](std::uint32_t n) {
    LiquidGiven g;
    g.poses.resize(1), g.poses[0].at0 = g.poses[0].at1 = tipped(0, 0, 0, 0);
    LiquidFlow f;
    f.pose.at0 = f.pose.at1 = tipped(0, .02, .013, .2), f.v0 = f.v1 = {0, 0, -.8f}, f.open0 = f.open1 = n <= 24 ? 1.f : 0.f;
    g.flows = {f};
    return g;
  });
  const Folder at;
  EXPECT_TRUE(go(at.at, *plan, *d).whole);
  std::vector<Digest> digests;
  const auto meshes = drawn(at.at, *plan, digests);
  for (const std::size_t k : {48, 72, 96, 120}) {
    std::vector<float> z;
    std::size_t leans = 0, alone = 0;  // as seen from above; and where nothing is about a point that goes anywhere
    for (const auto& q : meshes[k].points)
      if (std::hypot(q.x[0], q.x[1]) < .055 && q.x[2] > .012) z.push_back(q.x[2]), leans += q.n[2] < .98f, alone += q.v[0] == 0 && q.v[1] == 0 && q.v[2] == 0;
    ASSERT_GT(z.size(), 1000u);
    std::ranges::sort(z);
    const double from = (z[z.size() / 2] - z.front()) / l.cell, to = (z.back() - z[z.size() / 2]) / l.cell;
    std::printf("[liquid] stirred, frame %zu: from %.2f cells below its middle to %.2f above it, %zu of %zu points lean, %zu have no particle about them\n", k, from, to, leans, z.size(), alone);
    EXPECT_EQ(alone, 0u);
    if (k < 72) continue;
    EXPECT_LT(std::max(from, to), k < 96 ? 1. : .6);  // it still sways a second after
    EXPECT_LT(leans, z.size() / 25);
  }
}

TEST(Liquid, NothingHangsOnWhatTheMemoryHeld) {
  std::vector<Digest> digests[2];
  int i = 0;
  const auto plan = plan_of(1.9, 6);
  for (const std::uint32_t pattern : {0x7FC0DEADu, 0x3F9A1234u}) {
    const Folder f;
    gpu::DeviceOptions o = gpu::testkit::options();
    o.poison = true, o.poisonPattern = pattern;
    PLD_GPU_OPEN(d, o);
    go(f.at, *plan, *d);
    EXPECT_EQ(d->errorCount(), 0u);
    drawn(f.at, *plan, digests[i++]);
  }
  EXPECT_EQ(digests[0], digests[1]);
}

}  // namespace
}  // namespace palladion::sim
