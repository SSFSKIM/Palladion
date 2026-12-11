// A NumberPlane's lattice under the 2D camera, end to end (C3 V7, M3): what a built package's
// snapshot draws for plane A (no ranges, following the view) and where Tier 0 puts it. C1's two
// measurements of the re-based draws (K5.c, 2026-12-10), reported with their figures:
// - positions in device pixels after Tier 0's own composition (overlay_lists: view_px times the
//   draw's float32 transform, applied to its float32 points), against the exact lattice;
// - a piece Manim's coincidence test closes draws, inside the frame, the pixels an open piece does.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../../render/tier0/tests/snapshot_scene.h"
#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {
using P = S::PropertyId;
using L = long double;

constexpr int kW = 1920, kH = 1080;
constexpr double kPx = 135.0;  // pixels per frame unit at 1080p (8 units high)

struct Camera {  // a scene point p is drawn at z (p - c), in frame units
  double z, cx, cy;
  L px_x(L x) const { return L(kW) / 2 + L(kPx) * L(z) * (x - L(cx)); }
  L px_y(L y) const { return L(kH) / 2 - L(kPx) * L(z) * (y - L(cy)); }
};

const Camera kCentres[] = {{1, 0.0004, -0.0003}, {1, 5.004, 4.903}, {1, 707.1004, -707.1003}};
const char* const kNames[] = {"c0", "c7", "c1000"};

/// P1's instant `i`: the centre moved by i (0.37, 0.23) px.
Camera panned(Camera c, double z, int i) {
  c.z = z;
  c.cx += i * 0.37 / (kPx * z);
  c.cy += i * 0.23 / (kPx * z);
  return c;
}

/// NumberPlane() under the view group, the camera's content: its grid's LatticeLines node.
std::vector<std::uint8_t> plane_a(const Camera& c, double width = 0.04) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({c.z, c.z, 1}));
  s.base(view, P::Translation, constant({-c.z * c.cx, -c.z * c.cy, 0}));
  S::LatticeLinesT l;
  l.origin = std::make_unique<S::Vec2>(0, 0);
  l.step = std::make_unique<S::Vec2>(1, 1);
  l.x_first = -7;
  l.x_last = 7;
  l.y_first = -4;
  l.y_last = 4;
  l.domain_min = std::make_unique<S::Vec2>(-64.0 / 9, -4);
  l.domain_max = std::make_unique<S::Vec2>(64.0 / 9, 4);
  l.follows_view = true;
  l.ratios = {2, 5};
  S::Path2DT p;
  p.source.Set(std::move(l));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto n = s.add(std::move(k), view, "LatticeLines");
  s.base(n, P::StrokeWidth, constant({width}));
  s.base(n, P::StrokeOpacity, constant({1}));
  auto b = build(s);
  auto e = evaluator(*b);
  return snapshot_of(*e, 0);
}

void lists_of(const std::vector<std::uint8_t>& snapshot, render::tier0::OverlayLists& lists) {
  render::tier0::overlay_lists(
      root(snapshot), kW, kH, [](const S::Hash256&) -> std::span<const std::uint8_t> { throw std::logic_error("none"); },
      render::tier0::kFlattenTolerance, lists);
}

/// Centres of the stroke outlines a draw holds, along the axis its lines cross: the points
/// grouped where they lie more than `gap` px apart, each group's centre the middle of its span.
std::vector<double> centres(const std::vector<double>& v, double gap) {
  std::vector<double> s = v, out;
  std::sort(s.begin(), s.end());
  std::size_t a = 0;
  for (std::size_t i = 1; i <= s.size(); ++i)
    if (i == s.size() || s[i] - s[i - 1] > gap) {
      out.push_back((s[a] + s[i - 1]) * 0.5);
      a = i;
    }
  return out;
}

struct Err {
  double worst = 0, sum2 = 0;
  std::size_t n = 0;
  void add(double e) {
    worst = std::max(worst, std::fabs(e));
    sum2 += e * e;
    ++n;
  }
  double rms() const { return n ? std::sqrt(sum2 / double(n)) : 0; }
};

TEST(LatticeStability, ReBasedLinesInDevicePixelsAgainstTheExactLattice) {
  // At 1000x the main level is 1/1000 apart (one frame unit, 135 px) and the finer level's
  // weight is 0, so every outline is a main line's.
  const double z = 1000, spacing = 1.0 / 1000;
  for (int ci = 0; ci < 3; ++ci) {
    Err err, snap;
    std::size_t lines = 0, unmatched = 0;
    for (int i = 0; i < 1000; ++i) {
      const Camera c = panned(kCentres[ci], z, i);
      const auto bytes = plane_a(c);
      for (const S::Draw2D* d : *root(bytes).overlay()->steps()->Get(0)->draws()) {
        const auto* m = d->transform()->m();
        const S::InlinePath* g = d->geometry_as_InlinePath();
        for (std::size_t k = 0; k + 1 < g->points()->size(); k += 2) {
          const S::Vec2f *p = g->points()->Get(std::uint32_t(k)), *r = g->points()->Get(std::uint32_t(k + 1));
          const auto fx = [&](const S::Vec2f* v) { return L(m->Get(0)) * v->x() + L(m->Get(2)) * v->y() + L(m->Get(4)); };
          const auto fy = [&](const S::Vec2f* v) { return L(m->Get(1)) * v->x() + L(m->Get(3)) * v->y() + L(m->Get(5)); };
          const bool vertical = std::fabs(fx(p) - fx(r)) < std::fabs(fy(p) - fy(r));
          for (const S::Vec2f* v : {p, r}) {  // the frame-unit coordinate across the line, against the exact line's
            const L at = vertical ? fx(v) : fy(v);
            const L scene = vertical ? at / L(z) + L(c.cx) : at / L(z) + L(c.cy);
            const long long q = std::llroundl(scene / L(spacing));
            snap.add(double(at - L(z) * (L(q) / 1000 - L(vertical ? c.cx : c.cy))));
          }
        }
      }
      render::tier0::OverlayLists lists;
      lists_of(bytes, lists);
      for (const auto& d : lists.steps.at(0).draws) {
        std::vector<double> xs, ys;
        for (const curve::Point& p : d.path->points()) xs.push_back(p.x), ys.push_back(p.y);
        const auto cx = centres(xs, 20), cy = centres(ys, 20);
        const bool vertical = cx.size() > cy.size();
        for (double at : vertical ? cx : cy) {
          // Exact inversion: the lattice line nearest the outline's centre, and its exact pixel.
          const L scene = vertical ? (L(at) - L(kW) / 2) / (L(kPx) * L(z)) + L(c.cx)
                                   : -(L(at) - L(kH) / 2) / (L(kPx) * L(z)) + L(c.cy);
          const long long q = std::llroundl(scene / L(spacing));
          const L exact = vertical ? c.px_x(L(q) / 1000) : c.px_y(L(q) / 1000);
          const double e = double(L(at) - exact);
          if (std::fabs(e) > 10) ++unmatched;
          err.add(e);
          ++lines;
        }
      }
    }
    std::printf("LATTICE snapshot   1000x about %-5s  endpoints (f32 points through the f32 transform, in double): "
                "worst %.3g frame units\n", kNames[ci], snap.worst);
    std::printf("LATTICE device px  1000x about %-5s  P1 1000 instants: %zu line outlines, worst %.3g px, rms %.3g px\n",
                kNames[ci], lines, err.worst, err.rms());
    EXPECT_EQ(unmatched, 0u);
    EXPECT_GT(lines, 1000u * 20);
    EXPECT_LT(err.worst, 0.05) << kNames[ci];  // criterion 7's pixel bound, as a sanity floor
  }
}

/// The overlay section's draws with no scene map: the coincidence test then reads the draw's
/// transform (frame units, |p| < 9), where no piece cut to the box closes.
std::vector<std::uint8_t> without_scene_maps(const std::vector<std::uint8_t>& snapshot) {
  S::FrameSnapshotT f;
  root(snapshot).UnPackTo(&f);
  for (auto& step : f.overlay->steps)
    for (auto& d : step->draws) d->scene_map.reset();
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &f));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

/// How many two-point subpaths of the overlay's draws Manim's test takes as closed, read in
/// scene units as Tier 0 reads them (curve::scene_map).
std::size_t closed_pieces(const std::vector<std::uint8_t>& snapshot) {
  std::size_t n = 0;
  for (const S::Draw2D* d : *root(snapshot).overlay()->steps()->Get(0)->draws()) {
    const S::InlinePath* g = d->geometry_as_InlinePath();
    if (!g) continue;
    const curve::Affine m = curve::scene_map(*d);
    const auto at = [&](std::size_t k) {
      const S::Vec2f* p = g->points()->Get(std::uint32_t(k));
      return std::array<double, 2>{m.a * p->x() + m.c * p->y() + m.e, m.b * p->x() + m.d * p->y() + m.f};
    };
    for (std::size_t k = 0; k + 1 < g->points()->size(); k += 2) {
      const auto p0 = at(k), p1 = at(k + 1);
      n += curve::manim_points_equal_2d(p0[0], p0[1], p1[0], p1[1]);
    }
  }
  return n;
}

std::vector<float> alpha_of(const std::vector<std::uint8_t>& snapshot) {
  render::tier0::OverlayLists lists;
  lists_of(snapshot, lists);
  render::tier0::ThreadPool pool(4);
  render::tier0::StripBuilder builder(pool);
  render::tier0::StripBuffer sb;
  builder.build(lists.steps.at(0), {render::tier0::Mode::Hybrid64, 64, nullptr}, sb);
  render::tier0::Overlay o;
  render::tier0::resolve(sb, pool, o);
  std::vector<float> a(std::size_t(kW) * kH);
  for (std::size_t i = 0; i < a.size(); ++i) a[i] = o.rgba[4 * i + 3];
  return a;
}

TEST(LatticeStability, APieceTheCoincidenceTestClosesDrawsAsAnOpenOne) {
  // Manim's test is per coordinate, |p0 - p1| <= 1e-6 + 1e-5 |p1|. A piece cut to the box is
  // 10 frame units long (the frame's 8 and an eighth of it each side) or 16.2 across: 10 / z
  // scene units. About c1000 each coordinate is about 707 units out, a tolerance of 0.00707:
  // nothing closes at 1000x (0.01 > 0.00707); every piece closes at 10^6x. stroke.h, at
  // stroke_draw, word for word:
  // A piece the writer cut can pass the test where Manim's uncut line does not: once a
  // magnification times a coordinate's distance from the scene origin reaches about 1e6 (a plane's
  // lattice line cut to the view, C3 V7), the piece is stroked closed, and its edges differ from the
  // open stroke by up to 1.7 codes (measured at 1e6x about (707.1004, -707.1003); C1's named limit,
  // issue #257).
  // Bound loosely here (2 codes), so a regression fails and the figure is printed.
  for (const double z : {1000.0, 1e6}) {
    const Camera c = panned(kCentres[2], z, 7);
    const auto as_is = plane_a(c), open = without_scene_maps(as_is);
    const std::size_t closed = closed_pieces(as_is);
    ASSERT_EQ(closed_pieces(open), 0u);
    const auto a = alpha_of(as_is), b = alpha_of(open);
    float worst = 0;
    std::size_t differ = 0, over_code = 0, at = 0;
    double covered = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      const float d = std::fabs(a[i] - b[i]);
      if (d > worst) worst = d, at = i;
      differ += d > 0;
      over_code += d > 0.5f / 255;
      covered += a[i];
    }
    std::printf("LATTICE closed piece  %gx about c1000: %zu pieces closed by the test; against the same draws open: "
                "%zu px differ, %zu by over half a code, worst %.3g (%.2f codes) at (%zu, %zu): %.4f closed, %.4f open "
                "(coverage %.0f px)\n", z, closed, differ, over_code, double(worst), double(worst) * 255, at % kW, at / kW, double(a[at]),
                double(b[at]), covered);
    EXPECT_GT(covered, 1000.0);
    if (z == 1000) {
      EXPECT_EQ(closed, 0u);
      EXPECT_EQ(differ, 0u);
    } else {  // C1's named limit (issue #257): within 2 codes
      EXPECT_GT(closed, 0u);
      EXPECT_LE(worst, 2.0f / 255) << worst * 255 << " codes";
    }
  }
}

}  // namespace
}  // namespace palladion::eval::test
