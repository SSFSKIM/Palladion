// A smoke on the card: the same bits in one go, stopped and gone on with, and whatever the memory held before.
#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "chimney.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/field_block.h"
#include "palladion/sim/run.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;
constexpr std::uint32_t kSteps = 16;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-gas-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
std::unique_ptr<Plan> plan_of(std::uint32_t stops = ~0u) {
  return gas_plan(chimney(kSteps), [=](std::uint32_t n) { return blown(n, stops); });
}
std::vector<Digest> drawn(const fs::path& at, const Plan& plan) {
  const Names names(plan);
  const List list(at, plan.start());
  std::vector<Digest> out;
  for (const ir::Hash& n : names.names)
    if (const Entry* e = list.find(n)) out.push_back(e->samples.at(0).digest);
  return out;
}
Progress go(const fs::path& at, const Plan& plan, gpu::Device& d, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  return Runner(plan, names, {at}, "test").run(list, &d, stop);
}
struct Moment {
  Bytes bytes;
  ir::FieldHead head{};
  double all = 0, high = 0, along = 0;  // m3 of stuff; its middle's height and how far along the wind
};
Moment moment(const Bytes& bytes) {
  Moment m;
  m.bytes = bytes;
  std::string why;
  const auto h = ir::field_head(m.bytes, m.bytes.size(), why);
  EXPECT_TRUE(h) << why;
  if (!h) return m;
  m.head = *h;
  constexpr double e = .2;
  for (int z = 0; z < 50; ++z)
    for (int y = -20; y < 20; ++y)
      for (int x = -10; x < 40; ++x) {
        const double s = ir::field_at(m.head, m.bytes.data(), {(x + .5) * e, (y + .5) * e, (z + .5) * e}).numbers[0] / h->factor[0] * e * e * e;
        m.all += s, m.high += s * (z + .5) * e, m.along += s * (x + .5) * e;
      }
  if (m.all > 0) m.high /= m.all, m.along /= m.all;
  return m;
}
Moment moment(const fs::path& at, const Digest& digest) { return moment(*Store{at}.get(digest, fs::file_size(Store{at}.path(digest)))); }

TEST(Gas, ASmokeIsTheSameInOneGoStoppedAndGoneOnWith) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder whole, parts;
  const auto plan = plan_of();
  const Progress p = go(whole.at, *plan, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(d->errorCount(), 0u) << gpu::testkit::options().adapter;
  std::uint32_t turns = 0;
  for (Progress q; !q.whole && turns < 60; ++turns) {
    int asked = 0;
    q = go(parts.at, *plan, *d, [&] { return ++asked > 3; });
    EXPECT_EQ(q.differed, 0u);
  }
  EXPECT_GT(turns, 2u);
  const auto a = drawn(whole.at, *plan), b = drawn(parts.at, *plan);
  EXPECT_EQ(a, b);
  ASSERT_EQ(a.size(), kSteps + 1u);

  // It comes out, rises and goes along with the wind.
  EXPECT_EQ(moment(whole.at, a[0]).all, 0);
  const Moment early = moment(whole.at, a[4]), late = moment(whole.at, a.back());
  EXPECT_GT(early.all, .1);
  EXPECT_GT(late.all, 1.5 * early.all);
  EXPECT_GT(late.high, early.high + .1);
  EXPECT_GT(late.along, .15);
  EXPECT_GT(late.head.fastest, 2);
  EXPECT_LT(late.head.fastest, 12);
}

TEST(Gas, WhatStopsLeavesTheRestAndIsNotWorkedOutTwice) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder f;
  go(f.at, *plan_of(), *d);
  const auto less = plan_of(10);
  const Progress p = go(f.at, *less, *d);
  EXPECT_EQ(p.worked_out, kSteps - 9);
  EXPECT_EQ(p.differed, 0u);
  EXPECT_LT(moment(f.at, drawn(f.at, *less).back()).all, moment(f.at, drawn(f.at, *plan_of()).back()).all);
}

TEST(Gas, NothingHangsOnWhatTheMemoryHeld) {
  const Folder a, b;
  const auto plan = plan_of();
  int i = 0;
  for (const std::uint32_t pattern : {0x7FC0DEADu, 0x3F9A1234u}) {
    gpu::DeviceOptions o = gpu::testkit::options();
    o.poison = true, o.poisonPattern = pattern;
    PLD_GPU_OPEN(d, o);
    go(i++ ? b.at : a.at, *plan, *d);
    EXPECT_EQ(d->errorCount(), 0u);
  }
  EXPECT_EQ(drawn(a.at, *plan), drawn(b.at, *plan));
}

// Every access that a kernel makes, held to what it was given: Vulkan's validation layer, asked for by the environment, as it
// takes minutes.
TEST(Gas, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  const Folder f;
  EXPECT_TRUE(go(f.at, *gas_plan(chimney(3), [](std::uint32_t n) { return blown(n); }), *d).whole);
  EXPECT_EQ(d->errorCount(), 0u);
}

// A mesh of a ball is a ball to it, and what stands in its way is not gone through.
TEST(Gas, ItGoesRoundWhatIsInItsWay) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto run = [&](int kind) {
    Gas g = chimney(24, .1);
    g.shapes[1].size = {.9f, 0, 0};
    if (kind == 0) g.bodies.clear();
    if (kind == 2) {
      GasShape& s = g.shapes[1];
      s.kind = GasShape::Kind::Mesh, s.cell = .1f;
      constexpr std::uint32_t n = 24;
      for (std::uint32_t i = 0; i <= n; ++i)
        for (std::uint32_t j = 0; j < 2 * n; ++j) {
          if ((i == 0 || i == n) && j) continue;
          const double a = 3.14159265358979 * i / n, b = 3.14159265358979 * j / n;
          s.points.push_back({float(.9 * std::sin(a) * std::cos(b)), float(.9 * std::sin(a) * std::sin(b)), float(.9 * std::cos(a))});
        }
      const auto at = [&](std::uint32_t i, std::uint32_t j) { return i == 0 ? 0 : i == n ? std::uint32_t(s.points.size() - 1) : 1 + (i - 1) * 2 * n + j % (2 * n); };
      for (std::uint32_t i = 0; i < n; ++i)
        for (std::uint32_t j = 0; j < 2 * n; ++j) {
          if (i > 0) s.faces.push_back({at(i, j), at(i + 1, j), at(i, j + 1)});
          if (i + 1 < n) s.faces.push_back({at(i, j + 1), at(i + 1, j), at(i + 1, j + 1)});
        }
    }
    const auto plan = gas_plan(g, [&](std::uint32_t k) {
      GasGiven w = blown(k);
      w.winds.clear(), w.poses[1] = stands(0, 0, 3.6f);
      return w;
    });
    const auto s = plan->solver(d.get());
    s->begin();
    for (std::uint32_t k = 1; k <= 24; ++k) s->step(plan->given(k), {});
    return s->samples().at(0).bytes;
  };
  const Bytes free = run(0), ball = run(1), mesh = run(2);
  const auto at = [](const Bytes& b, double x, double z) {
    std::string why;
    const auto h = ir::field_head(b, b.size(), why);
    return double(ir::field_at(*h, b.data(), {x, 0, z}).numbers[0] / h->factor[0]);
  };
  EXPECT_GT(at(free, 0, 3.4), .2);
  EXPECT_LT(at(ball, 0, 3.4), 1e-3);
  EXPECT_LT(at(mesh, 0, 3.4), 1e-3);
  double beside = 0, through = 0;  // below it
  for (double x = 1; x < 2; x += .1) beside += at(ball, x, 2.8) + at(ball, -x, 2.8), through += at(free, x, 2.8) + at(free, -x, 2.8);
  EXPECT_GT(beside, through);
  const Moment a = moment(ball), b = moment(mesh);
  EXPECT_NEAR(a.all, b.all, .05 * a.all);
  EXPECT_NEAR(a.high, b.high, .05);
}

}  // namespace
}  // namespace palladion::sim
