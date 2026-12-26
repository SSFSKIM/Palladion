// A flag on the card: the same bits in one go, stopped and gone on with, and whatever the memory held before.
#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>

#include "flag.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/run.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;
constexpr std::uint32_t kSteps = 12;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-cloth-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
std::string told(gpu::Device& d) {
  std::string out;
  for (const gpu::Incident& i : d.errors(0).incidents) out += i.text + "\n";
  return out.substr(0, 4000);
}
std::unique_ptr<Plan> plan_of(std::uint32_t let_go = ~0u) {
  return cloth_plan(flag(4, 3, .04, kSteps), [=](std::uint32_t n) { return windy(n, 7, n >= let_go ? 0.f : 1.f); });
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
std::vector<ir::ShapePoint> points(const fs::path& at, const Digest& digest) {
  const Bytes b = *Store{at}.get(digest, fs::file_size(Store{at}.path(digest)));
  std::string why;
  const auto h = ir::shape_head(b, b.size(), why);
  EXPECT_TRUE(h) << why;
  std::vector<ir::ShapePoint> out;
  for (std::uint32_t v = 0; h && v < h->points; ++v) out.push_back(ir::shape_point(*h, b.data(), v));
  return out;
}

TEST(Cloth, AFlagIsTheSameInOneGoStoppedAndGoneOnWith) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder whole, parts;
  const auto plan = plan_of();
  const Progress p = go(whole.at, *plan, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  std::uint32_t turns = 0;
  for (Progress q; !q.whole && turns < 60; ++turns) {
    int asked = 0;
    q = go(parts.at, *plan, *d, [&] { return ++asked > 75; });  // in the middle of its fourth or so step
    EXPECT_EQ(q.differed, 0u);
  }
  EXPECT_GT(turns, 1u);
  const auto a = drawn(whole.at, *plan), b = drawn(parts.at, *plan);
  EXPECT_EQ(a, b);
  ASSERT_EQ(a.size(), kSteps + 1u);

  // It flies: the pole's side is where it was, and the rest went its way, with speeds that say so.
  const auto first = points(whole.at, a.front()), before = points(whole.at, a[kSteps - 1]), last = points(whole.at, a.back());
  const Cloth c = flag(4, 3, .04, 1);
  double held = 0, most = 0, told = 0;  // the last in the mean
  for (std::uint32_t v = 0; v < last.size(); ++v) {
    const bool pinned = c.mesh.start[v][0] < 1e-6;
    double way = 0, off = 0;
    for (int k = 0; k < 3; ++k) {
      way += std::pow(last[v].place[k] - first[v].place[k], 2);
      const double step = last[v].place[k] - before[v].place[k], said = (before[v].speed[k] + last[v].speed[k]) / 120.;
      off += std::pow(step - said, 2);
    }
    (pinned ? held : most) = std::max(pinned ? held : most, std::sqrt(way));
    told += std::sqrt(off) / double(last.size());
  }
  EXPECT_LT(held, 1e-5);
  EXPECT_GT(most, .03);
  EXPECT_LT(told, .02);
}

TEST(Cloth, AHoldThatLetsGoLeavesItToTheWind) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder f;
  const auto kept = plan_of(), let = plan_of(6);
  go(f.at, *kept, *d);
  const Progress p = go(f.at, *let, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(p.worked_out, kSteps - 5);  // up to there the two are one run
  EXPECT_EQ(p.differed, 0u);
  const auto last = points(f.at, drawn(f.at, *let).back());
  const Cloth c = flag(4, 3, .04, 1);
  double gone = 0;
  for (std::uint32_t v = 0; v < last.size(); ++v)
    if (c.mesh.start[v][0] < 1e-6) gone = std::max(gone, double(last[v].place[0]));
  EXPECT_GT(gone, .002);
}

TEST(Cloth, NothingHangsOnWhatTheMemoryHeld) {
  const Folder a, b;
  const auto plan = plan_of();
  int i = 0;
  for (const std::uint32_t pattern : {0xDEADBEEFu, 0x3F9A1234u}) {
    gpu::DeviceOptions o = gpu::testkit::options();
    o.poison = true, o.poisonPattern = pattern;
    PLD_GPU_OPEN(d, o);
    go(i++ ? b.at : a.at, *plan, *d);
    EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  }
  EXPECT_EQ(drawn(a.at, *plan), drawn(b.at, *plan));
}

// Every access that a kernel makes, held to what it was given: Vulkan's validation layer, asked for by the environment, as it
// takes minutes.
TEST(Cloth, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  const Folder f;
  const auto plan = cloth_plan(flag(2, 2, .04, 2), [](std::uint32_t n) { return windy(n); });
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
}

}  // namespace
}  // namespace palladion::sim
