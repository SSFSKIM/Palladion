// Which bricks a smoke has, and how far places are from a mesh: without a card.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "../src/gas/bricks.h"
#include "../src/gas/distances.h"

namespace palladion::sim::gas {
namespace {

TEST(Gas, BricksWrapWhatIsFullAndEachLevelTheFinerOne) {
  const Rules rules{4, .004f, .05f, true};
  std::vector<Key> keys = bricks_of({}, {}, {{0, 0, 3}, {1, 0, 3}}, rules);
  EXPECT_TRUE(std::ranges::is_sorted(keys));
  EXPECT_EQ(std::ranges::count_if(keys, [](Key k) { return level_of(k) == 0; }), 4 * 3 * 3);
  const auto has = [&](std::uint32_t l, const Place& p) { return std::ranges::binary_search(keys, key_of(l, p)); };
  const auto wrapped = [&] {
    for (const Key k : keys) {
      const Place p = place_of(k);
      EXPECT_GE(p[2], 0);
      if (level_of(k) == 4) continue;
      for (int j = 0; j < 27; ++j) {  // all that lies beside a brick's parent is there, but for what is below the ground
        const Place q{(p[0] >> 1) + j % 3 - 1, (p[1] >> 1) + j / 3 % 3 - 1, (p[2] >> 1) + j / 9 - 1};
        EXPECT_TRUE(q[2] < 0 || has(level_of(k) + 1, q));
      }
    }
  };
  wrapped();
  const Beside b = beside_of(keys);
  for (std::size_t i = 0; i < keys.size(); ++i) {
    const Place p = place_of(keys[i]);
    for (int j = 0; j < 27; ++j) {
      const Key k = key_of(level_of(keys[i]), {p[0] + j % 3 - 1, p[1] + j / 3 % 3 - 1, p[2] + j / 9 - 1});
      EXPECT_EQ(b.beside[i][std::size_t(j)] == kNone, !std::ranges::binary_search(keys, k));
      if (b.beside[i][std::size_t(j)] != kNone) EXPECT_EQ(keys[b.beside[i][std::size_t(j)]], k);
    }
    EXPECT_EQ(b.up[i] == kNone, level_of(keys[i]) == 4);
  }

  // What has become smooth is left to the coarser level; one of its eighths that grows rough gets finer bricks again.
  std::vector<Most> most(keys.size(), Most{});
  const auto of = [&](std::uint32_t l, const Place& p) -> Most& { return most[std::size_t(std::ranges::lower_bound(keys, key_of(l, p)) - keys.begin())]; };
  of(0, {0, 0, 3}) = {1, .01f, .01f}, of(1, {0, 0, 1}) = {1, .01f};
  std::vector<Key> next = bricks_of(keys, most, {}, rules);
  EXPECT_EQ(std::ranges::count_if(next, [](Key k) { return level_of(k) == 0; }), 0);
  of(1, {0, 0, 1}) = {1, 0, 0, 0, 0, 0, .3f};  // x above, z above
  keys = bricks_of(keys, most, {}, rules);
  EXPECT_TRUE(has(0, {1, 0, 3}) && has(0, {2, 1, 4}) && !has(0, {-1, 0, 3}));
  EXPECT_EQ(std::ranges::count_if(keys, [](Key k) { return level_of(k) == 0; }), 27);
  wrapped();
}

TEST(Gas, AMeshSaysHowFarItsSkinIs) {
  // A box of 2 x 1 x .5 with its fronts outward.
  const std::vector<std::array<float, 3>> p{{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}, {0, 0, .5f}, {2, 0, .5f}, {2, 1, .5f}, {0, 1, .5f}};
  const std::vector<std::array<std::uint32_t, 3>> f{{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
  // And one with a triangle on an edge that is as good as none, as what cuts leaves: which way it looks is a rounding.
  auto more = p;
  auto cut = f;
  more.push_back({1, 1e-7f, -1e-7f}), cut[4] = {0, 1, 8}, cut.push_back({8, 1, 5}), cut.push_back({0, 8, 5});
  for (const int kind : {0, 1, 2}) {
    const bool open = kind == 1;
    const Distances d = distances_of(kind == 2 ? more : p, kind == 2 ? cut : f, open, .05f);
    double off = 0;
    for (std::size_t i = 0; i < d.coarse.size(); ++i) {
      const std::size_t nx = d.across[0] + 1, ny = d.across[1] + 1;
      const double x = d.low[0] + 8. * d.cell * double(i % nx) - 1, y = d.low[1] + 8. * d.cell * double(i / nx % ny) - .5, z = d.low[2] + 8. * d.cell * double(i / nx / ny) - .25;
      const double qx = std::abs(x) - 1, qy = std::abs(y) - .5, qz = std::abs(z) - .25;
      double is = std::hypot(std::max(qx, 0.), std::max(qy, 0.), std::max(qz, 0.)) + std::min(std::max({qx, qy, qz}), 0.);
      if (open) is = std::abs(is);
      off = std::max(off, std::abs(is - d.coarse[i]));
    }
    EXPECT_LT(off, 1e-5) << kind;
    EXPECT_EQ(d.fine.size() % 729, 0u);
    EXPECT_GT(d.fine.size(), 0u);
  }
}

}  // namespace
}  // namespace palladion::sim::gas
