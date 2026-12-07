#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "palladion/curve/stroke.h"
#include "scene.h"

using namespace tier0_test;

namespace {

constexpr Mode kModes[] = {Mode::Hybrid64, Mode::Analytic, Mode::Mask64};

double overlap(double a0, double a1, double b0, double b1) { return std::max(0.0, std::min(a1, b1) - std::max(a0, b0)); }

}  // namespace

TEST(Strips, RectangleCoverageIsItsArea) {
  // Fractional edges: analytic coverage is exact up to its 8-bit quantisation, a 64-sample mask
  // errs at most 1/64 per axis-aligned edge (N-rooks).
  const double x0 = 3.3, y0 = 2.6, x1 = 17.85, y1 = 9.2;
  for (Mode m : kModes) {
    Scene s(24, 12);
    s.add(polygon({{float(x0), float(y0)}, {float(x1), float(y0)}, {float(x1), float(y1)}, {float(x0), float(y1)}}), {1, 1, 1, 1});
    StripBuffer sb;
    Overlay o = render(s.list, m, 8, 2, &sb);
    EXPECT_EQ(sb.stats.gap_violations, 0u);
    double tol = m == Mode::Mask64 ? 2.0 / 64 + 1e-6 : 0.5 / 255 + 1e-6;
    for (int y = 0; y < 12; ++y)
      for (int x = 0; x < 24; ++x) {
        double want = overlap(x, x + 1, x0, x1) * overlap(y, y + 1, y0, y1);
        ASSERT_NEAR(o.rgba[4 * (y * 24 + x) + 3], want, tol) << mode_name(m) << " pixel " << x << "," << y;
      }
  }
}

TEST(Strips, SharedEdgesDoNotBleed) {
  // A fan of triangles around a centre and a mesh, white on a transparent base: in the exact
  // modes every pixel inside the union is fully covered, in the conflating preview it is not.
  Scene s(64, 64);
  const float cx = 31.37f, cy = 30.81f;
  const int n = 37;
  std::vector<Point> rim;
  for (int k = 0; k < n; ++k) {
    double a = 2 * 3.14159265358979 * k / n;
    rim.push_back({float(cx + 26 * std::cos(a)), float(cy + 26 * std::sin(a))});
  }
  for (int k = 0; k < n; ++k) {
    Point a = rim[size_t(k)], b = rim[size_t((k + 1) % n)];
    s.add(k % 2 ? polygon({{cx, cy}, a, b}) : polygon({b, a, {cx, cy}}), {1, 1, 1, 1});  // either direction
  }
  for (Mode m : kModes) {
    Overlay o = render(s.list, m);
    float worst = 0;
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) {
        // pixels well inside the rim polygon
        bool inside = true;
        for (double dy : {0.0, 1.0})
          for (double dx : {0.0, 1.0}) inside &= std::hypot(x + dx - cx, y + dy - cy) < 24;
        if (inside) worst = std::max(worst, 1 - o.rgba[4 * (y * 64 + x) + 3]);
      }
    if (m == Mode::Analytic) EXPECT_GT(worst, 0.05f) << "the preview conflates";
    else EXPECT_EQ(worst, 0.f) << mode_name(m);
  }
}

TEST(Strips, PointCoverageAtThe3DPositionsIsExact) {
  // b_s is a point test at each 3D sample position, in mask and in analytic tiles alike; the
  // entity is the frontmost draw covering position 0.
  Rng rng{17};
  const auto pos = standard_4x();
  for (int iter = 0; iter < 6; ++iter) {
    Scene s(40, 36);
    std::vector<std::vector<Point>> polys;
    for (int k = 0; k < 5; ++k) {
      std::vector<Point> poly;
      Point c{rng.range(5, 35), rng.range(5, 31)};
      int nv = 3 + int(rng.next() * 5);
      for (int v = 0; v < nv; ++v) {
        double a = 2 * 3.14159265358979 * (v + rng.next() * 0.8) / nv, r = rng.range(2, 14);
        poly.push_back({float(c.x + r * std::cos(a)), float(c.y + r * std::sin(a))});
      }
      Path p;
      p.move_to(poly[0]);
      for (size_t v = 1; v < poly.size(); ++v) p.line_to(poly[v]);
      s.add(p.close(), {0.2f * float(k), 0.5f, 1, k == 4 ? 1.f : 0.6f});
      polys.push_back(poly);
    }
    for (Mode m : kModes) {
      Overlay o = render(s.list, m, 16);
      for (int y = 0; y < 36; ++y)
        for (int x = 0; x < 40; ++x) {
          uint32_t want_entity = 0;
          for (int k = 0; k < 4; ++k) {
            double px = x + pos[size_t(k)].x, py = y + pos[size_t(k)].y;
            double b = 0;
            bool ambiguous = false;
            for (size_t d = 0; d < polys.size(); ++d) {
              ambiguous |= boundary_distance(polys[d], px, py) < 1e-4;
              if (winding(polys[d], px, py) != 0) {
                float a = s.list.draws[d].color[3];
                b = a + (1 - a) * b;
                if (k == 0) want_entity = uint32_t(d + 1);
              }
            }
            if (ambiguous) continue;
            ASSERT_FLOAT_EQ(o.alpha_at[4 * (y * 40 + x) + size_t(k)], float(b))
                << mode_name(m) << " pixel " << x << "," << y << " position " << k;
            if (k == 0) ASSERT_EQ(o.entity[size_t(y * 40 + x)], want_entity) << mode_name(m);
          }
        }
    }
  }
}

TEST(Strips, EvenOddAndNonZeroDiffer) {
  // A pentagram: its centre has winding 2.
  std::vector<Point> star;
  for (int k = 0; k < 5; ++k) {
    double a = -3.14159265358979 / 2 + 4 * 3.14159265358979 * k / 5;
    star.push_back({float(20 + 16 * std::cos(a)), float(20 + 16 * std::sin(a))});
  }
  Path p;
  p.move_to(star[0]);
  for (int k = 1; k < 5; ++k) p.line_to(star[size_t(k)]);
  p.close();
  for (Mode m : kModes) {
    Scene nz(40, 40), eo(40, 40);
    nz.add(p, {1, 1, 1, 1}, FillRule::NonZero);
    eo.add(p, {1, 1, 1, 1}, FillRule::EvenOdd);
    size_t centre = 4 * (20 * 40 + 20) + 3;
    EXPECT_EQ(render(nz.list, m).rgba[centre], 1.f) << mode_name(m);
    EXPECT_EQ(render(eo.list, m).rgba[centre], 0.f) << mode_name(m);
  }
}

TEST(Strips, TranslucentDrawsCompositeSourceOver) {
  Scene s(16, 8);
  s.add(polygon({{0, 0}, {16, 0}, {16, 8}, {0, 8}}), {1, 0, 0, 0.5f});
  s.add(polygon({{4, 0}, {12, 0}, {12, 8}, {4, 8}}), {0, 0, 1, 0.5f});
  for (Mode m : kModes) {
    Overlay o = render(s.list, m);
    const float* px = &o.rgba[4 * (3 * 16 + 8)];
    EXPECT_FLOAT_EQ(px[0], 0.25f);  // blue over red: 0.5 + 0.5 * 0.5 alpha, red 0.5 * 0.5
    EXPECT_FLOAT_EQ(px[2], 0.5f);
    EXPECT_FLOAT_EQ(px[3], 0.75f);
    EXPECT_EQ(o.entity[3 * 16 + 8], 2u);
    EXPECT_EQ(o.entity[3 * 16 + 1], 1u);
    EXPECT_FLOAT_EQ(o.alpha_at[4 * (3 * 16 + 8)], 0.75f);
  }
}

TEST(Strips, AStrokedLineCoversItsArea) {
  Path line;
  line.move_to({4.3f, 10.2f}).line_to({52.7f, 30.9f});
  palladion::curve::StrokeStyle st{2.5f, palladion::curve::Cap::Round, palladion::curve::Join::Round, 4};
  Scene s(64, 40);
  s.add(palladion::curve::stroke(line, st, 0.05f), {1, 1, 1, 1});
  double want = std::hypot(52.7 - 4.3, 30.9 - 10.2) * 2.5 + 3.14159265358979 * 1.25 * 1.25;
  for (Mode m : kModes) {
    Overlay o = render(s.list, m);
    double sum = 0;
    for (size_t i = 3; i < o.rgba.size(); i += 4) sum += o.rgba[i];
    EXPECT_NEAR(sum, want, 0.01 * want) << mode_name(m);
  }
}

TEST(Strips, RefusesWhatItCannotDraw) {
  Scene s(8, 8);
  Draw& d = s.add(polygon({{0, 0}, {4, 0}, {4, 4}}), {1, 1, 1, 1});
  ThreadPool pool(1);
  StripBuilder b(pool);
  StripBuffer sb;
  d.color = {0.6f, 0, 0, 0.5f};  // not premultiplied
  EXPECT_THROW(b.build(s.list, {}, sb), std::invalid_argument);
  d.color = {0, 0, 0, 1};
  d.transform.e = NAN;
  EXPECT_THROW(b.build(s.list, {}, sb), std::invalid_argument);
  d.transform.e = 0;
  EXPECT_THROW(b.build(s.list, {Mode::Hybrid64, 12, nullptr}, sb), std::invalid_argument);
  EXPECT_THROW(b.build(s.list, {Mode::Hybrid64, 64, nullptr, 0.2f}, sb), std::invalid_argument);  // FD9's bound
  d.path = nullptr;
  EXPECT_THROW(b.build(s.list, {}, sb), std::invalid_argument);
}

TEST(Strips, ZeroAlphaAndOffscreenDrawsLeaveNoTrace) {
  Scene s(32, 16);
  s.add(polygon({{-50, -50}, {-10, -50}, {-10, -10}}), {1, 1, 1, 1});
  s.add(polygon({{100, 100}, {140, 100}, {140, 140}}), {1, 1, 1, 1});
  s.add(polygon({{0, 0}, {32, 0}, {32, 16}}), {1, 1, 1, 0});
  s.add(polygon({{-1e30f, 3}, {1e30f, 3}, {1e30f, 9}, {-1e30f, 9}}), {1, 1, 1, 1});  // a huge band
  for (Mode m : kModes) {
    StripBuffer sb;
    Overlay o = render(s.list, m, 8, 2, &sb);
    EXPECT_EQ(sb.paints.size(), 3u);
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 32; ++x) EXPECT_EQ(o.rgba[4 * (y * 32 + x) + 3], y >= 3 && y < 9 ? 1.f : 0.f) << x << "," << y;
  }
}
