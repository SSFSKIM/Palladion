#include "palladion/render/inside/places.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <cmath>
#include <numbers>

namespace palladion::render::inside {
namespace {
using U = std::uint32_t;
using V3 = std::array<float, 3>;
struct Mesh {
  std::vector<V3> points;
  std::vector<U> corners;
  Skin skin() const { return {points, corners}; }
};
Mesh ball(float radius, U rings, float flat = 1) {
  Mesh m;
  for (U i = 0; i <= rings; ++i)
    for (U j = 0; j <= 2 * rings; ++j) {
      const float a = std::numbers::pi_v<float> * float(i) / float(rings), b = std::numbers::pi_v<float> * float(j) / float(rings);
      m.points.push_back({radius * std::sin(a) * std::cos(b), radius * std::sin(a) * std::sin(b), flat * radius * std::cos(a)});
    }
  for (U i = 0; i < rings; ++i)
    for (U j = 0; j < 2 * rings; ++j) {
      const U a = i * (2 * rings + 1) + j, b = a + 2 * rings + 1;
      m.corners.insert(m.corners.end(), {a, b, b + 1, a, b + 1, a + 1});
    }
  return m;
}
float off(const V3& a, const V3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 at(const Mesh& m, const Spot& s) {
  V3 out{};
  for (std::size_t k = 0; k < 3; ++k) out[k] = m.points[m.corners[3 * s.triangle]][k] * (1 - s.u - s.v) + m.points[m.corners[3 * s.triangle + 1]][k] * s.u + m.points[m.corners[3 * s.triangle + 2]][k] * s.v;
  return out;
}
/// The places that a point reads.
std::vector<U> read(const Places& p, const V3& x) {
  const auto c = [&](std::size_t k) { return std::int32_t(std::floor(x[k] / p.side)); };
  const auto [first, many] = p.cells[cell_of(c(0), c(1), c(2), U(p.cells.size() - 1))];
  std::vector<U> out;
  for (U k = first; k < first + many; ++k)
    if (off(p.nodes[p.inside[k]].at, x) < p.nodes[p.inside[k]].reach) out.push_back(p.inside[k]);
  return out;
}

// Places cover a body evenly: their areas and their groups' are the whole skin, none stands on another, and every point of the skin reads
// some that face its way.
TEST(InsidePlaces, CoverABodysSkin) {
  const Mesh m = ball(.05f, 96);
  const auto began = std::chrono::steady_clock::now();
  const Places p = places_on(m.skin(), {.0045, .0026, .0014});
  std::printf("[inside] %u places, groups %u %u %u %u, %.0f ms\n", p.count(), p.level[2] - p.level[1], p.level[3] - p.level[2], p.level[4] - p.level[3], p.level[5] - p.level[4],
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
  const double area = 4 * std::numbers::pi * .05 * .05, far = .5 * .0026;
  EXPECT_NEAR(p.count() / (area * .68 / (far * far)), 1, .35);
  for (U l = 0; l < Places::kLevels; ++l) {
    double sum = 0;
    for (U i = p.level[l]; i < p.level[l + 1]; ++i) sum += double(p.nodes[i].area);
    EXPECT_NEAR(sum / area, 1, .01) << l;
    if (l) EXPECT_LT(3 * (p.level[l + 1] - p.level[l]), p.level[l] - p.level[l - 1]) << l;
  }
  for (U i = 0; i < p.count(); ++i) {
    EXPECT_NEAR(off(p.nodes[i].at, at(m, p.spots[i * Places::kSpots])), 0, 1e-6);
    for (U j = i + 1; j < std::min(p.count(), i + 40); ++j) EXPECT_GT(off(p.nodes[i].at, p.nodes[j].at), .29 * far);
  }
  for (U i = 0; i < p.level[Places::kLevels - 1]; ++i) {
    U found = 0;
    for (U k = p.first[p.parent[i]]; k < p.first[p.parent[i] + 1]; ++k) found += p.members[k] == i;
    ASSERT_EQ(found, 1u) << i;
  }
  for (const V3& x : m.points) {
    const auto near = read(p, x);
    ASSERT_FALSE(near.empty());
    bool facing = false;
    for (const U k : near) facing = facing || dot(p.nodes[k].normal, x) > 0;
    EXPECT_TRUE(facing);
  }
}

// The two sides of something thin have places of their own, and a small body of a clear stuff some still.
TEST(InsidePlaces, KeepThinThingsSidesApart) {
  const Mesh m = ball(.03f, 64, .02f);
  const Places p = places_on(m.skin(), {.002, .002, .002});
  double up = 0, down = 0;
  for (U i = 0; i < p.count(); ++i) (p.nodes[i].normal[2] > 0 ? up : down) += double(p.nodes[i].area);
  EXPECT_NEAR(up / down, 1, .03);
  for (U i = 0; i < p.count(); ++i)
    for (U s = 1; s < Places::kSpots; ++s) {
      const V3 x = at(m, p.spots[i * Places::kSpots + s]);
      EXPECT_EQ(x[2] > 0, p.nodes[i].at[2] > 0) << i;
    }
  EXPECT_GT(places_on(ball(.001f, 16).skin(), {.1, .1, .1}).count(), 0u);
}

TEST(InsidePlaces, AreOnlySoManyAndTheSameEachTime) {
  const Mesh m = ball(1, 64);
  const Places p = places_on(m.skin(), {.0045, .0026, .0014}), q = places_on(m.skin(), {.0045, .0026, .0014});
  EXPECT_LE(p.count(), Places::kMost * 5 / 4);
  EXPECT_GE(p.count(), Places::kMost / 2);
  ASSERT_EQ(p.nodes.size(), q.nodes.size());
  EXPECT_EQ(std::memcmp(p.nodes.data(), q.nodes.data(), p.nodes.size() * sizeof(Places::Node)), 0);
  EXPECT_EQ(p.inside, q.inside);
  EXPECT_EQ(places_on({}, {.1, .1, .1}).count(), 0u);
}
}  // namespace
}  // namespace palladion::render::inside
