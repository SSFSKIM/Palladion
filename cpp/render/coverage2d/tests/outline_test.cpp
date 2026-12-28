#include "palladion/render/coverage2d/outline.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <random>
#include <thread>
#include <tuple>

#include "../src/cpu_flat.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/stroke_sides.h"
#include "stroke_lists.h"

namespace palladion::render::coverage2d {
namespace {
using namespace scene;

// Curves, an open end and a closed one, away from the origin.
std::shared_ptr<const Path32> wave(float size = 1) {
  std::vector<Vec2> p = {{-1, 0}, {-.5f, 1.5f}, {.25f, -1.25f}, {1, .5f}, {1.5f, 1}, {2, .25f}, {.5f, .5f},
                         {.75f, .5f}, {.75f, .8f}, {.5f, .5f}};
  for (auto& q : p) q = {q[0] * size, q[1] * size};
  return make_path32({0, 3, 2, 0, 1, 1, 1}, std::move(p));
}

Draw2 in_view(double x = 0, double y = 0) {
  Draw2 d;
  d.geometry = GeometryRef::generated(wave());
  d.place = Place::InView;
  d.placement = {.9, .3, -.3, .9, x, y};
  d.stroke = Stroke{0, schema::LineJoin::Miter, schema::LineCap::Round, 4};
  d.width_in_view = .05;
  d.color = {.2f, .4f, .8f, 1};
  d.opacity = 1;
  return d;
}

OverlayHeader camera(double k, double angle = 0, double x = 0, double y = 0) {
  const double c = k * std::cos(angle), s = k * std::sin(angle);
  return {{c, s, -s, c, x, y}, k};
}

StrokePlan plan(const Draw2& d, std::optional<OverlayHeader> h, float px = 135) {
  StrokePlan out;
  plan_stroke(d, h, *d.geometry.path, px, 1920, 1080, .05f, out);
  return out;
}

bool same(const Path32& a, const Path32& b) { return a.verbs == b.verbs && a.points == b.points; }
bool same(const Outline& a, const Outline& b) {
  const auto side = [](const auto& x, const auto& y) { return x.end == y.end && x.curve == y.curve && x.back == y.back; };
  const auto curve = [](const auto& x, const auto& y) { return x.p == y.p && x.chords == y.chords && x.rest == y.rest; };
  return same(a.path, b.path) && a.half == b.half && std::ranges::equal(a.sides, b.sides, side) && std::ranges::equal(a.curves, b.curves, curve);
}

TEST(StrokeOutline, CameraStepIsTheNextPowerOfRootTwo) {
  const double root = std::numbers::sqrt2;
  for (int e : {-40, -3, -1, 0, 1, 7, 40}) {
    const double one = std::ldexp(1., e);
    for (double at : {one, one * root}) {
      SCOPED_TRACE(at);
      EXPECT_EQ(camera_step(at), at);
      EXPECT_EQ(camera_step(at * (1 - 1e-5)), at);          // just below
      EXPECT_EQ(camera_step(std::nextafter(at, 0)), at);
      EXPECT_NEAR(camera_step(std::nextafter(at, 1e99)), at * root, at * 1e-15);  // just above
    }
  }
  for (double k = 1e-3; k < 1e3; k *= 1.0137) {
    EXPECT_GE(camera_step(k), k);
    EXPECT_LT(camera_step(k), k * root);
  }
}

TEST(StrokeOutline, MovingADrawOrTheCameraKeepsTheKey) {
  const auto at = plan(in_view(), camera(1));
  auto same_key = [&](const StrokePlan& p) { return p.key == at.key && p.key.hash() == at.key.hash(); };
  EXPECT_TRUE(same_key(plan(in_view(3, -1.7), camera(1))));
  EXPECT_TRUE(same_key(plan(in_view(3, -1.7), camera(1, 0, -.2, 4))));
  EXPECT_TRUE(same_key(plan(in_view(), camera(1, .7))));
  EXPECT_TRUE(same_key(plan(in_view(), camera(.8))));  // sqrt 1/2 < k <= 1
  const auto zoom = plan(in_view(), camera(1.01));
  EXPECT_FALSE(zoom.key == at.key);
  EXPECT_EQ(zoom.key.shape.linear, at.key.shape.linear);
  EXPECT_EQ(zoom.key.shape.width, at.key.shape.width);
  EXPECT_EQ(zoom.key.shape.tolerance, float(double(.05f) / std::numbers::sqrt2));
  EXPECT_EQ(zoom.key.shape.closing, float(1 / (256 * std::numbers::sqrt2)));
  for (double k : {1.1, 1.3, 1.414}) EXPECT_TRUE(plan(in_view(1), camera(k, k)).key == zoom.key) << k;
  EXPECT_FALSE(plan(in_view(), camera(1.42)).key == zoom.key);
  // An own turn or scale is the object's, not the camera's.
  auto turned = in_view();
  turned.placement = {.3, .9, -.9, .3, 0, 0};
  EXPECT_FALSE(same_key(plan(turned, camera(1))));
  EXPECT_FALSE(same_key(plan(in_view(), camera(1), 270)));  // another output size
}

TEST(StrokeOutline, EveryInputIsInTheKey) {
  const auto base = in_view();
  const auto key = plan(base, camera(1)).key;
  auto differs = [&](auto change) {
    auto d = base;
    change(d);
    return !(plan(d, camera(1)).key == key);
  };
  EXPECT_FALSE(differs([](Draw2& d) { d.color[0] = 0, d.opacity = .5f, d.entity = 9; }));
  EXPECT_TRUE(differs([](Draw2& d) { d.width_in_view *= 1.001; }));
  EXPECT_TRUE(differs([](Draw2& d) { d.stroke->join = schema::LineJoin::Bevel; }));
  EXPECT_TRUE(differs([](Draw2& d) { d.stroke->cap = schema::LineCap::Butt; }));
  EXPECT_TRUE(differs([](Draw2& d) { d.stroke->miter_limit = 5; }));
  EXPECT_TRUE(differs([](Draw2& d) { d.geometry = GeometryRef::generated(wave(1.5f)); }));
  EXPECT_TRUE(differs([](Draw2& d) { d.geometry.kind = GeometryRef::Kind::Resource; }));
  for (int k : {0, 1, 2, 3}) EXPECT_TRUE(differs([&](Draw2& d) { d.placement[k] += .001; })) << k;
}

TEST(StrokeOutline, OtherCamerasStayInTheOutline) {
  auto shear = camera(1.5), squash = camera(1.5), mirror = camera(1.5), thin = camera(1.5);
  shear.transform[2] += 1e-4;
  squash.transform[3] *= 1 + 1e-4;
  mirror.transform[3] *= -1;
  thin.stroke_scale = 1;
  for (const auto& h : {shear, squash, mirror, thin}) {
    const auto p = plan(in_view(), h);
    EXPECT_EQ(p.to_px, (LastMap{1, 0, 0, 1, {}, p.to_px.at}));
    EXPECT_EQ(p.key.shape.tolerance, .05f);
    EXPECT_EQ(p.key.shape.width, float(h.stroke_scale * .05) * 135);
  }
  // A product's rounding is not another camera.
  auto noisy = camera(1.5, .4);
  noisy.transform[0] *= 1 + 0x1p-40;
  noisy.transform[3] *= 1 - 0x1p-41;
  EXPECT_TRUE(plan(in_view(), noisy).key == plan(in_view(), camera(1.5)).key);
}

// How far a point of `a` can be from `b`, both drawn in lines; every eighth of a line of `a` is looked at.
double apart(const std::vector<std::vector<curve::Point>>& a, const std::vector<std::vector<curve::Point>>& b) {
  double most = 0;
  for (const auto& c : a) for (size_t i = 0; i < c.size(); ++i) for (int k = 0; k < 8; ++k) {
    const auto p = c[i], q = c[(i + 1) % c.size()];
    const double x = p.x + k / 8. * (q.x - p.x), y = p.y + k / 8. * (q.y - p.y);
    double best = 1e30;
    for (const auto& d : b) for (size_t j = 0; j < d.size(); ++j) {
      const auto u = d[j], v = d[(j + 1) % d.size()];
      const double dx = v.x - u.x, dy = v.y - u.y, l = dx * dx + dy * dy;
      const double h = l > 0 ? std::clamp(((x - u.x) * dx + (y - u.y) * dy) / l, 0., 1.) : 0;
      best = std::min(best, std::hypot(u.x + h * dx - x, u.y + h * dy - y));
    }
    most = std::max(most, best);
  }
  return most;
}
std::vector<std::vector<curve::Point>> contours(const curve::Path& p) {
  std::vector<curve::Segment> segments;
  std::vector<std::vector<curve::Point>> out;
  curve::flatten(p, {}, 1e-3f, segments);
  for (const auto& s : segments) {
    if (out.empty() || !(out.back().back() == curve::Point{s.x0, s.y0})) out.push_back({{s.x0, s.y0}});
    out.back().push_back({s.x1, s.y1});
  }
  return out;
}

// A kept outline under its camera is the outline that the stroker makes in the output's own pixels, where the closing
// distance has no say: the two lie within what each may miss of the true one.
TEST(StrokeOutline, ThePairIsTheOutlineMadeInPixels) {
  struct Case {
    const char* name;
    OverlayHeader camera;
    float tolerance;  // the stroker's, at which the two flatten alike
  };
  for (const Case& c : {Case{"still", camera(1, 0, .1, .2), .05f}, Case{"turned", camera(1, 1.1, .1, .2), .05f},
                        Case{"zoomed", camera(2, .3, -.4, .2), .05f},
                        Case{"between steps", camera(1.7, .3, -.4, .2), .05f * .85f},
                        Case{"sheared", {{1.3, .1, .4, .9, .3, .2}, 1.2}, .05f}}) {
    SCOPED_TRACE(c.name);
    const auto d = in_view(.5, -.3);
    const auto p = plan(d, c.camera);
    const auto ours = build_outline(p.key, *d.geometry.path);
    const auto t = composed_transform(d, c.camera);
    const auto u = scene_units_map(d);
    const curve::Affine to_px = curve::Affine{135, 0, 0, -135, 960, 540} * curve::Affine{t[0], t[1], t[2], t[3], t[4], t[5]};
    const auto local = testing::curve_path(*d.geometry.path);
    std::vector<curve::Point> device;
    for (auto q : local.points()) device.push_back(to_px.apply(q));
    const auto made = curve::stroke_draw(local, {u[0], u[1], u[2], u[3], u[4], u[5]}, curve::Path::from(local.verbs(), device),
                                          {composed_width(d, c.camera) * 135, curve::Cap::Round, curve::Join::Miter, 4}, c.tolerance);
    EXPECT_LT(ours.points.size(), made.points().size() / 2);
    std::vector<curve::Point> placed;
    for (auto q : ours.points) placed.push_back(p.to_px.apply({q[0], q[1]}));
    std::vector<curve::Verb> verbs;
    for (auto v : ours.verbs) verbs.push_back(curve::Verb(v));
    const auto a = contours(curve::Path::from(verbs, placed)), b = contours(made);
    EXPECT_EQ(a.size(), b.size());
    EXPECT_LT(apart(a, b), .04);
    EXPECT_LT(apart(b, a), .04);
    const auto sides = contours(testing::cut_sides(build_sides(p.key, *d.geometry.path), p.to_px));
    EXPECT_EQ(sides.size(), b.size());
    EXPECT_LT(apart(sides, b), .055);  // `made` is as coarse as they are
    EXPECT_LT(apart(b, sides), .055);
  }
}

// The stroke of a path that lies in px already.
OutlineKey in_px(const Path32& path, float width, curve::Cap cap = curve::Cap::Butt, curve::Join join = curve::Join::Miter) {
  OutlineKey key;
  key.shape = {{1, 0, 0, 1}, width, 4, .05f, 0, uint32_t(join), uint32_t(cap)};
  key.closed.assign(path.verbs.size() / 32 + 1, 0u);
  return key;
}

// Where the edges that are drawn lie, against the curve they stand for: as px of the output, so that a full contrast's step
// of a hundredth is 2.5 codes of 255. An edge that is off to one side everywhere, as chords between points of a curve are,
// is seen in a picture averaged over many pixels as one that wavers is not, so the mean has a bar of its own.
struct Off {
  double sum = 0, square = 0, worst = 0, length = 0;
  void add(double off, double by) { sum += off * by, square += off * off * by, worst = std::max(worst, std::fabs(off)), length += by; }
  double mean() const { return std::fabs(sum / length); }
  double rms() const { return std::sqrt(square / length); }
};
using Drawn = std::vector<curve::Segment>;
Drawn drawn(const auto& outline) {
  Drawn out;
  std::vector<curve::Point> buf;
  cpu::fl::flatten(outline, {}, .05f, out, {-1e6f, -1e6f, 1e6f, 1e6f}, buf);
  return out;
}
// `off`: of a point, how far it lies outside; nullopt where the curve says nothing of it.
template <class F>
Off edges(const Drawn& segments, F&& off) {
  Off all;
  for (const auto& s : segments)
    for (int k = 0; k < 8; ++k) {
      const double t = (k + .5) / 8, x = s.x0 + t * (double(s.x1) - s.x0), y = s.y0 + t * (double(s.y1) - s.y0);
      if (const auto d = off(x, y)) all.add(*d, std::hypot(double(s.x1) - s.x0, double(s.y1) - s.y0) / 8);
    }
  return all;
}

TEST(DrawnEdges, AFillsChordsTakeTheAreaOfItsCurves) {
  for (double r : {6., 40., 400., 3000.}) {
    SCOPED_TRACE(r);
    // Quadratics that touch the circle at both ends of each sixteenth, so near it that they count as it.
    std::vector<uint8_t> verbs{0};
    std::vector<Vec2> points{{float(r), 0}};
    for (int k = 0; k < 16; ++k) {
      const double a = 2 * std::numbers::pi * (k + .5) / 16, b = 2 * std::numbers::pi * (k + 1) / 16, out = r / std::cos(std::numbers::pi / 16);
      verbs.push_back(2);
      points.push_back({float(out * std::cos(a)), float(out * std::sin(a))}), points.push_back({float(r * std::cos(b)), float(r * std::sin(b))});
    }
    verbs.push_back(4);
    const auto segments = drawn(*make_path32(std::move(verbs), std::vector(points)));
    double chords = 0, curves = 0, length = 0;
    for (const auto& s : segments) chords += .5 * (double(s.x0) * s.y1 - double(s.x1) * s.y0), length += std::hypot(s.x1 - s.x0, s.y1 - s.y0);
    const auto cross = [](Vec2 a, Vec2 b) { return double(a[0]) * b[1] - double(a[1]) * b[0]; };
    for (size_t k = 0; k + 2 < points.size(); k += 2)
      curves += (2 * cross(points[k], points[k + 1]) + 2 * cross(points[k + 1], points[k + 2]) + cross(points[k], points[k + 2])) / 6;
    std::printf("fill r %.0f: %zu chords, mean %.5f px\n", r, segments.size(), (chords - curves) / length);
    EXPECT_LT(std::fabs(chords - curves) / length, .008);  // two or three chords a curve keep a rest
  }
}

TEST(DrawnEdges, AStrokesLieWhereItsPathSaysThem) {
  const std::array<std::array<double, 2>, 4> c{{{0, 0}, {70, -90}, {110, 90}, {200, 10}}};
  for (double size : {.5, 2., 8.})
    for (double width : {2., 6., 14.}) {
      SCOPED_TRACE(::testing::Message() << size << " " << width);
      curve::Path path;
      const auto at = [&](int k) { return curve::Point{float(size * c[size_t(k)][0]), float(size * c[size_t(k)][1])}; };
      path.move_to(at(0));
      path.cubic_to(at(1), at(2), at(3));
      constexpr int kDense = 20000;
      std::vector<std::array<double, 2>> dense(kDense + 1);
      for (int k = 0; k <= kDense; ++k) {
        const double t = double(k) / kDense, u = 1 - t, w[4] = {u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t};
        for (size_t i = 0; i < 2; ++i) dense[size_t(k)][i] = w[0] * at(0).x * (i == 0) + w[0] * at(0).y * (i == 1);
        for (int j = 1; j < 4; ++j) dense[size_t(k)][0] += w[j] * at(j).x, dense[size_t(k)][1] += w[j] * at(j).y;
      }
      // How far a point lies outside the stroke on the left of the path, or on its right.
      const auto side = [&](bool left) {
        return [&, left](double x, double y) -> std::optional<double> {
          int near = 0;
          double least = 1e300;
          for (int step = 64, from = 0, to = kDense;; step /= 8) {
            for (int k = std::max(from, 0); k <= std::min(to, kDense); k += step) {
              const double d = std::hypot(x - dense[size_t(k)][0], y - dense[size_t(k)][1]);
              if (d < least) least = d, near = k;
            }
            if (step == 1) break;
            from = near - step, to = near + step;
          }
          if (near < 2 || near > kDense - 2) return std::nullopt;  // an end
          const auto &a = dense[size_t(near) - 1], &b = dense[size_t(near) + 1];
          const double lx = b[0] - a[0], ly = b[1] - a[1], l = std::hypot(lx, ly), across = (lx * (y - a[1]) - ly * (x - a[0])) / l;
          if ((across > 0) != left) return std::nullopt;
          return std::fabs(across) - .5 * width;
        };
      };
      const auto told = [&](const Drawn& segments, const char* what, bool left) {
        const Off off = edges(segments, side(left));
        std::printf("size %g width %g %s %s: %zu segments, mean %.4f rms %.4f worst %.4f px\n", size, width, what, left ? "left" : "right",
                    segments.size(), off.mean(), off.rms(), off.worst);
        return off;
      };
      const auto of = [&](bool curves, bool left) {
        const auto outline = curve::stroke_outline(path, std::array{0u}, 0, {float(width), curve::Cap::Butt, curve::Join::Miter, 4}, .05f, curves);
        std::vector<uint8_t> verbs;
        std::vector<Vec2> points;
        for (auto v : outline.verbs()) verbs.push_back(uint8_t(v));
        for (auto q : outline.points()) points.push_back({q.x, q.y});
        return told(drawn(*make_path32(std::move(verbs), std::move(points))), curves ? "curves" : "lines", left);
      };
      const auto sides = [&](bool left) {  // as the executors draw it, cut from its curve
        std::vector<Vec2> points;
        for (auto q : path.points()) points.push_back({q.x, q.y});
        const auto drawing = make_path32({0, 3}, std::move(points));
        const auto outline = build_sides(in_px(*drawing, float(width)), *drawing);
        EXPECT_FALSE(outline.sides.empty());
        return told(drawn(outline), "sides", left);
      };
      for (bool left : {false, true}) {
        of(false, left);  // for the eye: lines alone, as finely as they stand in for curves
        for (const Off& now : {of(true, left), sides(left)}) {
          EXPECT_LT(now.mean(), .0005);  // chords between points of the curve: .02 and more
          EXPECT_LT(now.rms(), .014);
          EXPECT_LT(now.worst, .042);
        }
      }
    }
}

// What an outline covers. Of two that differ by a tolerance the edges within are others, and where a stroke crosses itself at
// a small angle the tips lie far apart, so they are compared by what is covered this far from the rim of the finer one.
struct Covered {
  explicit Covered(const std::vector<std::vector<curve::Point>>& c) {
    for (const auto& p : c)
      for (size_t i = 0; i < p.size(); ++i) edges.push_back({p[i].x, p[i].y, p[(i + 1) % p.size()].x, p[(i + 1) % p.size()].y});
  }
  bool operator()(double x, double y) const {
    int winding = 0;
    for (const auto& e : edges)
      if ((e.y0 <= y) != (e.y1 <= y) && e.x0 + (y - e.y0) * (double(e.x1) - e.x0) / (double(e.y1) - e.y0) < x) winding += e.y0 < e.y1 ? 1 : -1;
    return winding != 0;
  }
  // The points `far` from the rim, and no nearer to any of it.
  std::vector<std::array<double, 2>> beside(double far) const {
    Drawn rim;
    std::vector<std::array<double, 2>> out;
    for (int pass : {0, 1})
      for (const auto& e : pass ? Drawn(rim) : edges) {
        const double dx = double(e.x1) - e.x0, dy = double(e.y1) - e.y0, l = std::hypot(dx, dy), x = e.x0 + .5 * dx, y = e.y0 + .5 * dy;
        if (l < 1e-3) continue;
        const double nx = -dy / l, ny = dx / l;
        if (!pass && (*this)(x + 2e-3 * nx, y + 2e-3 * ny) != (*this)(x - 2e-3 * nx, y - 2e-3 * ny)) rim.push_back(e);
        if (!pass) continue;
        for (double side : {far, -far}) {
          const double px = x + side * nx, py = y + side * ny;
          if (std::ranges::all_of(rim, [&](const auto& u) {
                const double ux = double(u.x1) - u.x0, uy = double(u.y1) - u.y0, ll = ux * ux + uy * uy;
                const double h = ll > 0 ? std::clamp(((px - u.x0) * ux + (py - u.y0) * uy) / ll, 0., 1.) : 0;
                return std::hypot(u.x0 + h * ux - px, u.y0 + h * uy - py) > .99 * far;
              }))
            out.push_back({px, py});
        }
      }
    return out;
  }
  Drawn edges;
};

// How many of the points this far from the rim of either are covered by one alone: with a hole, those beside the hole.
size_t apart(const Covered& now, const Covered& fine, double far, size_t& probes) {
  size_t wrong = 0;
  for (const Covered* of : {&now, &fine})
    for (const auto& [x, y] : of->beside(far)) {
      if (++probes, now(x, y) == fine(x, y)) continue;
      if (!wrong++) std::printf("%g px from a rim, at %.3f %.3f\n", far, x, y);
    }
  return wrong;
}

// Smooth cubics one after another, where they bend tighter than half the width, and where they leave and come back along
// their own chord beside a corner.
TEST(DrawnEdges, RunsOfCubicsLeaveNoHoleAndNoNick) {
  const auto cubics = [](std::vector<uint8_t>& verbs, std::vector<Vec2>& points, int n, auto&& at, auto&& slope) {  // of a parameter from 0 to 1
    if (points.empty()) verbs.push_back(0), points.push_back({float(at(0.)[0]), float(at(0.)[1])});
    for (int k = 0; k < n; ++k) {
      const double a = double(k) / n, b = double(k + 1) / n, h = (b - a) / 3;
      const auto p = at(a), q = at(b), u = slope(a), v = slope(b);
      verbs.push_back(3);
      points.push_back({float(p[0] + h * u[0]), float(p[1] + h * u[1])}), points.push_back({float(q[0] - h * v[0]), float(q[1] - h * v[1])});
      points.push_back({float(q[0]), float(q[1])});
    }
  };
  using D2 = std::array<double, 2>;
  constexpr double kTurn = 2 * std::numbers::pi;
  size_t probes = 0;
  const auto check = [&](std::vector<uint8_t> verbs, std::vector<Vec2> points, float width, curve::Join join) {
    const auto path = make_path32(std::move(verbs), std::move(points));
    auto key = in_px(*path, width, curve::Cap::Butt, join);
    const Covered now(contours(testing::cut_sides(build_sides(key, *path), {})));
    key.shape.tolerance = .003f;
    const Covered fine(contours(testing::curve_path(build_outline(key, *path))));
    for (double far : {.06, .5, 2.}) EXPECT_EQ(apart(now, fine, far, probes), 0u) << far;
  };
  for (const auto join : {curve::Join::Miter, curve::Join::Round, curve::Join::Bevel}) {
    for (double r : {1., 3., 8., 12.}) for (int n : {16, 64, 150}) {  // a circle and a spiral, 20 px wide, without a join
      if (join != curve::Join::Miter) break;
      SCOPED_TRACE(::testing::Message() << "round " << r << " of " << n);
      std::vector<uint8_t> verbs, open;
      std::vector<Vec2> points, line;
      cubics(verbs, points, n, [&](double t) { return D2{r * std::cos(kTurn * t), r * std::sin(kTurn * t)}; },
             [&](double t) { return D2{-r * kTurn * std::sin(kTurn * t), r * kTurn * std::cos(kTurn * t)}; });
      points.back() = points.front(), verbs.push_back(4);
      check(verbs, points, 20, join);
      const double w = 2 * kTurn;
      cubics(open, line, n, [&](double t) { return D2{(1 + 3 * r * t) * std::cos(w * t), (1 + 3 * r * t) * std::sin(w * t)}; },
             [&](double t) { return D2{3 * r * std::cos(w * t) - w * (1 + 3 * r * t) * std::sin(w * t), 3 * r * std::sin(w * t) + w * (1 + 3 * r * t) * std::cos(w * t)}; });
      check(open, line, 20, join);
    }
    for (double dip : {66., -66.}) for (double turn : {150., -150.}) for (bool before : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "dip " << dip << " turn " << turn << (before ? " before" : " after"));
      const double w = kTurn;
      const auto at = [&](double t) { return D2{240 * t, dip * (1 - std::cos(w * t))}; };
      const auto slope = [&](double t) { return D2{240, dip * w * std::sin(w * t)}; };
      std::vector<uint8_t> verbs{0, 1};
      std::vector<Vec2> points{before ? Vec2{0, float(turn)} : Vec2{-60, 0}, {0, 0}};
      cubics(verbs, points, 8, at, slope);
      points.back() = {240, 0}, points[points.size() - 2][1] = 0, points[2][1] = 0;  // along the chord to the bit
      verbs.push_back(1), points.push_back(before ? Vec2{300, 0} : Vec2{240, float(turn)});
      for (float width : {20.f, 36.f}) check(verbs, points, width, join);
    }
  }
  // Hairpins, the two ways so near each other that single precision can't tell a half's points apart.
  for (double from : {0., 1024.}) for (int k = -13; k <= 6; k += k < 0 ? 3 : 2) for (double lean : {0., .4}) for (bool quad : {false, true}) {
    SCOPED_TRACE(::testing::Message() << "hairpin " << from << " 2^" << k << " lean " << lean << (quad ? " quad" : ""));
    const auto at = [&](double x, double y) { return Vec2{float(from + x), float(from + lean * x + y)}; };
    const double gap = std::ldexp(1., k);
    std::vector<Vec2> points{at(0, 0), at(100, 0)};
    if (!quad) points.push_back(at(100, gap));
    points.push_back(at(0, gap));
    for (float width : {3.f, 20.f}) check({0, uint8_t(quad ? 2 : 3)}, points, width, curve::Join::Miter);
  }
  std::printf("%zu points\n", probes);
}

// Whatever a curve does, the outline whose sides are cut from it is the stroke's, a tolerance from one made far finer.
TEST(DrawnEdges, SidesCutFromAnyCurveAreItsStrokes) {
  std::mt19937 random(5);
  const auto in = [&](double a, double b) { return a + (b - a) * double(random()) / 4294967296.; };
  size_t sides = 0, lines = 0, chords = 0, quads = 0;
  size_t probes = 0, wrong_before = 0;
  for (int i = 0; i < 90; ++i) {
    SCOPED_TRACE(i);
    const double size = std::exp2(in(0, 9)), bend = std::exp2(in(-5, 1));
    const float width = float(std::exp2(in(-1, 4.5)));
    std::vector<uint8_t> verbs{0};
    std::vector<Vec2> points;
    double x = in(0, size), y = in(0, size), heading = in(0, 6.28);
    points.push_back({float(x), float(y)});
    const bool plotted = i % 3 == 2, round = plotted && in(0, 1) < .4;
    if (plotted) {  // a curve through many points of it, with its slope at each, and now and then a corner
      const int n = 6 + int(in(0, 40));
      const double waves = in(.3, 3), high = in(.05, .4) * size, turns = 2 * std::numbers::pi / n, corner = in(0, 1) < .3 ? in(0, n) : 1e9;
      const auto at = [&](double t) -> std::array<double, 2> {
        const double a = t * turns, h = high * std::sin(round ? std::ceil(waves) * a : waves * a) + (t > corner ? .3 * high * (t - corner) : 0);
        if (round) return {x + (size / 2 + h) * std::cos(a), y + (size / 2 + h) * std::sin(a)};
        return {x + size * t / n, y + h};
      };
      points[0] = {float(at(0)[0]), float(at(0)[1])};
      for (int k = 0; k < n; ++k) {
        constexpr double d = 1e-4;
        const auto a = at(k), after = at(k + d), before = at(k + 1 - d), b = at(k + 1);
        verbs.push_back(3);
        for (int c : {0, 1, 2}) {
          const auto of = [&](size_t j) { return c == 0 ? a[j] + (after[j] - a[j]) / d / 3 : c == 1 ? b[j] - (b[j] - before[j]) / d / 3 : b[j]; };
          points.push_back({float(of(0)), float(of(1))});
        }
      }
      if (round) points.back() = points[0], verbs.push_back(4);
    }
    // Most of the others go on from one to the next too; some turn about, or stop on their way.
    for (int k = 0, n = plotted ? 0 : 1 + int(in(0, 4)); k < n; ++k) {
      const auto go = [&] {
        heading += in(-bend, bend);
        x += .3 * size * std::cos(heading), y += .3 * size * std::sin(heading);
        points.push_back({float(x), float(y)});
      };
      const bool quad = in(0, 1) < .2;
      if (in(0, 1) < .3) heading += in(-3, 3);
      verbs.push_back(quad ? 2 : 3);
      x += .3 * size * std::cos(heading), y += .3 * size * std::sin(heading);
      points.push_back({float(x), float(y)});
      go();
      if (!quad) go();
    }
    if (!plotted && in(0, 1) < .2) verbs.push_back(4);
    const auto path = make_path32(std::move(verbs), std::move(points));
    auto key = in_px(*path, width, curve::Cap(i % 3), curve::Join(i / 3 % 3));
    const auto made = build_sides(key, *path);
    const auto before = build_outline(key, *path);
    quads += before.verbs.size();
    const Covered now(contours(testing::cut_sides(made, {}))), was(contours(testing::curve_path(before)));
    key.shape.tolerance = .003f;
    const Covered fine(contours(testing::curve_path(build_outline(key, *path))));
    for (double far : {.06, .5}) {
      const size_t wrong = apart(now, fine, far, probes);
      EXPECT_EQ(wrong, 0u) << far << " px from a rim, size " << size << " width " << width;
      for (const auto& [x, y] : fine.beside(far)) wrong_before += was(x, y) != fine(x, y);
    }
    sides += made.sides.size(), lines += made.path.verbs.size();
    for (const auto& s : made.sides) chords += made.curves[s.curve].chords;
  }
  std::printf("%zu sides of %zu chords and %zu verbs beside, for %zu verbs with quadratics; of %zu points %zu wrong with those\n", sides, chords, lines - sides, quads, probes, wrong_before);
}

using Cubic = std::array<std::array<double, 2>, 4>;
// What a side's inner end is made from, in the side's order.
sides::SidesCurve mapped(const curve::Contours& of, const curve::Contours::Side& s, const LastMap& map) {
  auto p = of.curves[s.curve].p, rest = of.curves[s.curve].rest;
  if (s.back) std::ranges::reverse(p), std::ranges::reverse(rest);
  return coverage2d::mapped(map, p.data(), of.rests ? rest.data() : nullptr);
}
std::array<double, 2> on(const Cubic& e, double t) {
  const double u = 1 - t;
  std::array<double, 2> at;
  for (size_t a : {0, 1}) at[a] = u * u * u * e[0][a] + 3 * u * u * t * e[1][a] + 3 * u * t * t * e[2][a] + t * t * t * e[3][a];
  return at;
}
// Where that end is, j of n on the stretch of the cubic from t0 to t1, in binary64.
std::array<double, 2> exact_end(const Cubic& e, double t0, double t1, double r, uint32_t j, uint32_t chords) {
  const double all = 1 / (t1 - t0), n = chords, t = t0 + (t1 - t0) * j / n, u = 1 - t;
  const auto at = on(e, t);
  double d1[2], d2[2];
  for (size_t a : {0, 1}) {
    d1[a] = 3 * (u * u * (e[1][a] - e[0][a]) + 2 * u * t * (e[2][a] - e[1][a]) + t * t * (e[3][a] - e[2][a])) / all;
    d2[a] = 6 * (u * (e[2][a] - 2 * e[1][a] + e[0][a]) + t * (e[3][a] - 2 * e[2][a] + e[1][a])) / all / all;
  }
  // The normal turns by w a unit of the parameter, so across it the side's second derivative is (|d1| - r w) w.
  const double l = std::hypot(d1[0], d1[1]), w = (d1[0] * d2[1] - d1[1] * d2[0]) / (l * l);
  const double side = r - (l - r * w) * w / (n < 4 ? 8 * n * n : 12 * n * (n - 1));
  return {at[0] - side * d1[1] / l, at[1] + side * d1[0] / l};
}
// The parameter of a halving nearest whose point `p` is.
double halved_at(const Cubic& e, const std::array<double, 2>& p) {
  double best = 1e300, at = 0;
  const auto off = [&](double t) { const auto q = on(e, t); return std::hypot(q[0] - p[0], q[1] - p[1]); };
  for (int k = 0; k <= 64; ++k) if (const double d = off(k / 64.); d < best) best = d, at = k / 64.;
  for (double step = 1 / 128.; step >= 0x1p-14; step /= 2)
    for (const double t : {at - step, at + step}) if (t >= 0 && t <= 1) if (const double d = off(t); d < best) best = d, at = t;
  return at;
}

// Far into a zoom, a fill's vertex and an outline's land where binary64 puts
// them, though the translation alone is rounded by up to 1/64 px there.
TEST(LastMapOfADraw, HoldsItsPlaceFarIntoAZoom) {
  for (double k : {40., 300., 2000.}) for (double angle : {0., .7}) {
    SCOPED_TRACE(k);
    auto d = in_view(.4, -.7);
    std::vector<Vec2> points;
    for (auto q : wave()->points) points.push_back({float(4 + 3 * q[0] / k), float(-2.5 + 3 * q[1] / k)});
    d.geometry = GeometryRef::generated(make_path32({0, 3, 2, 0, 1, 1, 1}, std::move(points)));
    d.width_in_view = .05 / k;
    auto h = camera(k, angle);
    const auto away = composed_affine(h.transform, d.placement);
    for (int i : {0, 1}) h.transform[size_t(4 + i)] = .3 - (away[size_t(i)] * 4 + away[size_t(2 + i)] * -2.5 + away[size_t(4 + i)]);
    const auto m = composed_affine(h.transform, d.placement);

    auto worst = [](const Path32& path, const LastMap& map, auto&& exact) {
      double off = 0;
      for (auto [x, y] : path.points) {
        const auto [u, v] = exact(double(x), double(y));
        const auto q = map.apply({x, y});
        EXPECT_LT(std::fabs(u - 960), 1500);
        off = std::max({off, std::fabs(q.x - u), std::fabs(q.y - v)});
      }
      return off;
    };
    const auto fill = [&](double x, double y) {
      return std::pair{960 + 135 * (m[0] * x + m[2] * y + m[4]), 540 - 135 * (m[1] * x + m[3] * y + m[5])};
    };
    const auto stroke = [&](double x, double y) {  // the outline is in px at k = 1, y down
      const auto& c = h.transform;
      return std::pair{960 + c[0] * x - c[2] * y + 135 * m[4], 540 - c[1] * x + c[3] * y - 135 * m[5]};
    };
    const auto p = plan(d, h);
    const auto outline = build_outline(p.key, *d.geometry.path);
    EXPECT_LT(worst(*d.geometry.path, fill_map(d, h, 135, 1920, 1080), fill), 5e-4);
    EXPECT_LT(worst(outline, p.to_px, stroke), 5e-4);
    // So does every inner end of a side, which is made after the map.
    const auto cut = build_sides(p.key, *d.geometry.path);
    curve::Contours all;
    all.curves = cut.curves, all.rests = cut.rests;
    EXPECT_LT(worst(cut.path, p.to_px, stroke), 5e-4);
    double off = 0;
    for (const auto& s : cut.sides) {
      const auto& c = cut.curves[s.curve];
      Cubic e;
      for (size_t i = 0; i < 4; ++i) {
        const size_t k = s.back ? 3 - i : i;
        const auto [x, y] = stroke(double(c.p[k].x) + c.rest[k].x, double(c.p[k].y) + c.rest[k].y);
        e[i] = {x, y};
      }
      const auto q = mapped(all, s, p.to_px);
      const double r = cut.half * std::hypot(h.transform[0], h.transform[1]);
      for (uint32_t j = 1; j < c.chords; ++j) {
        const auto want = exact_end(e, 0, 1, r, j, c.chords);
        const auto got = sides::sides_end(q, float(cut.half) * sides::sides_scale(p.to_px.a, p.to_px.b), c.chords, j);
        off = std::max({off, std::fabs(got.x - want[0]), std::fabs(got.y - want[1])});
      }
    }
    std::printf("zoom %g: a side's inner end off by %.6f px at most\n", k, off);
    EXPECT_LT(off, 1e-3);
    if (k == 2000) {
      const auto t = composed_transform(d, h);
      EXPECT_GT(worst(*d.geometry.path, plain_map(curve::Affine{135, 0, 0, -135, 960, 540} *
                                                  curve::Affine{t[0], t[1], t[2], t[3], t[4], t[5]}), fill), 5e-3);
    }
  }
}

// Manim's test is relative to where the ends lie, so a move can close a
// subpath: the frame decides, and the key says so.
TEST(StrokeOutline, ALineWhoseWidthVariesIsTheStrokersOwn) {
  const auto even = wave();
  std::vector<float> widths;
  for (std::size_t i = 0; i < even->points.size(); ++i) widths.push_back(float(i % 4) * .5f);
  auto d = in_view(.2, .1);
  const auto before = plan(d, camera(1));
  d.geometry = GeometryRef::generated(make_path32({even->verbs.begin(), even->verbs.end()}, {even->points.begin(), even->points.end()}, widths));
  const auto p = plan(d, camera(1));
  EXPECT_FALSE(p.key == before.key);  // by the path's name alone
  const auto made = build_outline(p.key, *d.geometry.path);
  const auto& s = p.key.shape;
  std::vector<curve::Point> turned;
  for (const auto& q : even->points)
    turned.push_back({s.linear[0] * q[0] + s.linear[2] * q[1], s.linear[1] * q[0] + s.linear[3] * q[1]});
  const auto want = curve::stroke_outline(curve::Path::from(testing::curve_path(*even).verbs(), turned), p.key.closed, s.closing,
                                          {s.width, curve::Cap(s.cap), curve::Join(s.join), s.miter_limit, widths}, s.tolerance);
  ASSERT_EQ(made.points.size(), want.points().size());
  for (std::size_t i = 0; i < made.points.size(); ++i) EXPECT_EQ((curve::Point{made.points[i][0], made.points[i][1]}), want.points()[i]);
  auto broken = *d.geometry.path;
  broken.widths.pop_back();
  EXPECT_THROW(build_outline(p.key, broken), std::invalid_argument);
}

TEST(StrokeOutline, ClosedSubpathsFollowThePosition) {
  auto d = in_view();
  d.placement = {1, 0, 0, 1, 0, 0};
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1, 1}, {{0, 0}, {1, 0}, {1, 1}, {1e-4f, 0}}));
  const auto open = plan(d, camera(1));
  d.placement[4] = 20;
  const auto closed = plan(d, camera(1));
  EXPECT_EQ(open.key.closed, std::vector<uint32_t>{0});
  EXPECT_EQ(closed.key.closed, std::vector<uint32_t>{1});
  EXPECT_FALSE(open.key == closed.key);
  EXPECT_FALSE(same(build_outline(open.key, *d.geometry.path), build_outline(closed.key, *d.geometry.path)));
}

// Every inner end in view against the path's own curve in binary64, at any zoom: of curves as large on the screen, a million px
// and more from the drawing's origin, and of curves that go on for as far beyond the view; of cubics and quadratics, whole and
// halved.
TEST(LastMapOfADraw, HoldsEveryCurveFarIntoAZoom) {
  std::mt19937 random(23);
  const auto in = [&](double a, double b) { return a + (b - a) * double(random()) / 4294967296.; };
  for (const double zoom : {1., 100., 1000., 10000.}) {
    size_t ends = 0, parts = 0;
    double most[2] = {0, 0};
    for (int i = 0; i < 8000; ++i) {
      const bool quad = i % 4 == 0, large = i % 2 == 1;
      const double size = large ? std::exp2(in(7, 10)) * zoom : std::exp2(in(2, 8.6)), wide = std::exp2(in(1, 5.3)), ox = in(-1000, 1000), oy = in(-1000, 1000);
      std::vector<Vec2> points{{float(ox), float(oy)}};
      double heading = in(0, 6.28), x = ox, y = oy;
      for (int k = 0; k < (quad ? 2 : 3); ++k) {
        heading += k ? in(-1.5, 1.5) : 0, x += .4 * size * std::cos(heading) / zoom, y += .4 * size * std::sin(heading) / zoom;
        points.push_back({float(x), float(y)});
      }
      const auto path = make_path32({0, uint8_t(quad ? 2 : 3)}, points);
      auto key = in_px(*path, float(wide / zoom));
      key.shape.tolerance = float(.05 / zoom);
      const auto cut = build_sides(key, *path);
      Cubic e;  // in the path's space
      for (size_t k = 0; k < 4; ++k) {
        const Vec2 p = points[!quad ? k : k < 2 ? 0 : 2];
        e[k] = {p[0], p[1]};
        if (quad && (k == 1 || k == 2)) for (size_t a : {0, 1}) e[k][a] += (double(points[1][a]) - e[k][a]) * 2 / 3;
      }
      const auto view = on(e, large ? in(0, 1) : 0);
      const LastMap map{float(zoom), 0, 0, float(zoom), {float(view[0]), float(view[1])}, {500, 300}};
      curve::Contours all;
      all.curves = cut.curves, all.rests = cut.rests;
      for (const auto& s : cut.sides) {
        const auto& c = cut.curves[s.curve];
        const auto end = [&](size_t k) { return halved_at(e, {double(c.p[k].x) + c.rest[k].x, double(c.p[k].y) + c.rest[k].y}); };
        double t0 = end(0), t1 = end(3);
        Cubic w;
        for (size_t k = 0; k < 4; ++k) w[k] = {zoom * (e[k][0] - map.about.x) + 500, zoom * (e[k][1] - map.about.y) + 300};
        if (s.back) std::ranges::reverse(w), t0 = 1 - t0, t1 = 1 - t1;
        if (s.back) std::swap(t0, t1);
        ASSERT_LT(t0, t1);
        const auto q = mapped(all, s, map);
        parts += t1 - t0 < 1;
        for (uint32_t j = 1; j < c.chords; ++j) {
          const auto want = exact_end(w, t0, t1, cut.half * zoom, j, c.chords);
          if (std::fabs(want[0]) > 2000 || std::fabs(want[1]) > 2000) continue;
          const auto got = sides::sides_end(q, float(cut.half) * sides::sides_scale(map.a, map.b), c.chords, j);
          const double off = std::hypot(got.x - want[0], got.y - want[1]);
          ASSERT_TRUE(std::isfinite(off));
          most[large] = std::max(most[large], off), ++ends;
        }
      }
    }
    std::printf("zoom %g: %zu inner ends, %zu sides of parts: off by %.5f px at most, of large curves %.5f\n", zoom, ends, parts, most[0], most[1]);
    EXPECT_GT(parts, 1000u);
    EXPECT_LT(most[0], .01);
    EXPECT_LT(most[1], .01);
  }
}

TEST(StrokeOutline, InvalidPathsAreRefused) {
  auto d = in_view();
  for (auto bad : {make_path32({1, 1}, {{0, 0}, {1, 1}}), make_path32({0, 1}, {{0, 0}}), make_path32({0, 9}, {{0, 0}, {1, 1}})}) {
    d.geometry = GeometryRef::generated(bad);
    EXPECT_THROW(plan(d, camera(1)), std::invalid_argument);
  }
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1}, {{0, 0}, {INFINITY, 1}, {2, 2}}));
  EXPECT_THROW(build_outline(plan(d, camera(1)).key, *d.geometry.path), std::invalid_argument);
}

TEST(OutlineStore, AKeptOutlineIsTheFreshOneByteForByte) {
  OutlineStore store;
  const Outline* first = nullptr;
  for (int frame = 0; frame < 5; ++frame) {
    const auto d = in_view(frame * .37, -frame);
    const auto p = plan(d, camera(1 - .05 * frame, frame));
    const auto reader = store.read();
    const auto got = reader.get(p.key, *d.geometry.path);
    EXPECT_EQ(got.built, frame == 0);
    if (!first) first = got.outline;
    EXPECT_EQ(got.outline, first);  // the same memory, too
    EXPECT_TRUE(same(*got.outline, build_sides(p.key, *d.geometry.path)));
  }
  EXPECT_EQ(store.built(), 1u);
}

TEST(OutlineStore, StaysWithinItsBytesAndCarriesWhatIsStillUsed) {
  constexpr size_t kBytes = 64 << 10;
  OutlineStore store(kBytes);
  const auto steady = in_view();
  const auto steady_plan = plan(steady, camera(1));
  for (int frame = 0; frame < 400; ++frame) {
    const auto reader = store.read();
    EXPECT_EQ(reader.get(steady_plan.key, *steady.geometry.path).built, frame == 0);
    auto d = in_view();
    d.width_in_view = .05 + 1e-4 * (frame + 1);
    const auto p = plan(d, camera(1));
    const auto got = reader.get(p.key, *d.geometry.path);
    EXPECT_TRUE(got.built);
    EXPECT_TRUE(same(*got.outline, build_sides(p.key, *d.geometry.path)));
    EXPECT_LE(store.bytes(), kBytes);
  }
  // One outline larger than a table is drawn and not kept.
  OutlineStore tiny(256);
  for (int i = 0; i < 2; ++i) {
    const auto reader = tiny.read();
    const auto got = reader.get(steady_plan.key, *steady.geometry.path);
    EXPECT_TRUE(got.built);
    EXPECT_TRUE(same(*got.outline, build_sides(steady_plan.key, *steady.geometry.path)));
  }
  EXPECT_EQ(tiny.bytes(), 0u);
}

// Short lines run out of slots before bytes; the store must still move on.
TEST(OutlineStore, ATableOutOfSlotsIsReplaced) {
  OutlineStore store(32 << 10);
  auto d = in_view();
  d.stroke->cap = schema::LineCap::Butt;
  d.geometry = GeometryRef::generated(make_path32({0, 1}, {{0, 0}, {1, 0}}));
  for (int i = 0; i < 300; ++i) {
    d.width_in_view = .05 + 1e-4 * i;
    const auto p = plan(d, camera(1));
    // Refused by a full table, the second try may build; the third may not.
    for (int again = 0; again < 2; ++again) store.read().get(p.key, *d.geometry.path);
    EXPECT_FALSE(store.read().get(p.key, *d.geometry.path).built) << i;
  }
}

TEST(OutlineStore, ManyWorkersOneStore) {
  for (size_t bytes : {size_t(48) << 10, size_t(32) << 20}) {
    OutlineStore store(bytes);
    constexpr int kKeys = 60;
    std::vector<Draw2> draws;
    std::vector<StrokePlan> plans;
    std::vector<Outline> fresh;
    for (int i = 0; i < kKeys; ++i) {
      draws.push_back(in_view());
      draws[i].width_in_view = .05 + .001 * i;
      plans.push_back(plan(draws[i], camera(1)));
      fresh.push_back(build_sides(plans[i].key, *draws[i].geometry.path));
    }
    std::atomic<int> wrong = 0;
    std::vector<std::thread> workers;
    for (int t = 0; t < 8; ++t)
      workers.emplace_back([&, t] {
        for (int frame = 0; frame < 40; ++frame) {
          const auto reader = store.read();
          for (int i = 0; i < kKeys; ++i) {
            const int k = (i * 7 + t + frame) % kKeys;
            const auto got = reader.get(plans[k].key, *draws[k].geometry.path);
            wrong += !same(*got.outline, fresh[k]);
            wrong += bytes < store.bytes() / 2;  // room is reserved for a moment before it is given back
          }
        }
      });
    for (auto& w : workers) w.join();
    EXPECT_EQ(wrong, 0);
    if (bytes > size_t(1) << 20) {
      EXPECT_LE(store.built(), 8u * kKeys);
      const auto built = store.built();
      const auto reader = store.read();
      for (int i = 0; i < kKeys; ++i) EXPECT_FALSE(reader.get(plans[i].key, *draws[i].geometry.path).built);
      EXPECT_EQ(store.built(), built);
    }
  }
}
}  // namespace
}  // namespace palladion::render::coverage2d
