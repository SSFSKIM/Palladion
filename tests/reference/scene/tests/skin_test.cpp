// How deep a place lies in bodies that lie apart, in one another, through one another and flush.
#include "skin.h"

#include <gtest/gtest.h>

#include <random>

#include "palladion/eval/depth.h"

namespace {
using namespace palladion::reference::scene;

struct Box {
  Vec low, high;
  bool holds(const Vec& p) const { return p.x > low.x && p.x < high.x && p.y > low.y && p.y < high.y && p.z > low.z && p.z < high.z; }
};

/// `turned`: each side is cut in two along its other diagonal.
void add(std::vector<Triangle>& to, const Box& b, const Place& at = {}, bool turned = false) {
  const auto corner = [&](int k) { return at.point({k & 1 ? b.high.x : b.low.x, k & 2 ? b.high.y : b.low.y, k & 4 ? b.high.z : b.low.z}); };
  for (auto f : {std::array{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) {
    if (turned) f = {f[1], f[2], f[3], f[0]};
    to.push_back({corner(f[0]), corner(f[1]), corner(f[2])}), to.push_back({corner(f[0]), corner(f[2]), corner(f[3])});
  }
}
void add_ball(std::vector<Triangle>& to, const Vec& at, double radius, int rows) {
  const auto on = [&](int u, int v) {
    if (v == 0 || v == rows) return at + Vec{0, 0, v ? -radius : radius};
    const double a = kPi * (u % (2 * rows)) / rows, b = kPi * v / rows;
    return at + Vec{std::sin(b) * std::cos(a), std::sin(b) * std::sin(a), std::cos(b)} * radius;
  };
  for (int v = 0; v < rows; ++v)
    for (int u = 0; u < 2 * rows; ++u) {
      if (v + 1 < rows) to.push_back({on(u, v), on(u, v + 1), on(u + 1, v + 1)});
      if (v) to.push_back({on(u, v), on(u + 1, v + 1), on(u + 1, v)});
    }
}
/// The least distance to where a place of `boxes` stops being one: over their sides, square by square, what lies in no other.
double off(const std::vector<Box>& boxes, const Vec& p, int grid) {
  double nearest = 1e300;
  for (const Box& b : boxes)
    for (int side = 0; side < 6; ++side)
      for (int i = 0; i <= grid; ++i)
        for (int j = 0; j <= grid; ++j) {
          double c[3];
          const int k = side / 2;
          c[k] = side % 2 ? b.high[k] : b.low[k];
          for (const auto& [axis, at] : {std::pair{(k + 1) % 3, i}, {(k + 2) % 3, j}}) c[axis] = b.low[axis] + (b.high[axis] - b.low[axis]) * at / grid;
          const Vec q{c[0], c[1], c[2]};
          Vec out = q;
          (k == 0 ? out.x : k == 1 ? out.y : out.z) += side % 2 ? 1e-6 : -1e-6;  // past a gap that counts as none
          if (std::none_of(boxes.begin(), boxes.end(), [&](const Box& o) { return o.holds(out); })) nearest = std::min(nearest, length(p - q));
        }
  return nearest;
}

TEST(ExactSkin, OfBoxesThroughOneAnother) {
  const std::vector<std::vector<Box>> cases = {
      {{{0, 0, 0}, {1, .6, .5}}},
      {{{0, 0, 0}, {1, .6, .5}}, {{.3, .2, -.4}, {.7, .5, .9}}},             // a post through a plate
      {{{0, 0, 0}, {1, .6, .5}}, {{1, 0, 0}, {1.7, .6, .5}}},                // flush, a whole wall
      {{{0, 0, 0}, {1, .6, .5}}, {{1 + 1e-7, .1, .1}, {1.7, .4, .3}}},       // and a part of one, but for a hair
      {{{0, 0, 0}, {1, .6, .5}}, {{.2, .2, .1}, {.6, .4, .3}}},              // one in the other
  };
  std::mt19937 luck(3);
  std::uniform_real_distribution<double> any(0, 1);
  for (std::size_t n = 0; n < cases.size(); ++n) {
    std::vector<Triangle> all;
    for (const Box& b : cases[n]) add(all, b);
    const Skin skin(all, 2);
    for (int k = 0; k < 40; ++k) {
      const Box& b = cases[n][std::size_t(k) % cases[n].size()];
      const Vec p = b.low + (b.high - b.low) * Vec{any(luck), any(luck), any(luck)};
      const double is = off(cases[n], p, 160);
      EXPECT_LE(skin.far(p), is + 1e-6) << n;
      EXPECT_GE(skin.far(p), is - 1.5 / 160) << n;  // a place of theirs lies so near to the nearest one
    }
  }
}

TEST(ExactSkin, AsTheAuthorsOwnQuestionAnswers) {
  // The SDK's depth_at is another program's; the two agree on bodies turned and through one another.
  std::vector<Triangle> all;
  const Frame f(unit({.3, .5, .8}));
  add(all, {{-.6, -.1, -.1}, {.6, .1, .1}}, {f.x, f.y, f.z, {.1, 0, .05}});
  add_ball(all, {0, 0, 0}, .4, 24), add_ball(all, {.5, .1, 0}, .3, 17);
  std::vector<palladion::eval::BodyDepth::Triangle> theirs;
  for (const Triangle& t : all) theirs.push_back({{{t.a.x, t.a.y, t.a.z}, {t.b.x, t.b.y, t.b.z}, {t.c.x, t.c.y, t.c.z}}});
  const Skin skin(all, 2);
  const palladion::eval::BodyDepth depth(theirs);
  std::mt19937 luck(5);
  std::uniform_real_distribution<double> any(-.8, .8);
  int inside = 0;
  for (int k = 0; k < 3000; ++k) {
    const Vec p{any(luck), any(luck), any(luck)};
    const bool in = skin.winds(p) > 0;
    EXPECT_NEAR(skin.far(p), (in ? 1 : -1) * depth.at({p.x, p.y, p.z}), 1e-5);
    inside += in;
  }
  EXPECT_GT(inside, 200);
}

TEST(ExactSkin, BeginsWhereAGapGrowsTooWide) {
  // One box over another, whose floor rises by 6e-6 along x: as far as the gap counts as none, neither wall is skin.
  const double limit = (Skin::kFlush * length({1, 1, 2}) - 1e-6) / 6e-6;
  for (const bool lower : {false, true})
    for (const bool upper : {false, true}) {
      std::vector<Triangle> all;
      add(all, {{0, 0, 0}, {1, 1, 1}}, {}, lower);
      const std::size_t from = all.size();
      add(all, {{0, 0, 1}, {1, 1, 2}}, {}, upper);
      for (std::size_t k = from; k < all.size(); ++k)
        for (Vec* p : {&all[k].a, &all[k].b, &all[k].c})
          if (p->z == 1) p->z += 1e-6 + 6e-6 * p->x;
      double begins[2] = {1, 1}, area[2] = {0, 0};
      for (const Triangle& t : Skin(all).skin()) {
        const Vec n = cross(t.b - t.a, t.c - t.a) / 2;
        if (std::fabs(t.a.z - 1) > 1e-4 || std::fabs(n.z) < .5 * length(n)) continue;
        begins[n.z > 0] = std::min({begins[n.z > 0], t.a.x, t.b.x, t.c.x}), area[n.z > 0] += length(n);
      }
      for (int k = 0; k < 2; ++k) {
        EXPECT_NEAR(begins[k], limit, 1e-4) << lower << upper << k;
        EXPECT_NEAR(area[k], 1 - limit, 1e-4) << lower << upper << k;
      }
    }
}

/// About z from 0 to `height`, its side in `sides` parts and either end in as many as is said, or left out by 0.
std::vector<Triangle> cylinder(double radius, double height, int sides, int bottom, int top) {
  std::vector<Triangle> out;
  const auto on = [&](int k, int of, double z) { return Vec{radius * std::cos(2 * kPi * (k % of) / of), radius * std::sin(2 * kPi * (k % of) / of), z}; };
  for (int k = 0; k < sides; ++k) {
    const Vec a = on(k, sides, 0), b = on(k + 1, sides, 0), c = on(k + 1, sides, height), d = on(k, sides, height);
    out.push_back({a, b, c}), out.push_back({a, c, d});
  }
  for (int k = 0; k < bottom; ++k) out.push_back({{}, on(k + 1, bottom, 0), on(k, bottom, 0)});
  for (int k = 0; k < top; ++k) out.push_back({{0, 0, height}, on(k, top, height), on(k + 1, top, height)});
  return out;
}

TEST(ExactSkin, RefusesWhatIsNotClosed) {
  std::vector<Triangle> box;
  add(box, {{0, 0, 0}, {1, .6, .5}});
  EXPECT_NO_THROW(Skin{box});
  std::vector<Triangle> open = box, sheet(box.begin() + 2, box.begin() + 4), turned = box;
  open.erase(open.begin() + 2, open.begin() + 4);  // its top
  std::swap(turned[2].b, turned[2].c);
  EXPECT_THROW(Skin{open}, std::runtime_error);
  EXPECT_THROW(Skin{sheet}, std::runtime_error);
  EXPECT_THROW(Skin{turned}, std::runtime_error);
  EXPECT_THROW(Skin{cylinder(.4, 1, 64, 64, 0)}, std::runtime_error);
  EXPECT_THROW(Skin{cylinder(.02, 1, 64, 64, 0)}, std::runtime_error);  // a long tube, open at one end
  // A side and its ends, whose corners lie apart: hairs of light come through, and it is closed.
  const Skin skin(cylinder(.4, 1, 96, 64, 80));
  std::mt19937 luck(9);
  std::uniform_real_distribution<double> any(0, 1);
  for (int k = 0; k < 500; ++k) {
    const double r = .45 * any(luck), turn = 2 * kPi * any(luck), z = 1.2 * any(luck) - .1;
    const double is = std::max({r - .4, -z, z - 1}), beside = std::hypot(std::max(r - .4, 0.0), std::max({-z, z - 1, 0.0}));
    if (std::fabs(is) < 2e-3) continue;
    const Vec p{r * std::cos(turn), r * std::sin(turn), z};
    EXPECT_EQ(skin.winds(p), is < 0) << r << " " << z;
    EXPECT_NEAR(skin.far(p), is < 0 ? -is : beside, 1e-3) << r << " " << z;
  }
}

TEST(ExactSkin, ARayThroughASharedEdgePassesOnce) {
  // Whichever corner each triangle begins with, and where the weights are no numbers that add up to 1.
  const std::array<Vec, 3> one{Vec{0, 1, 0}, {0, 0, 0}, {1, 1, 0}}, other{Vec{0, 0, 0}, {1, 0, 0}, {1, 1, 0}};
  for (const double at : {.3, .1, .7, 1 / 3.0, .9})
    for (const double way : {1, -1})
      for (std::size_t a = 0; a < 3; ++a)
        for (std::size_t b = 0; b < 3; ++b) {
          const Tree tree({{one[a], one[(a + 1) % 3], one[(a + 2) % 3]}, {other[b], other[(b + 1) % 3], other[(b + 2) % 3]}});
          const Ray ray{{at, at, -way}, {0, 0, way}};
          int met = 0, times = 0;
          tree.walk(ray, 1e300, [&](const Meeting& m, double&) { ++met, times += passed(m, ray.along, Frame(ray.along)); });
          EXPECT_EQ(met, 2) << at;
          EXPECT_EQ(times, -way) << at << " " << way << " " << a << b;  // their front is +z
        }
}

}  // namespace
