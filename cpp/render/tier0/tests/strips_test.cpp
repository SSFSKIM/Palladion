#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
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
  // entity is the frontmost draw covering any of them.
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
          bool sure = true;
          for (int k = 0; k < 4; ++k) {
            double px = x + pos[size_t(k)].x, py = y + pos[size_t(k)].y;
            double b = 0;
            bool ambiguous = false;
            for (size_t d = 0; d < polys.size(); ++d) {
              ambiguous |= boundary_distance(polys[d], px, py) < 1e-4;
              if (winding(polys[d], px, py) != 0) {
                float a = s.list.draws[d].color[3];
                b = a + (1 - a) * b;
                want_entity = std::max(want_entity, uint32_t(d + 1));
              }
            }
            sure &= !ambiguous;
            if (ambiguous) continue;
            ASSERT_FLOAT_EQ(o.alpha_at[4 * (y * 40 + x) + size_t(k)], float(b))
                << mode_name(m) << " pixel " << x << "," << y << " position " << k;
          }
          if (sure) ASSERT_EQ(o.entity[size_t(y * 40 + x)], want_entity) << mode_name(m);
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

namespace {

Path rect(double x0, double y0, double x1, double y1, bool reverse = false) {
  Point a{float(x0), float(y0)}, b{float(x1), float(y0)}, c{float(x1), float(y1)}, d{float(x0), float(y1)};
  return reverse ? polygon({a, d, c, b}) : polygon({a, b, c, d});
}

Path merged(std::initializer_list<Path> parts) {  // one path of several contours
  Path p;
  for (const Path& q : parts) {
    const Point* pt = q.points().data();
    for (auto v : q.verbs()) {
      using palladion::curve::Verb;
      if (v == Verb::Move) p.move_to(*pt++);
      else if (v == Verb::Line) p.line_to(*pt++);
      else if (v == Verb::Close) p.close();
    }
  }
  return p;
}

// Exact coverage of disjoint axis-aligned rectangles over the pixel at (x, y).
double union_coverage(const std::vector<std::array<double, 4>>& rs, int x, int y) {
  double c = 0;
  for (const auto& r : rs) c += overlap(x, x + 1, r[0], r[2]) * overlap(y, y + 1, r[1], r[3]);
  return c;
}

// Non-zero coverage of each pixel of a path of lines: exact along x, 256 rows per pixel in y.
std::vector<double> nonzero_coverage(const Path& p, int w, int h) {
  std::vector<palladion::curve::Segment> segs;
  palladion::curve::flatten(p, Affine{}, 1e-4f, segs);
  std::vector<double> cov(size_t(w) * size_t(h), 0);
  std::vector<std::pair<double, int>> xs;
  const int sub = 256;
  for (int y = 0; y < h; ++y)
    for (int k = 0; k < sub; ++k) {
      double yy = y + (k + 0.5) / sub;
      xs.clear();
      for (const auto& g : segs) {
        double a = g.y0, b = g.y1;
        if (a == b || yy < std::min(a, b) || yy >= std::max(a, b)) continue;
        xs.push_back({g.x0 + (yy - a) / (b - a) * (double(g.x1) - g.x0), b > a ? 1 : -1});
      }
      std::sort(xs.begin(), xs.end());
      int wn = 0;
      for (size_t i = 0; i + 1 < xs.size(); ++i) {
        wn += xs[i].second;
        if (!wn) continue;
        for (int x = std::max(0, int(std::floor(xs[i].first))); x < w && x <= int(std::floor(xs[i + 1].first)); ++x)
          cov[size_t(y * w + x)] += overlap(x, x + 1, xs[i].first, xs[i + 1].first) / sub;
      }
    }
  return cov;
}

}  // namespace

TEST(Strips, OverlappingContoursOfOneDrawAreExactInHybrid) {
  // Analytic area applies the fill rule to the integral of the winding, which is wrong where
  // one draw's winding in a pixel takes values other than two adjacent ones; hybrid takes masks
  // there, so it agrees with mask64 within the pattern's error. The preview may conflate.
  struct Case {
    const char* name;
    Path path;
    FillRule rule;
    std::vector<std::array<double, 4>> covered;  // the true fill, as disjoint rectangles
  };
  std::vector<Case> cases;
  cases.push_back({"even-odd, coincident", merged({rect(3.3, 2.6, 17.85, 9.2), rect(3.3, 2.6, 17.85, 9.2)}),
                   FillRule::EvenOdd, {}});
  cases.push_back({"non-zero, same direction, shared edge",
                   merged({rect(3.3, 2.6, 17.85, 9.2), rect(3.3, 4.1, 10.4, 7.5)}), FillRule::NonZero,
                   {{3.3, 2.6, 17.85, 9.2}}});
  cases.push_back({"non-zero, opposite directions, shared edge",
                   merged({rect(3.3, 2.6, 10.5, 9.2), rect(10.5, 2.6, 17.85, 9.2, true)}), FillRule::NonZero,
                   {{3.3, 2.6, 17.85, 9.2}}});
  cases.push_back({"even-odd, nested", merged({rect(3.3, 2.6, 17.85, 9.2), rect(3.3, 4.1, 10.4, 7.5, true)}),
                   FillRule::EvenOdd, {{3.3, 2.6, 17.85, 4.1}, {3.3, 7.5, 17.85, 9.2}, {10.4, 4.1, 17.85, 7.5}}});
  for (const Case& c : cases)
    for (Mode m : {Mode::Hybrid64, Mode::Mask64}) {
      Scene s(24, 12);
      s.add(c.path, {1, 1, 1, 1}, c.rule);
      Overlay o = render(s.list, m, 8, 2);
      for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 24; ++x)
          ASSERT_NEAR(o.rgba[4 * (y * 24 + x) + 3], union_coverage(c.covered, x, y), 2.0 / 64 + 1e-6)
              << c.name << ", " << mode_name(m) << ", pixel " << x << "," << y;
    }
}

TEST(Strips, ASelfOverlappingStrokeIsExactInHybrid) {
  // A stroke that runs out and back over itself winds twice where it overlaps: its edge rows
  // are partly covered, not doubled. And a stroke crossing itself, against mask64.
  Path back;
  back.move_to({4.3f, 10.6f}).line_to({40.7f, 10.6f}).line_to({4.3f, 10.6f});
  palladion::curve::StrokeStyle st{3, palladion::curve::Cap::Butt, palladion::curve::Join::Miter, 4};
  for (Mode m : {Mode::Hybrid64, Mode::Mask64}) {
    Scene s(48, 20);
    s.add(palladion::curve::stroke(back, st, 0.05f), {1, 1, 1, 1});
    Overlay o = render(s.list, m);
    for (int y = 0; y < 20; ++y)
      for (int x = 8; x < 36; ++x)
        ASSERT_NEAR(o.rgba[4 * (y * 48 + x) + 3], overlap(y, y + 1, 9.1, 12.1), 2.0 / 64 + 1e-6)
            << mode_name(m) << " pixel " << x << "," << y;
  }
  Path cross;
  cross.move_to({3.3f, 4.1f}).line_to({40.6f, 30.2f}).line_to({40.2f, 3.7f}).line_to({3.6f, 30.9f});
  palladion::curve::StrokeStyle wide{4.5f, palladion::curve::Cap::Round, palladion::curve::Join::Round, 4};
  Scene s(48, 36);
  s.add(palladion::curve::stroke(cross, wide, 0.05f), {1, 1, 1, 1});
  std::vector<double> want = nonzero_coverage(s.paths.back(), 48, 36);
  Overlay h = render(s.list, Mode::Hybrid64), k = render(s.list, Mode::Mask64);
  double worst_mask = 0, worst_hybrid = 0;
  for (size_t i = 0; i < want.size(); ++i) {
    worst_mask = std::max(worst_mask, std::fabs(k.rgba[4 * i + 3] - want[i]));
    worst_hybrid = std::max(worst_hybrid, std::fabs(h.rgba[4 * i + 3] - want[i]));
  }
  // Analytic tiles are exact up to 8 bits; mask tiles err as mask64 does.
  EXPECT_LE(worst_hybrid, std::max(worst_mask, 0.5 / 255) + 1e-3);
  EXPECT_LT(worst_mask, 0.1);
}

TEST(Strips, WindingBeyondFifteenStaysCovered) {
  // Sixteen copies of one rectangle in one non-zero draw wind 16 times: 4-bit counters would
  // wrap to 0. Every mode covers the interior, at every 3D position, and names the draw.
  std::vector<Path> copies(16, rect(3.3, 2.6, 17.85, 9.2));
  Path p;
  for (const Path& q : copies) p = merged({p, q});
  for (Mode m : kModes) {
    Scene s(24, 12);
    s.add(p, {1, 1, 1, 1});
    Overlay o = render(s.list, m, 8, 2);
    for (int y = 0; y < 12; ++y)
      for (int x = 0; x < 24; ++x) {
        double want = overlap(x, x + 1, 3.3, 17.85) * overlap(y, y + 1, 2.6, 9.2);
        size_t px = size_t(y * 24 + x);
        if (want == 1) {
          ASSERT_EQ(o.rgba[4 * px + 3], 1.f) << mode_name(m) << " pixel " << x << "," << y;
          ASSERT_EQ(o.alpha_at[4 * px], 1.f) << mode_name(m);
          ASSERT_EQ(o.entity[px], 1u) << mode_name(m);
        } else if (m != Mode::Analytic) {
          ASSERT_NEAR(o.rgba[4 * px + 3], want, 2.0 / 64 + 1e-6) << mode_name(m) << " pixel " << x << "," << y;
        }
      }
  }
}

namespace {

// A plot next to a pole: samples about 1e9 frame units out reach Tier 0 unclipped. Against the
// same path clipped (in double) to a band just past the frame: every coverage within `tol`, and a
// segment count bounded by a constant whatever the extent (a line is one segment; a curve's pieces
// outside the view become chords, and each piece crossing it at most kMaxCurveSteps). `tol` is 0
// for near-vertical lines (the in-frame edges are the same floats) and the flattening's error for
// a curve.
void expect_as_clipped(const Path& far, const Path& clipped, float tol, const char* what) {
  Scene a(64, 48), b(64, 48);
  a.add(Path(far), {1, 0.5f, 0.25f, 0.8f});
  b.add(Path(clipped), {1, 0.5f, 0.25f, 0.8f});
  for (Mode m : kModes) {
    StripBuffer sa, sb;
    auto t0 = std::chrono::steady_clock::now();
    Overlay oa = render(a.list, m, 8, 2, &sa);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    Overlay ob = render(b.list, m, 8, 2, &sb);
    float worst = 0;
    for (size_t i = 0; i < oa.rgba.size(); ++i) {
      ASSERT_TRUE(std::isfinite(oa.rgba[i])) << what;
      worst = std::max({worst, std::abs(oa.rgba[i] - ob.rgba[i]), std::abs(oa.alpha_at[i] - ob.alpha_at[i])});
    }
    EXPECT_LE(worst, tol) << what << " " << mode_name(m);
    EXPECT_LE(sa.stats.segments, uint64_t(4 * palladion::curve::kMaxCurveSteps)) << what << " " << mode_name(m);
    EXPECT_EQ(sa.stats.gap_violations, 0u) << what;
    EXPECT_LT(ms, 1000.0) << what << " " << mode_name(m);  // loose: sanitizer builds run this too
  }
}

Point on_edge(Point a, Point b, double y) {  // the edge a-b at height y, in double
  double t = (y - double(a.y)) / (double(b.y) - double(a.y));
  return {float(double(a.x) + t * (double(b.x) - double(a.x))), float(y)};
}

}  // namespace

TEST(Strips, APathReachingAPoleIsCoveredAsIfClippedAndCostsWhatIsOnScreen) {
  for (float far : {1e9f, -1e9f, 1e37f}) {
    // A wedge from inside the frame out to the pole: its legs cross the frame nearly vertically.
    Point a{20.25f, far > 0 ? 10.5f : 37.5f}, p{20.75f, far}, q{41.3f, far}, c{40.5f, a.y};
    const double cut = far > 0 ? 60.0 : -12.0;
    expect_as_clipped(polygon({a, p, q, c}), polygon({a, on_edge(a, p, cut), on_edge(c, q, cut), c}), 0.f, "line");
    // A cubic from inside out to the pole and back: within the frame its two ends are vertical
    // lines (x = 20.25 and x = 60.5) to far below a pixel's worth of the flattening tolerance.
    Path curve;
    curve.move_to(a).cubic_to({20.25f, far}, {60.5f, far}, {60.5f, a.y}).close();
    expect_as_clipped(curve, polygon({a, {20.25f, float(cut)}, {60.5f, float(cut)}, {60.5f, a.y}}), 1.f / 255.f, "cubic");
  }
}

TEST(Strips, APathWhollyOutsideTheFrameNearAPoleLeavesNoTraceAndNoWork) {
  Scene s(64, 48);
  s.add(polygon({{-1e9f, -5}, {1e9f, -5}, {3, -1e9f}}), {1, 1, 1, 1});  // above the frame
  Path curve;  // left of the frame, out to the pole and back
  curve.move_to({-3, 10}).cubic_to({-1e9f, 1e9f}, {-1e9f, -1e9f}, {-3, 30}).close();
  s.add(std::move(curve), {1, 1, 1, 1});
  for (Mode m : kModes) {
    StripBuffer sb;
    auto t0 = std::chrono::steady_clock::now();
    Overlay o = render(s.list, m, 8, 2, &sb);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    EXPECT_TRUE(sb.commands.empty()) << mode_name(m);
    EXPECT_LE(sb.stats.segments, 64u) << mode_name(m);
    EXPECT_TRUE(std::all_of(o.rgba.begin(), o.rgba.end(), [](float v) { return v == 0.f; })) << mode_name(m);
    EXPECT_LT(ms, 1000.0) << mode_name(m);
  }
}

TEST(Strips, ASegmentFromInsideTheFrameToAFarPointKeepsItsInFramePosition) {
  // At 45 degrees, so its in-frame position depends on every bit of the far endpoint's offset.
  for (float far : {1e9f, 1e30f}) {
    Point a{20.5f, 40.5f}, p{20.5f + far, 40.5f - far}, c{60.25f, 40.5f};
    expect_as_clipped(polygon({a, p, c}), polygon({a, on_edge(a, p, -12.0), on_edge(c, p, -12.0), c}), 1e-5f, "diagonal");
  }
}

namespace {

// `poly` clipped to [x0, x1] x [y0, y1] in double (Sutherland-Hodgman), then made a path.
Path clip_polygon(std::vector<std::array<double, 2>> poly, double x0, double y0, double x1, double y1) {
  for (int side = 0; side < 4; ++side) {
    auto in = [&](const std::array<double, 2>& p) {
      return side == 0 ? p[0] >= x0 : side == 1 ? p[0] <= x1 : side == 2 ? p[1] >= y0 : p[1] <= y1;
    };
    auto cross = [&](const std::array<double, 2>& a, const std::array<double, 2>& b) {
      const int k = side < 2 ? 0 : 1;
      const double v = side == 0 ? x0 : side == 1 ? x1 : side == 2 ? y0 : y1;
      const double t = (v - a[size_t(k)]) / (b[size_t(k)] - a[size_t(k)]);
      return std::array<double, 2>{a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])};
    };
    std::vector<std::array<double, 2>> out;
    for (size_t i = 0; i < poly.size(); ++i) {
      const auto &a = poly[i], &b = poly[(i + 1) % poly.size()];
      if (in(a)) out.push_back(a);
      if (in(a) != in(b)) out.push_back(cross(a, b));
    }
    poly = out;
  }
  Path p;
  for (size_t i = 0; i < poly.size(); ++i) {
    Point q{float(poly[i][0]), float(poly[i][1])};
    if (i == 0) p.move_to(q);
    else p.line_to(q);
  }
  return p.close();
}

}  // namespace

TEST(Strips, ATriangleWithEveryVertexFarAwayIsCoveredAsIfClipped) {
  // Its x = y edge is exact in floats; only its evaluation could lose it. Double carries it to
  // about 1e13 px out (strips.cpp, make_pieces).
  for (double far : {1e9, 1e12}) {
    std::vector<std::array<double, 2>> tri = {{-far, -far}, {far, far}, {far, -far}};
    Path whole = polygon({{float(-far), float(-far)}, {float(far), float(far)}, {float(far), float(-far)}});
    expect_as_clipped(whole, clip_polygon(tri, -4, -4, 68, 52), 1e-5f, "far triangle");
  }
}

TEST(Strips, AFarEdgeTwoDrawsShareCoversEverySampleOnce) {
  // Two triangles on either side of the far x = y edge, drawn in opposite directions along it, each
  // at alpha 0.5: a sample covered twice would read 0.75 and one missed 0, so every pixel of the
  // exact modes must read exactly 0.5.
  for (float far : {1e9f, 1e30f}) {
    Scene s(64, 48);
    s.add(polygon({{-far, -far}, {far, far}, {far, -far}}), {1, 1, 1, 0.5f});
    s.add(polygon({{far, far}, {-far, -far}, {-far, far}}), {1, 1, 1, 0.5f});
    for (Mode m : {Mode::Hybrid64, Mode::Mask64}) {
      Overlay o = render(s.list, m, 8);
      int wrong = 0;
      for (size_t i = 0; i < size_t(64) * 48; ++i) wrong += o.rgba[4 * i + 3] != 0.5f || o.alpha_at[4 * i] != 0.5f;
      EXPECT_EQ(wrong, 0) << far << " " << mode_name(m);
    }
  }
}

TEST(Strips, ANearlyHorizontalEdgeToAFarPointKeepsEveryPointTest) {
  // From an on-screen vertex to 1e9 px out across an eighth of a pixel: at the vertex's own height
  // the triangle is that vertex alone, so the 3D samples of row 20 right of it are outside. Every
  // 3D sample of every pixel against the point test in double (nonzero; an edge counts for the
  // samples strictly right of it within its half-open span [top y, bottom y)), as b_s and entity.
  auto mirror = [](Point p) { return Point{64 - p.x, p.y}; };
  const Point a{20.5f, 20.125f}, b{1e9f, 20.25f}, c{20.5f, 21.5f};
  const std::vector<std::pair<const char*, std::vector<Point>>> variants = {
      {"triangle", {a, b, c}}, {"mirrored", {mirror(a), mirror(b), mirror(c)}}, {"reversed", {a, c, b}}};
  for (const auto& [name, v] : variants) {
    Scene s(64, 48);
    s.add(polygon({v[0], v[1], v[2]}), {1, 1, 1, 1});
    auto covered = [&](double x, double y) {
      int w = 0;
      for (size_t i = 0; i < 3; ++i) {
        Point p = v[i], q = v[(i + 1) % 3];
        if (p.y == q.y) continue;
        const bool down = q.y > p.y;
        const Point t = down ? p : q, d = down ? q : p;
        if (!(y >= t.y && y < d.y)) continue;
        const bool from_top = y <= 0.5 * (double(t.y) + double(d.y));
        const Point o = from_top ? t : d;
        const double xe = double(o.x) + (y - double(o.y)) * ((double(d.x) - double(t.x)) / (double(d.y) - double(t.y)));
        if (xe < x) w += down ? 1 : -1;
      }
      return w != 0;
    };
    for (Mode m : kModes) {
      Overlay o = render(s.list, m, 8);
      int wrong = 0;
      for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x) {
          const size_t i = size_t(y) * 64 + size_t(x);
          bool any = false;
          for (int k = 0; k < 4; ++k) {
            const SamplePosition sp = standard_4x()[size_t(k)];
            const bool in = covered(x + double(sp.x), y + double(sp.y));
            wrong += o.alpha_at[4 * i + size_t(k)] != (in ? 1.f : 0.f);
            any |= in;
          }
          wrong += o.entity[i] != (any ? 1u : 0u);
        }
      EXPECT_EQ(wrong, 0) << name << " " << mode_name(m);
    }
  }
}
