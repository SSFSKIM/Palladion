#include "palladion/render/coverage2d/outline.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <numbers>
#include <thread>

#include "../src/cpu_flat.h"
#include "palladion/curve/flatten.h"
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
  }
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
Drawn drawn(const Path32& path) {
  Drawn out;
  std::vector<curve::Point> buf;
  cpu::fl::flatten(path, {}, .05f, out, {-1e6f, -1e6f, 1e6f, 1e6f}, buf);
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
      const auto of = [&](bool curves, bool left) {
        const auto outline = curve::stroke_outline(path, std::array{0u}, 0, {float(width), curve::Cap::Butt, curve::Join::Miter, 4}, .05f, curves);
        std::vector<uint8_t> verbs;
        std::vector<Vec2> points;
        for (auto v : outline.verbs()) verbs.push_back(uint8_t(v));
        for (auto q : outline.points()) points.push_back({q.x, q.y});
        const auto segments = drawn(*make_path32(std::move(verbs), std::move(points)));
        const Off off = edges(segments, side(left));
        std::printf("size %g width %g %s %s: %zu segments, mean %.4f rms %.4f worst %.4f px\n", size, width, curves ? "curves" : "lines", left ? "left" : "right",
                    segments.size(), off.mean(), off.rms(), off.worst);
        return off;
      };
      for (bool left : {false, true}) {
        const Off now = of(true, left);
        of(false, left);  // for the eye: lines alone, as finely as they stand in for curves
        EXPECT_LT(now.mean(), .0005);  // chords between points of the curve: .02 and more
        EXPECT_LT(now.rms(), .014);
        EXPECT_LT(now.worst, .042);
      }
    }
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
  const Path32* first = nullptr;
  for (int frame = 0; frame < 5; ++frame) {
    const auto d = in_view(frame * .37, -frame);
    const auto p = plan(d, camera(1 - .05 * frame, frame));
    const auto reader = store.read();
    const auto got = reader.get(p.key, *d.geometry.path);
    EXPECT_EQ(got.built, frame == 0);
    if (!first) first = got.outline;
    EXPECT_EQ(got.outline, first);  // the same memory, too
    EXPECT_TRUE(same(*got.outline, build_outline(p.key, *d.geometry.path)));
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
    EXPECT_TRUE(same(*got.outline, build_outline(p.key, *d.geometry.path)));
    EXPECT_LE(store.bytes(), kBytes);
  }
  // One outline larger than a table is drawn and not kept.
  OutlineStore tiny(256);
  for (int i = 0; i < 2; ++i) {
    const auto reader = tiny.read();
    const auto got = reader.get(steady_plan.key, *steady.geometry.path);
    EXPECT_TRUE(got.built);
    EXPECT_TRUE(same(*got.outline, build_outline(steady_plan.key, *steady.geometry.path)));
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
    std::vector<Path32> fresh;
    for (int i = 0; i < kKeys; ++i) {
      draws.push_back(in_view());
      draws[i].width_in_view = .05 + .001 * i;
      plans.push_back(plan(draws[i], camera(1)));
      fresh.push_back(build_outline(plans[i].key, *draws[i].geometry.path));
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
