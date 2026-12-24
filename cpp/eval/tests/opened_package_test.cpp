// eval/opened_package.h: one package's bytes, container and evaluator, shared by whoever reads it.
#include <gtest/gtest.h>

#include <thread>
#include <vector>

#include "palladion/eval/opened_package.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

Package square() {
  Package p;
  const std::uint32_t n = p.path(0, unit_square());
  p.base(n, S::PropertyId::FillOpacity, constant({1.0}));
  p.t().root = p.frames(4);
  return p;
}

TEST(OpenedPackage, KnownBytesGiveWhatVerifiedOnesGive) {
  ir::Diagnostics d;
  const auto built = ir::build_package(square().wire(), d);
  ASSERT_TRUE(built) << messages(d);
  const auto a = OpenedPackage::open(built->file, d), b = OpenedPackage::open(built->file, d, OpenedPackage::Bytes::Known);
  ASSERT_TRUE(a && b);
  EXPECT_EQ(a->container().verified, ir::Verify::Full);
  EXPECT_EQ(b->container().verified, ir::Verify::Full);  // or the evaluator would verify them itself
  EXPECT_EQ(b->container().package_hash, built->package_hash);
  ASSERT_TRUE(a->evaluator(d) && b->evaluator(d)) << messages(d);
  for (std::int64_t f = 0; f < 4; ++f) EXPECT_EQ(a->evaluator(d)->snapshot(f, {1}, d), b->evaluator(d)->snapshot(f, {1}, d));
  std::vector<std::uint8_t> damaged = built->file;
  damaged[48] ^= 1;  // of the package hash in the header: a byte of the IR may be padding, which no hash covers
  EXPECT_FALSE(OpenedPackage::open(damaged, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
}

TEST(OpenedPackage, OneEvaluatorForEveryCallerAndARefusalForEach) {
  ir::Diagnostics d;
  const auto built = ir::build_package(square().wire(), d);
  ASSERT_TRUE(built) << messages(d);
  const auto p = OpenedPackage::open(built->file, d);
  std::vector<const SceneEvaluator*> got(8, nullptr);
  std::vector<std::thread> threads;
  for (auto& g : got)
    threads.emplace_back([&] {
      ir::Diagnostics own;
      g = p->evaluator(own);
    });
  for (std::thread& t : threads) t.join();
  for (const auto* g : got) EXPECT_EQ(g, got[0]);
  EXPECT_TRUE(got[0]);
  // A wire container opens and has no evaluator: every caller is told why.
  const auto wire = OpenedPackage::open(square().wire(), d);
  ASSERT_TRUE(wire);
  for (int i = 0; i < 2; ++i) {
    ir::Diagnostics own;
    EXPECT_FALSE(wire->evaluator(own));
    EXPECT_NE(messages(own).find("wire form"), std::string::npos) << messages(own);
  }
}

}  // namespace
}  // namespace palladion::eval::test
