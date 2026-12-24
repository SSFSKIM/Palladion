// The hashes of a step's paths, made together (path_hasher.h), are path32_hash's, and a 3D draw's draw3_hash's, whatever goes with whatever. This is
// also what holds the pinned BLAKE3's one-block routine and its many-input one, unkeyed, to the public hash
// (blake3_many.h).
#include <gtest/gtest.h>

#include <vector>

#include "blake3_many.h"
#include "palladion/scene/hashes.h"
#include "path_hasher.h"

namespace palladion::scene {
namespace {

struct Path {
  std::vector<std::uint8_t> verbs;
  std::vector<Vec2> points;
  Path(std::size_t nv, std::size_t np, std::uint32_t seed) : verbs(nv), points(np) {
    std::uint32_t x = seed * 2654435761u + 1;
    const auto next = [&] { return x = x * 1664525u + 1013904223u; };
    for (std::uint8_t& v : verbs) v = std::uint8_t(next() >> 27);
    for (Vec2& p : points) p = {float(next() >> 8) / 4096.0f, -float(next() >> 8) / 512.0f};
  }
  Hash hash() const { return path32_hash(verbs, points); }
};

TEST(PathHasher, EveryLengthOfAChunkAndPastItIsThePublicHash) {
  // A preimage is 24 bytes and the domain, a byte a verb and eight a point: with 0 to 7 verbs every length comes up.
  detail::PathHasher hasher;
  std::vector<Path> paths;
  for (std::size_t length = 0; length <= 1100; ++length) paths.emplace_back(length % 8, length / 8, std::uint32_t(length));
  std::vector<Hash> got(paths.size());
  for (std::size_t k = 0; k < paths.size(); ++k) hasher.add(paths[k].verbs, paths[k].points, &got[k]);
  hasher.finish();
  for (std::size_t k = 0; k < paths.size(); ++k) ASSERT_EQ(got[k], paths[k].hash()) << k << " bytes of path";
  const detail::PathHasher::Counts n = hasher.counts();
  EXPECT_EQ(n.together + n.alone, paths.size());
  if (blake3_simd_degree() > 1) EXPECT_GT(n.together, 900u);
  EXPECT_GT(n.alone, 0u);  // those longer than a chunk
}

TEST(PathHasher, WidthsAreInTheHashWhereThereAreAny) {
  const Path p(3, 5, 1);
  const std::vector<float> widths{1, 2, 3, 4, 5}, others{1, 2, 3, 4, 6};
  const Hash with = path32_hash(p.verbs, p.points, nullptr, widths);
  EXPECT_NE(with, p.hash());
  EXPECT_NE(with, path32_hash(p.verbs, p.points, nullptr, others));
  detail::PathHasher hasher;
  Hash got, plain;
  hasher.add(p.verbs, p.points, &got, widths);
  hasher.add(p.verbs, p.points, &plain);
  hasher.finish();
  EXPECT_EQ(got, with);
  EXPECT_EQ(plain, p.hash());
}

TEST(PathHasher, AnyNumberOfPathsOfOneLengthAndTheHasherUsedAgain) {
  detail::PathHasher hasher;
  for (std::size_t points : {0, 3, 12, 40, 119})
    for (std::size_t n = 1; n <= 35; ++n) {
      std::vector<Path> paths;
      for (std::size_t k = 0; k < n; ++k) paths.emplace_back(points / 2, points, std::uint32_t(1000 * points + 40 * n + k));
      std::vector<Hash> got(n);
      for (std::size_t k = 0; k < n; ++k) hasher.add(paths[k].verbs, paths[k].points, &got[k]);
      hasher.finish();
      for (std::size_t k = 0; k < n; ++k) ASSERT_EQ(got[k], paths[k].hash()) << points << " points, " << k << " of " << n;
    }
}

/// 3D draws of every number of steps that a chunk holds, and past it, among paths of as many blocks.
TEST(PathHasher, DrawsAreTheirPublicHashesAmongPathsToo) {
  detail::PathHasher hasher;
  std::vector<Draw3> draws;
  std::vector<Path> paths;
  for (std::uint32_t k = 0; k < 300; ++k) {
    Draw3& d = draws.emplace_back();
    d.mesh.bytes[k % 32] = std::uint8_t(k);
    d.model.resize(1 + k % 12);
    for (Pose& p : d.model) p.at = {double(k), double(&p - d.model.data()), 1.0 / 3};
    if (k % 5 == 0) d.kind = Draw3::Kind::Kernel, d.kernel.params.assign(k % 7, 0.5f), d.kernel.outputs = {1, 2, 3};
    paths.emplace_back(k % 9, k % 120, k);
  }
  std::vector<Hash> got(draws.size()), beside(paths.size());
  for (std::size_t k = 0; k < draws.size(); ++k) {
    hasher.add(draws[k], &got[k]);
    if (k % 3) hasher.add(paths[k].verbs, paths[k].points, &beside[k]);
  }
  hasher.finish();
  for (std::size_t k = 0; k < draws.size(); ++k) {
    ASSERT_EQ(got[k], draw3_hash(draws[k])) << k;
    if (k % 3) ASSERT_EQ(beside[k], paths[k].hash()) << k;
  }
  const detail::PathHasher::Counts n = hasher.counts();
  if (blake3_simd_degree() > 1) EXPECT_GT(n.together, 400u);
}

TEST(PathHasher, WhatIsDroppedIsNeitherMadeNorInTheWay) {
  detail::PathHasher hasher;
  const Path a(4, 9, 1), b(4, 9, 2);
  Hash gone, kept;
  hasher.add(a.verbs, a.points, &gone);
  if (blake3_simd_degree() < 2) GTEST_SKIP() << "nothing is staged on this machine";
  hasher.drop();
  hasher.add(b.verbs, b.points, &kept);
  hasher.finish();
  EXPECT_TRUE(gone.is_zero());
  EXPECT_EQ(kept, b.hash());
}

}  // namespace
}  // namespace palladion::scene
