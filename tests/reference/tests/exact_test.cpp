// Self-test of the exact-area reference (C1 K4.a), ported from S1's selftest.cpp: what
// convinces us the reference is right, each against an independent computation.
#include "palladion/reference/exact.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <random>

#include "builder.h"
#include "palladion/reference/image.h"

using namespace palladion::reference;
using test::B;

namespace {

TEST(Exact, FloatSolidMatchesBytePaintWithoutQuantizing) {
  B b(8, 8, 19);
  b.draw(b.rect(1.25f, 1, 4, 4), b.solid(17, 128, 239, 179), .7f);
  auto old = render_exact(b.d, 0, 1);
  auto& paint = b.d.paints[0];
  paint.kind = 3;
  for (int i = 0; i < 4; ++i) {
    paint.geom[i] = paint.rgba[i] / 255.f;
    paint.rgba[i] = 0;
  }
  auto bytes = b.bytes();
  try {
    (void)pdl::parse(bytes.data(), bytes.size());
    FAIL() << "PDL v1 accepted a float solid";
  } catch (const std::runtime_error& e) {
    EXPECT_STREQ(e.what(), "pdl: float solid requires PDL v2");
  }
  bytes[4] = 2;
  const auto list = pdl::parse(bytes.data(), bytes.size());
  EXPECT_EQ(render_exact(list, 0, 1).px, old.px);
  for (float invalid : {-.1f, 1.1f, std::nanf("")}) {
    paint.geom[3] = invalid;
    bytes = b.bytes();
    bytes[4] = 2;
    EXPECT_THROW(pdl::parse(bytes.data(), bytes.size()), std::runtime_error);
  }
}

constexpr double kPi = 3.14159265358979323846;

RgbaImage render(const pdl::DisplayList& dl, double s = 1, uint32_t frame = 0) { return render_exact(dl, frame, s); }
double px(const RgbaImage& o, int i, int j, int c) { return o.px[(size_t(j) * size_t(o.width) + size_t(i)) * 4 + size_t(c)]; }
DevicePath dev(const pdl::DisplayList& dl, uint32_t node, double s = 1) {
  const auto& n = dl.nodes[node];
  return flatten(dl, n.path, 0, s, n.group, n.local, frame_height(dl, s), ExactOptions{}.flatten_tolerance_px);
}
PixelRect whole(const pdl::DisplayList& dl, double s = 1) { return {0, 0, frame_width(dl, s), frame_height(dl, s)}; }

// Exact area of a cubic segment's contribution 1/2 \int (x y' - y x') dt (5-point Gauss-Legendre
// integrates the degree-5 integrand exactly).
double cubic_area(const double P[4][2]) {
  static const double gx[5] = {-0.9061798459386640, -0.5384693101056831, 0, 0.5384693101056831, 0.9061798459386640};
  static const double gw[5] = {0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891};
  double a = 0;
  for (int q = 0; q < 5; ++q) {
    double t = 0.5 * (gx[q] + 1), u = 1 - t, xy[2], d[2];
    for (int c = 0; c < 2; ++c) {
      xy[c] = u * u * u * P[0][c] + 3 * u * u * t * P[1][c] + 3 * u * t * t * P[2][c] + t * t * t * P[3][c];
      d[c] = 3 * u * u * (P[1][c] - P[0][c]) + 6 * u * t * (P[2][c] - P[1][c]) + 3 * t * t * (P[3][c] - P[2][c]);
    }
    a += 0.5 * gw[q] * 0.5 * (xy[0] * d[1] - xy[1] * d[0]);
  }
  return a;
}

}  // namespace

// A half-plane edge at a known sub-pixel offset: the edge pixel reads the exact area, every
// other pixel exactly 0 or 1.
TEST(Exact, HalfPlaneIsExact) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> U(0, 1);
  double worst_v = 0, worst_h = 0, worst_other = 0;
  for (int n = 0; n < 300; ++n) {
    double t = n < 256 ? n / 256.0 + 1e-7 : U(rng);
    B b(24, 24);
    uint32_t w = b.solid(255, 255, 255);
    b.draw(b.rect(float(10 + t), 0, 24, 24), w);
    b.draw(b.rect(0, float(20 + t), 8, 24), w);
    RgbaImage o = render(b.d);
    worst_v = std::max(worst_v, std::fabs(px(o, 10, 5, 0) - (11.0 - double(float(10 + t)))));
    worst_h = std::max(worst_h, std::fabs(px(o, 3, 20, 0) - (21.0 - double(float(20 + t)))));
    for (int i = 0; i < 24; ++i)
      if (i != 10) worst_other = std::max(worst_other, std::fabs(px(o, i, 5, 0) - (i > 10 ? 1 : 0)));
  }
  EXPECT_LT(worst_v, 1e-6);  // float output
  EXPECT_LT(worst_h, 1e-6);
  EXPECT_EQ(worst_other, 0.0);
}

// Slanted single edges: the band-area method against the signed winding integral, computed
// by a different decomposition (split at integer x and y).
TEST(Exact, SlantedEdgesMatchWindingIntegral) {
  double worst = 0;
  for (int n = 0; n < 60; ++n) {
    double ang = 0.05 + n * 0.025, c = std::cos(ang), s = std::sin(ang);
    B b(40, 40);
    b.draw(b.poly({{20, 20}, {float(20 + 100 * c), float(20 + 100 * s)}, {float(20 + 100 * c - 100 * s), float(20 + 100 * s + 100 * c)}}),
           b.solid(255, 255, 255));
    RgbaImage o = render(b.d);
    std::vector<double> wi = winding_integral(dev(b.d, 0), whole(b.d));
    for (int j = 0; j < 40; ++j)
      for (int i = 0; i < 40; ++i) worst = std::max(worst, std::fabs(px(o, i, j, 0) - std::fabs(wi[size_t(j) * 40 + size_t(i)])));
  }
  EXPECT_LT(worst, 1e-6);
}

// Areas of curved and polygonal discs: a cubic circle within the flattening tolerance of its
// exact Bezier area, and a 2000-gon exactly its shoelace area.
TEST(Exact, DiscAreas) {
  double r = 100, cx = 150.37, cy = 149.81, k = 0.5522847498 * r;
  B b(300, 300);
  std::vector<std::array<float, 2>> p{{float(cx + r), float(cy)},     {float(cx + r), float(cy + k)}, {float(cx + k), float(cy + r)},
                                      {float(cx), float(cy + r)},     {float(cx - k), float(cy + r)}, {float(cx - r), float(cy + k)},
                                      {float(cx - r), float(cy)},     {float(cx - r), float(cy - k)}, {float(cx - k), float(cy - r)},
                                      {float(cx), float(cy - r)},     {float(cx + k), float(cy - r)}, {float(cx + r), float(cy - k)},
                                      {float(cx + r), float(cy)}};
  b.draw(b.path({pdl::MoveTo, pdl::CubicTo, pdl::CubicTo, pdl::CubicTo, pdl::CubicTo, pdl::Close}, p), b.solid(255, 255, 255));
  RgbaImage o = render(b.d);
  double sum = 0;
  for (int j = 0; j < o.height; ++j)
    for (int i = 0; i < o.width; ++i) sum += px(o, i, j, 0);
  double bez = 0;
  for (int s = 0; s < 4; ++s) {
    double P[4][2];
    for (int q = 0; q < 4; ++q) {
      P[q][0] = p[size_t(s * 3 + q)][0];
      P[q][1] = p[size_t(s * 3 + q)][1];
    }
    bez += cubic_area(P);
  }
  // Chords lie inside a convex curve: the flattened area is short of the Bezier area by at
  // most about 2/3 * tolerance * perimeter.
  EXPECT_LT(std::fabs(sum - bez) / bez, 2e-5);
  EXPECT_LE(sum, bez);
  int N = 2000;
  std::vector<std::array<float, 2>> q;
  for (int i = 0; i < N; ++i) q.push_back({float(cx + r * std::cos(2 * kPi * i / N)), float(cy + r * std::sin(2 * kPi * i / N))});
  B b2(300, 300);
  b2.draw(b2.poly(q), b2.solid(255, 255, 255));
  RgbaImage o2 = render(b2.d);
  double s2 = 0, shoe = 0;
  for (int j = 0; j < o2.height; ++j)
    for (int i = 0; i < o2.width; ++i) s2 += px(o2, i, j, 0);
  for (int i = 0; i < N; ++i) {
    auto &a = q[size_t(i)], &c = q[size_t((i + 1) % N)];
    shoe += 0.5 * (double(a[0]) * c[1] - double(c[0]) * a[1]);
  }
  EXPECT_LT(std::fabs(s2 - shoe) / shoe, 1e-9);
}

// Abutting shapes partition area exactly (no conflation): rotated rectangles sharing an edge,
// and shapes sharing a cubic boundary given in opposite directions; interior pixels read 1.
TEST(Exact, AbuttingShapesPartition) {
  double ang = 0.3137, c = std::cos(ang), s = std::sin(ang);
  auto R = [&](double u, double v) { return std::array<float, 2>{float(40.21 + u * c - v * s), float(20.67 + u * s + v * c)}; };
  for (int variant = 0; variant < 2; ++variant) {
    B b(160, 160);
    uint32_t w = b.solid(255, 255, 255);
    uint32_t pA, pB, pU;
    if (variant == 0) {
      pA = b.poly({R(0, 0), R(55.3, 0), R(55.3, 90), R(0, 90)});
      pB = b.poly({R(55.3, 0), R(100, 0), R(100, 90), R(55.3, 90)});
      pU = b.poly({R(0, 0), R(100, 0), R(100, 90), R(0, 90)});
    } else {
      auto c0 = R(50, 0), c1 = R(80, 30), c2 = R(20, 60), c3 = R(50, 90);
      pA = b.path({pdl::MoveTo, pdl::LineTo, pdl::CubicTo, pdl::LineTo, pdl::Close}, {R(0, 0), c0, c1, c2, c3, R(0, 90)});
      pB = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::CubicTo, pdl::Close}, {c0, R(100, 0), R(100, 90), c3, c2, c1, c0});
      pU = b.poly({R(0, 0), R(100, 0), R(100, 90), R(0, 90)});
    }
    B bA = b, bB = b, bAB = b, bU = b;
    bA.draw(pA, w);
    bB.draw(pB, w);
    bAB.draw(pA, w);
    bAB.draw(pB, w);
    bU.draw(pU, w);
    RgbaImage oA = render(bA.d), oB = render(bB.d), oAB = render(bAB.d), oU = render(bU.d);
    std::vector<double> wi = winding_integral(dev(bU.d, 0), whole(bU.d));
    double maxsum = 0, maxu = 0, maxint = 0;
    int interior = 0, seam = 0;
    for (int j = 0; j < oA.height; ++j)
      for (int i = 0; i < oA.width; ++i) {
        double a = px(oA, i, j, 0), bb = px(oB, i, j, 0);
        maxsum = std::max(maxsum, std::fabs(px(oAB, i, j, 0) - (a + bb)));
        maxu = std::max(maxu, std::fabs(px(oAB, i, j, 0) - px(oU, i, j, 0)));
        if (std::fabs(wi[size_t(j) * size_t(oA.width) + size_t(i)]) > 1 - 1e-9) {
          interior++;
          maxint = std::max(maxint, 1.0 - px(oAB, i, j, 0));
          if (a > 0 && bb > 0) seam++;
        }
      }
    EXPECT_LT(maxsum, 1e-6) << "variant " << variant;  // A then B is cov(A) + cov(B): no conflation
    // A u B is U up to the float32 rounding of the shared vertices, which moves them off U's edges
    EXPECT_LT(maxu, 2e-5) << "variant " << variant;
    EXPECT_LT(maxint, 1e-6) << "variant " << variant;
    EXPECT_GT(seam, 50) << "variant " << variant;
    EXPECT_GT(interior, 7000) << "variant " << variant;
  }
}

// The band-area method against the signed winding integral on random polygons of either
// orientation, and against closed-form areas with self-intersection, opposite-orientation
// contours and overlapping contours, under both fill rules.
TEST(Exact, BandAreasMatchIndependentAreas) {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> U(0, 1);
  double worst_wi = 0;
  for (int n = 0; n < 40; ++n) {
    B b(80, 80);
    std::vector<std::array<float, 2>> q;
    int m = 3 + n % 9;
    bool cw = n % 2;
    for (int k = 0; k < m; ++k) {
      double t = 2 * kPi * (cw ? m - k : k) / m + U(rng) * 0.5, r = 5 + U(rng) * 30;
      q.push_back({float(40.3 + r * std::cos(t)), float(39.8 + r * std::sin(t))});
    }
    b.draw(b.poly(q), b.solid(255, 255, 255));
    DevicePath D = dev(b.d, 0);
    std::vector<double> wi = winding_integral(D, whole(b.d)), ea = exact_fill_area(D, 0, whole(b.d));
    double tot = 0;
    for (double v : wi) tot += v;
    for (size_t i = 0; i < wi.size(); ++i) worst_wi = std::max(worst_wi, std::fabs(ea[i] - (tot < 0 ? -wi[i] : wi[i])));
  }
  EXPECT_LT(worst_wi, 1e-9);

  B b(120, 120);
  std::vector<std::array<float, 2>> star;
  for (int k = 0; k < 5; ++k) {
    double t = -kPi / 2 + 4 * kPi * k / 5;
    star.push_back({float(60.2 + 50 * std::cos(t)), float(60.7 + 50 * std::sin(t))});
  }
  uint32_t ps = b.poly(star);
  uint32_t pbang = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close, pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close},
                          {{10.3f, 10.1f}, {20.6f, 10.1f}, {20.6f, 70.4f}, {10.3f, 70.4f}, {10.3f, 80.2f}, {10.3f, 90.9f}, {20.6f, 90.9f}, {20.6f, 80.2f}});
  uint32_t pov = b.path({pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close, pdl::MoveTo, pdl::LineTo, pdl::LineTo, pdl::LineTo, pdl::Close},
                        {{30.1f, 30.2f}, {90.4f, 30.2f}, {90.4f, 90.3f}, {30.1f, 90.3f}, {50.5f, 50.6f}, {110.7f, 50.6f}, {110.7f, 110.9f}, {50.5f, 110.9f}});
  double R = 50, rin = R * std::cos(2 * kPi / 5) / std::cos(kPi / 5);
  double pent = 2.5 * rin * rin * std::sin(2 * kPi / 5), star_nz = 5 * R * rin * std::sin(kPi / 5);
  struct T {
    uint32_t path, rule;
    double want;
    const char* name;
  };
  std::vector<T> tests{{ps, 0, star_nz, "pentagram nonzero"},
                       {ps, 1, star_nz - pent, "pentagram even-odd"},
                       {pbang, 0, 10.3 * 60.3 + 10.3 * 10.7, "opposite-orientation contours"},
                       {pov, 0, 60.3 * 60.1 + 60.2 * 60.3 - 39.9 * 39.7, "overlapping contours nonzero"},
                       {pov, 1, 60.3 * 60.1 + 60.2 * 60.3 - 2 * 39.9 * 39.7, "overlapping contours even-odd"}};
  for (auto& t : tests) {
    B bt = b;
    bt.draw(t.path, bt.solid(255, 255, 255), 1, t.rule);
    std::vector<double> ea = exact_fill_area(dev(bt.d, 0), t.rule, whole(bt.d));
    double tot = 0;
    for (double v : ea) tot += v;
    RgbaImage o = render(bt.d);
    double rendered = 0;
    for (int j = 0; j < o.height; ++j)
      for (int i = 0; i < o.width; ++i) rendered += px(o, i, j, 0);
    EXPECT_LT(std::fabs(tot - t.want) / t.want, 2e-6) << t.name;  // float32 vertices against double parameters
    EXPECT_LT(std::fabs(rendered - tot) / tot, 1e-6) << t.name;
  }
}

// Compositing is in sRGB-encoded values: 50% white over black reads 128 (linear light would
// give 188), through a draw opacity, a paint alpha and a layer opacity.
TEST(Exact, HalfWhiteOverBlackReads128) {
  B b(30, 10);
  b.draw(b.rect(0, 0, 10, 10), b.solid(255, 255, 255), 0.5f);
  b.draw(b.rect(10, 0, 20, 10), b.solid(255, 255, 255, 128));
  b.push(0.5f);
  b.draw(b.rect(20, 0, 30, 10), b.solid(255, 255, 255));
  b.pop();
  RgbaImage o = render(b.d);
  for (int x : {5, 15, 25}) EXPECT_NEAR(int(to_code(float(px(o, x, 5, 0)))), 128, 1) << x;
}

// A layer is an isolation group: overlapping translucent draws inside it composite with each
// other first, and the group's opacity applies once.
TEST(Exact, LayerIsAnIsolationGroup) {
  B b(10, 10);
  b.push(0.5f);
  b.draw(b.rect(0, 0, 10, 10), b.solid(255, 0, 0));
  b.draw(b.rect(0, 0, 10, 10), b.solid(0, 0, 255));
  b.pop();
  RgbaImage o = render(b.d);
  EXPECT_NEAR(px(o, 3, 3, 0), 0.0, 1e-7);  // the red under opaque blue is gone inside the group
  EXPECT_NEAR(px(o, 3, 3, 2), 0.5, 1e-7);
  EXPECT_NEAR(px(o, 3, 3, 3), 1.0, 1e-7);
}

TEST(Exact, RefusesUnsupportedFeatures) {
  B g(10, 10);
  g.draw(g.rect(0, 0, 5, 5), g.solid(1, 2, 3));
  g.d.paints[0].kind = pdl::Linear;
  EXPECT_THROW(render(g.d), std::runtime_error);
  B f(10, 10);
  f.push(1.f);
  f.d.nodes[0].filter = pdl::Blur;
  f.pop();
  EXPECT_THROW(render(f.d), std::runtime_error);
  B c(10, 10);
  uint32_t p = c.rect(0, 0, 5, 5);
  c.push(1.f);
  c.d.nodes[0].clip_path = p;
  c.pop();
  EXPECT_THROW(render(c.d), std::runtime_error);
}

TEST(Exact, CropReproducesTheFrame) {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> U(0, 1);
  B b(64, 48, 20);
  for (int n = 0; n < 12; ++n) {
    double x = U(rng) * 50, y = U(rng) * 40;
    b.draw(b.poly({{float(x), float(y)}, {float(x + 20 * U(rng) + 2), float(y + 3 * U(rng))}, {float(x + 5 * U(rng)), float(y + 15 * U(rng) + 2)}}),
           b.solid(uint8_t(U(rng) * 255), uint8_t(U(rng) * 255), uint8_t(U(rng) * 255), uint8_t(60 + U(rng) * 195)));
  }
  RgbaImage full = render(b.d);
  PixelRect cr{13, 7, 41, 30};
  RgbaImage part = render_exact(b.d, 0, 1, {}, cr);
  for (int j = cr.y0; j < cr.y1; ++j)
    for (int i = cr.x0; i < cr.x1; ++i)
      for (int c = 0; c < 4; ++c) ASSERT_EQ(part.at(i - cr.x0, j - cr.y0)[c], full.at(i, j)[c]);
}

// ---- the generated fixtures (ctest provides them in PLD_FIXTURE_DIR) -----------------------

namespace {
std::string fixture(const char* name) {
  const char* dir = std::getenv("PLD_FIXTURE_DIR");
  if (!dir) return {};
  std::string p = std::string(dir) + "/" + name + ".pdl";
  return std::filesystem::exists(p) ? p : std::string{};
}
}  // namespace

// F-axis against its definition: every pixel split into sub-cells by the rectangle edges
// crossing it, each sub-cell composited from the rectangles covering it, weighted by area.
TEST(ExactFixtures, FAxisEqualsSubCellDefinition) {
  std::string path = fixture("F-axis");
  if (path.empty()) GTEST_SKIP() << "PLD_FIXTURE_DIR not set";
  pdl::DisplayList dl = pdl::load(path);
  for (uint32_t f = 0; f < dl.frame_count; ++f) {
    const double s = 1;
    RgbaImage o = render_exact(dl, f, s);
    int W = o.width, H = o.height;
    struct Rc {
      double x0, y0, x1, y1;
      float c[4];
    };
    std::vector<Rc> rects;
    for (const auto& n : dl.nodes) {
      const auto& g = dl.group(f, n.group).m;
      ASSERT_EQ(g.b, 0.f);
      ASSERT_EQ(g.c, 0.f);
      const float* p = &dl.points[size_t(dl.paths[n.path].point_start) * 2];
      double xa = s * (double(g.a) * p[0] + double(g.e)), xb = s * (double(g.a) * p[2] + double(g.e));
      double ya = s * (double(g.d) * p[1] + double(g.f)), yb = s * (double(g.d) * p[5] + double(g.f));
      const uint8_t* q = dl.paints[n.paint].rgba;
      float a = q[3] / 255.f;
      rects.push_back({std::min(xa, xb), std::min(ya, yb), std::max(xa, xb), std::max(ya, yb), {q[0] / 255.f * a, q[1] / 255.f * a, q[2] / 255.f * a, a}});
    }
    std::vector<std::vector<int>> by_row{size_t(H)};
    for (int k = 0; k < int(rects.size()); ++k)
      for (int j = std::max(0, int(std::floor(rects[size_t(k)].y0))); j < std::min(H, int(std::ceil(rects[size_t(k)].y1))); ++j)
        by_row[size_t(j)].push_back(k);
    double worst = 0;
    for (int j = 0; j < H; ++j)
      for (int i = 0; i < W; ++i) {
        std::vector<int> here;
        for (int k : by_row[size_t(j)])
          if (rects[size_t(k)].x0 < i + 1 && rects[size_t(k)].x1 > i) here.push_back(k);
        std::vector<double> xs{double(i), double(i + 1)}, ys{double(j), double(j + 1)};
        for (int k : here) {
          for (double x : {rects[size_t(k)].x0, rects[size_t(k)].x1})
            if (x > i && x < i + 1) xs.push_back(x);
          for (double y : {rects[size_t(k)].y0, rects[size_t(k)].y1})
            if (y > j && y < j + 1) ys.push_back(y);
        }
        std::sort(xs.begin(), xs.end());
        std::sort(ys.begin(), ys.end());
        double acc[4] = {0, 0, 0, 0};
        for (size_t a = 0; a + 1 < xs.size(); ++a)
          for (size_t b = 0; b + 1 < ys.size(); ++b) {
            double area = (xs[a + 1] - xs[a]) * (ys[b + 1] - ys[b]);
            if (area <= 0) continue;
            double mx = 0.5 * (xs[a] + xs[a + 1]), my = 0.5 * (ys[b] + ys[b + 1]);
            double c[4] = {dl.background[0] / 255.0, dl.background[1] / 255.0, dl.background[2] / 255.0, 1.0};
            for (int k : here) {
              const Rc& r = rects[size_t(k)];
              if (mx > r.x0 && mx < r.x1 && my > r.y0 && my < r.y1)
                for (int q = 0; q < 4; ++q) c[q] = r.c[q] + (1.0 - r.c[3]) * c[q];
            }
            for (int q = 0; q < 4; ++q) acc[q] += c[q] * area;
          }
        for (int q = 0; q < 4; ++q) worst = std::max(worst, std::fabs(acc[q] - px(o, i, j, q)));
      }
    EXPECT_LT(worst, 1e-5) << "frame " << f;
  }
}

// The output never depends on the thread count.
TEST(ExactFixtures, ThreadCountDoesNotChangeOutput) {
  std::string path = fixture("F-abut-color");
  if (path.empty()) GTEST_SKIP() << "PLD_FIXTURE_DIR not set";
  pdl::DisplayList dl = pdl::load(path);
  ExactOptions one, many;
  one.threads = 1;
  many.threads = 7;
  PixelRect cr{900, 200, 1300, 600};
  RgbaImage a = render_exact(dl, 2, 1, one, cr), b = render_exact(dl, 2, 1, many, cr);
  EXPECT_EQ(a.px, b.px);
}
