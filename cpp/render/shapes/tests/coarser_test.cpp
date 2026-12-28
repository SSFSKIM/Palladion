#include "palladion/render/shapes/coarser.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <numbers>

namespace palladion::render::shapes::testing {
namespace {

using U = std::uint32_t;
using P = std::array<double, 3>;

P operator+(P a, P b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
P operator-(P a, P b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
P operator*(P a, double t) { return {a[0] * t, a[1] * t, a[2] * t}; }
double dot(P a, P b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
P cross(P a, P b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double length(P a) { return std::sqrt(dot(a, a)); }
P unit(P a) { return a * (1 / length(a)); }

struct Mesh {
  std::vector<double> p, n, uv, uv2, value, tangent;
  std::vector<float> color;
  std::vector<U> index;
  MeshView view() const { return {p, n, uv, uv2, value, color, 4, index, tangent}; }
  U size() const { return U(p.size() / 3); }
  P point(U i) const { return {p[3 * i], p[3 * i + 1], p[3 * i + 2]}; }
  P normal(U c) const {
    const U i = c / 3 * 3;
    const P a = point(index[i]);
    return unit(cross(point(index[i + 1]) - a, point(index[i + 2]) - a));
  }
  void vertex(P a, P b) {
    p.insert(p.end(), a.begin(), a.end());
    n.insert(n.end(), b.begin(), b.end());
  }
  void grid(U x, U y, auto add) {
    const U start = size();
    for (U j = 0; j <= y; ++j)
      for (U i = 0; i <= x; ++i) {
        const U a = start + j * (x + 1) + i, b = a + x + 1;
        add(double(i) / x, double(j) / y);
        if (i < x && j < y) index.insert(index.end(), {a, a + 1, b, b, a + 1, b + 1});
      }
  }
};

enum Solid { sphere, box, rock, floe };

Mesh solid(Solid kind, U sides = 6) {
  Mesh m;
  for (U k = 0; k < 3; ++k)
    for (double d : {-1., 1.})
      m.grid(sides, sides, [&](double s, double t) {
        P p{}, n{};
        p[k] = n[k] = d;
        p[(k + 1) % 3] = std::round((2 * s - 1) * sides) * d / sides;
        p[(k + 2) % 3] = std::round((2 * t - 1) * sides) / sides;
        if (kind == sphere || kind == rock) {
          n = p = unit(p);
          if (kind == rock) p = p * (1 + .07 * std::sin(p[0] * 9 + p[2] * 5));
        }
        if (kind == floe) {
          p[2] *= .13;
          m.color.insert(m.color.end(), {float(.8 + .1 * p[0] * p[1]), .9f, 1.f, 1.f});
        }
        m.vertex(p, n);
      });
  if (kind == rock) m.n.clear();
  return m;
}

Mesh sheet(U x, U y, U leaves = 1) {
  Mesh m;
  for (U leaf = 0; leaf < leaves; ++leaf)
    m.grid(x, y, [&](double s, double t) { m.vertex({2 * leaf + s, t, 0}, {0, 0, 1}); });
  return m;
}

struct Triangle {
  P a, b, c;
  P normal() const { return cross(b - a, c - a); }
  double area() const { return .5 * length(normal()); }
  double distance2(P p) const {
    const P n = normal();
    double best = 1e100;
    bool inside = true;
    for (auto [x, y] : {std::pair{a, b}, {b, c}, {c, a}}) {
      const P e = y - x, v = p - x;
      if (dot(cross(e, v), n) < 0) inside = false;
      const P r = v - e * std::clamp(dot(e, v) / dot(e, e), 0., 1.);
      best = std::min(best, dot(r, r));
    }
    const double h = dot(n, p - a);
    return inside ? h * h / dot(n, n) : best;
  }
};

// Exhaustive point-to-triangle search, including samples away from the vertices, midpoints and centroid.
double distance(std::span<const Triangle> from, std::span<const Triangle> to) {
  double worst = 0;
  for (const auto& t : from)
    for (int i = 0; i <= 6; ++i)
      for (int j = 0; j <= 6 - i; ++j) {
        const P p = (t.a * i + t.b * j + t.c * (6 - i - j)) * (1. / 6);
        double nearest = 1e100;
        for (const auto& f : to) {
          nearest = std::min(nearest, f.distance2(p));
          if (nearest <= worst) break;
        }
        worst = std::max(worst, nearest);
      }
  return std::sqrt(worst);
}

void check(const Mesh& m, double size, auto inspect, bool required = true, U pieces = 1) {
  auto result = coarser_of(m.view());
  const auto again = coarser_of(m.view());
  EXPECT_EQ(result.indices, again.indices);
  U last = U(m.index.size()), end = 0;
  float error = 0;
  std::cout << "  " << last / 3;
  if (required) { ASSERT_NE(result.rungs[0].count, 0u); }
  for (U k = 0; k < kRungs; ++k) {
    const Rung r = result.rungs[k];
    EXPECT_EQ(again.rungs[k].first, r.first);
    EXPECT_EQ(again.rungs[k].count, r.count);
    EXPECT_EQ(again.rungs[k].far, r.far);
    EXPECT_GE(r.far, error);
    error = r.far;
    if (!r.count) {
      EXPECT_EQ(r.far, std::numeric_limits<float>::infinity());
      last = 0;
      continue;
    }
    std::cout << " -> " << r.count / 3 << " (" << r.far / size << ")";
    EXPECT_TRUE(std::isfinite(r.far));
    EXPECT_EQ(r.first, end);
    ASSERT_EQ(r.count % 3, 0u);
    ASSERT_LE(r.count, 2 * last / 3);
    last = r.count;
    end += r.count;
    ASSERT_LE(end, result.indices.size());
    auto corners = std::span(result.indices).subspan(r.first, r.count);
    std::vector<std::vector<Triangle>> full(pieces), coarse(pieces);
    auto add = [&](auto& list, std::span<const U> indices) {
      for (U i = 0; i < indices.size(); i += 3) {
        Triangle t{m.point(indices[i]), m.point(indices[i + 1]), m.point(indices[i + 2])};
        if (t.area() > 0) list[pieces == 1 ? 0 : U(t.a[0] / 2)].push_back(t);
      }
    };
    add(full, m.index);
    std::vector<U> vertices;
    for (U c : corners) {
      if (m.n.empty()) { ASSERT_LT(c, m.index.size()); }
      const U v = m.n.empty() ? m.index[c] : c;
      ASSERT_LT(v, m.size());
      vertices.push_back(v);
    }
    add(coarse, vertices);
    U count = 0;
    for (U i = 0; i < pieces; ++i) {
      ASSERT_FALSE(coarse[i].empty());
      count += U(coarse[i].size());
      EXPECT_LE(distance(full[i], coarse[i]), r.far + 1e-9 * size);
      EXPECT_LE(distance(coarse[i], full[i]), r.far + 1e-9 * size);
      if (pieces > 1) {
        double area = 0;
        for (auto t : coarse[i]) area += t.area();
        EXPECT_NEAR(area, 1., .02);
      }
    }
    ASSERT_EQ(count, r.count / 3);
    inspect(std::span(vertices), corners, r.far);
  }
  EXPECT_EQ(end, result.indices.size());
  std::cout << '\n';
}

TEST(Coarser, Sphere) {
  const Mesh m = solid(sphere, 8);
  const auto result = coarser_of(m.view());
  ASSERT_GT(result.rungs[2].count, 0u);
  EXPECT_LE(result.rungs[0].count, m.index.size() / 3);
  EXPECT_LT(result.rungs[0].far, .16f);
  check(m, 2, [&](auto v, auto, float) {
    for (U i = 0; i < v.size(); i += 3) {
      const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
      EXPECT_GT(dot(t.normal(), t.a), 0);
    }
  });
}

TEST(Coarser, HardBoxAndColoredSlab) {
  for (auto kind : {box, floe}) {
    const Mesh m = solid(kind, 8);
    // A straight seam may shorten as long as both sides still meet along the same segments.
    const auto r = coarser_of(m.view());
    EXPECT_GT(r.rungs[2].count, 0u);
    EXPECT_LE(r.rungs[2].count, 48u * 3);
    check(m, 2, [&](auto v, auto, float far) {
      if (kind == box) { EXPECT_LT(far, 1e-6); }
      std::map<std::pair<P, P>, int> edges;
      for (U i = 0; i < v.size(); ++i) {
        const P a = m.point(v[i]), b = m.point(v[i % 3 == 2 ? i - 2 : i + 1]);
        ++edges[{a, b}];
        --edges[{b, a}];
      }
      for (const auto& edge : edges) EXPECT_EQ(edge.second, 0);
      for (U i = 0; i < v.size(); i += 3) {
        const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
        for (U j = i; j < i + 3; ++j) {
          const U n = v[j] * 3;
          EXPECT_NEAR(dot(unit(t.normal()), {m.n[n], m.n[n + 1], m.n[n + 2]}), 1, 1e-10);
        }
      }
    });
  }
}

TEST(Coarser, CylinderSeam) {
  Mesh m;
  m.grid(24, 8, [&](double s, double t) {
    const double a = s == 1 ? 0 : 2 * std::numbers::pi * s;
    const double x = std::cos(a), y = std::sin(a);
    m.vertex({x, y, 2 * t}, {x, y, 0});
    m.uv.insert(m.uv.end(), {s, t});
  });
  check(m, 2, [&](auto v, auto, float far) {
    EXPECT_LT(far, .01);
    bool left = false, right = false;
    for (U i = 0; i < v.size(); i += 3) {
      const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
      EXPECT_GT(dot(t.normal(), t.a), 0);
      for (U j = i; j < i + 3; ++j) {
        double s = m.uv[2 * v[j]];
        left |= s == 0;
        right |= s == 1;
        EXPECT_LT(std::abs(s - m.uv[2 * v[i]]), .5);
      }
    }
    EXPECT_TRUE(left && right);
  });
}

TEST(Coarser, FlatRockUsesTheBestOriginalCorners) {
  const Mesh m = solid(rock, 8);
  check(m, 2, [&](auto v, auto c, float far) {
    EXPECT_GT(far, .01);
    EXPECT_LT(far, 1.2);
    for (U i = 0; i < v.size(); i += 3) {
      const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
      const P n = unit(t.normal());
      EXPECT_GT(dot(n, t.a), 0);
      for (U j = i; j < i + 3; ++j)
        for (U f = 0; f < m.index.size(); ++f)
          if (m.point(m.index[f]) == m.point(v[j])) { EXPECT_GE(dot(n, m.normal(c[j])) + 1e-12, dot(n, m.normal(f))); }
    }
  });
}

// Hills without normals, as an author's own ground: each list a quarter of the last, down to the third.
TEST(Coarser, FlatHillsHaveEveryList) {
  Mesh m;
  constexpr U side = 120;
  m.grid(side, side, [&](double s, double t) {
    const double x = 2 * s - 1, y = 2 * t - 1;
    m.vertex({x, y, .07 * (std::sin(7 * x) + std::cos(5 * y + 2 * x))}, {0, 0, 1});
  });
  m.n.clear();
  const auto r = coarser_of(m.view());
  std::cout << "  hills " << m.index.size() / 3;
  for (const Rung& g : r.rungs) std::cout << " -> " << g.count / 3 << " (" << g.far << ")";
  std::cout << '\n';
  for (const Rung& g : r.rungs) EXPECT_GT(g.count, 0u);
  EXPECT_LE(r.rungs[2].count, m.index.size() / 40);
}

TEST(Coarser, SheetAndSeparateLeaves) {
  for (U pieces : {1, 200}) {
    const Mesh m = pieces == 1 ? sheet(15, 12) : sheet(3, 2, pieces);
    check(m, 1, [&](auto v, auto, float far) {
      EXPECT_LT(far, 1e-6);
      for (U i = 0; i < v.size(); i += 3) {
        const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
        EXPECT_GT(t.normal()[2], 0);
      }
    }, true, pieces);
  }
}

TEST(Coarser, ShadingEvenWhenPositionsAreExact) {
  for (U channel = 0; channel < 6; ++channel) {
    Mesh m = sheet(10, 10);
    for (U i = 0; i < m.size(); ++i) {
      const double a = double(i * 41 % 61) / 60;
      if (channel == 0) m.value.push_back(a);
      if (channel == 1) m.uv.insert(m.uv.end(), {m.point(i)[0] + a * .04, m.point(i)[1]});
      if (channel == 2) m.uv2.insert(m.uv2.end(), {m.point(i)[0], m.point(i)[1] + a * .04});
      if (channel == 3) m.color.insert(m.color.end(), {1, 1, 1, float(a)});
      if (channel == 4) m.n[i * 3] = a;
      if (channel == 5) m.tangent.insert(m.tangent.end(), {1, 0, 0, i % 11 < 5 ? 1. : -1.});  // a map that turns over
    }
    const auto result = coarser_of(m.view());
    ASSERT_GT(result.rungs[0].count, 0u);
    EXPECT_GT(result.rungs[0].far, .01);
    // At a removed vertex the interpolated scalar on the plane is unambiguous. A coincident
    // vertex on a remote face with the right colour is not a substitute.
    if (channel != 0) continue;
    for (Rung r : result.rungs) {
      if (!r.count) break;
      double worst = 0;
      for (U i = 0; i < m.size(); ++i) {
        double best = 1e10;
        for (U j = r.first; j < r.first + r.count; j += 3) {
          U u = result.indices[j], v = result.indices[j + 1], w = result.indices[j + 2];
          P a = m.point(u), b = m.point(v), c = m.point(w), p = m.point(i);
          const double area = cross(b - a, c - a)[2];
          const double x = cross(b - p, c - p)[2] / area, y = cross(c - p, a - p)[2] / area, z = 1 - x - y;
          if (std::min({x, y, z}) < -1e-9) continue;
          const double change = std::abs(m.value[i] - (x * m.value[u] + y * m.value[v] + z * m.value[w]));
          best = std::min(best, change * std::sqrt(area));
        }
        worst = std::max(worst, best);
      }
      EXPECT_GE(r.far + 1e-9, worst);
    }
  }
}

TEST(Coarser, NoGainOrBadTopology) {
  auto none = [](auto, auto, auto) {};
  Mesh m;
  EXPECT_TRUE(coarser_of(m.view()).indices.empty());
  m = sheet(1, 1);
  m.index.resize(3);
  EXPECT_TRUE(coarser_of(m.view()).indices.empty());
  m = sheet(7, 7);
  m.index.insert(m.index.end(), {0, 1, 2, 4, 4, 4});
  check(m, 1, none, false);
  m.index.insert(m.index.end(), {1, 8, 16});
  check(m, 1, none, false);
  // A doubled isolated triangle joined at just one point must not orphan a corner.
  m = sheet(6, 6);
  m.vertex({-.02, 0, 0}, {0, 0, 1});
  m.vertex({0, -.04, 0}, {0, 0, 1});
  m.index.insert(m.index.end(), {0, 49, 50, 0, 50, 49});
  check(m, 1, none, false);
  m = sheet(6, 6);
  for (U c = 0; c < 6 * 6 * 6; c += 3) m.index.insert(m.index.end(), {m.index[c + 2], m.index[c + 1], m.index[c]});
  m.n.clear();
  check(m, 1, [&](auto v, auto c, float) {
    double area[2]{};
    for (U i = 0; i < v.size(); i += 3) {
      const Triangle t{m.point(v[i]), m.point(v[i + 1]), m.point(v[i + 2])};
      area[t.normal()[2] > 0] += t.area();
      for (U j = i; j < i + 3; ++j) EXPECT_GT(dot(t.normal(), m.normal(c[j])), 0);
    }
    for (double a : area) EXPECT_NEAR(a, 1., 1e-10);
  }, false);
  for (double scale : {1e-250, 1e250}) {
    m = sheet(6, 6);
    for (double& x : m.p) x *= scale;
    check(m, scale, none, false);
  }
}

TEST(Coarser, LargeSphere) {
  const Mesh m = solid(sphere, 92);
  auto start = std::chrono::steady_clock::now();
  auto result = coarser_of(m.view());
  std::cout << m.index.size() / 3 << " triangles in "
            << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s\n";
  for (auto r : result.rungs) std::cout << " -> " << r.count / 3 << " (" << r.far / 2 << ")";
  std::cout << '\n';
  EXPECT_LE(result.rungs[2].count, m.index.size() / 32);
  EXPECT_GT(result.rungs[2].count, 0u);
}

}  // namespace
}  // namespace palladion::render::shapes::testing
