// Strip buffers and the CPU resolve do not depend on the thread count (FD9: S1's mirror once
// read an uninitialised accumulator that was clean at 10 threads and wrong at 28). The
// cross-host half of the property is the gate job `tier0-strip-identity` (ci/jobs.d/k5.toml).
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>

#include "scene.h"

using namespace tier0_test;

namespace {

// Overlapping translucent polygons, curves, even-odd stars and thin slivers, enough of them to
// overflow the fragment slots somewhere.
Scene busy_scene() {
  Scene s(301, 157);  // not a multiple of any tile width
  Rng rng{2026};
  for (int k = 0; k < 160; ++k) {
    Point c{rng.range(-10, 311), rng.range(-10, 167)};
    Path p;
    p.move_to(c);
    int nv = 2 + int(rng.next() * 6);
    for (int v = 0; v < nv; ++v) {
      Point q{c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)};
      if (v % 3 == 1) p.cubic_to({c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)}, {q.x + rng.range(-9, 9), q.y}, q);
      else if (v % 3 == 2) p.quad_to({c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)}, q);
      else p.line_to(q);
    }
    p.close();
    float a = k % 4 == 0 ? 1.f : rng.range(0.1, 0.9);
    s.add(p, {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), a}, k % 3 ? FillRule::NonZero : FillRule::EvenOdd,
          Affine{1, 0, 0, 1, rng.range(-0.5, 0.5), rng.range(-0.5, 0.5)});
  }
  return s;
}

bool same_overlay(const Overlay& a, const Overlay& b) {
  auto bytes = [](const auto& v, const auto& w) {
    return v.size() == w.size() && std::memcmp(v.data(), w.data(), v.size() * sizeof v[0]) == 0;
  };
  return bytes(a.rgba, b.rgba) && bytes(a.alpha_at, b.alpha_at) && bytes(a.entity, b.entity) && a.overflows == b.overflows;
}

}  // namespace

TEST(Determinism, AcrossThreadCounts) {
  Scene s = busy_scene();
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64})
    for (int ww : {8, 64}) {
      StripBuffer ref;
      Overlay ref_o = render(s.list, m, ww, 1, &ref);
      EXPECT_EQ(ref.stats.gap_violations, 0u);
      EXPECT_FALSE(ref.data.empty());
      if (m != Mode::Analytic) EXPECT_FALSE(ref.complex.empty());
      for (int threads : {8, 28}) {
        StripBuffer sb;
        Overlay o = render(s.list, m, ww, threads, &sb);
        EXPECT_TRUE(sb.same_content(ref)) << mode_name(m) << " width " << ww << " threads " << threads;
        EXPECT_TRUE(same_overlay(o, ref_o)) << mode_name(m) << " width " << ww << " threads " << threads;
      }
    }
}

TEST(Determinism, ABuilderReusedAcrossFramesWritesWhatAFreshOneWrites) {
  Scene a = busy_scene(), b(97, 41);
  b.add(polygon({{3, 3}, {90, 7}, {40, 38}}), {1, 0.5f, 0, 1});
  ThreadPool pool(8);
  StripBuilder reused(pool);
  StripBuffer x, y;
  reused.build(a.list, {Mode::Hybrid64, 16, nullptr}, x);
  reused.build(b.list, {Mode::Mask64, 32, nullptr}, x);
  StripBuilder fresh(pool);
  fresh.build(b.list, {Mode::Mask64, 32, nullptr}, y);
  EXPECT_TRUE(x.same_content(y));
}

// Wide-tile width is a tuning value outside the preset key (FD8) only if it changes no output
// bit: a pixel's arithmetic depends on its own 4 x 4 tile, never on its wide tile's neighbours.
// The GPU half is `pld-tier0-gpu check` (every width against every other, bit for bit).
TEST(Determinism, AcrossWideTileWidths) {
  Scene s = busy_scene();
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64}) {
    StripBuffer ref;
    Overlay ref_o = render(s.list, m, 8, 8, &ref);
    if (m != Mode::Analytic) EXPECT_GT(ref_o.overflows, 0u) << mode_name(m);
    for (int ww : {16, 32, 64}) {
      StripBuffer sb;
      Overlay o = render(s.list, m, ww, 8, &sb);
      EXPECT_TRUE(same_overlay(o, ref_o)) << mode_name(m) << " width " << ww;
      // The complex 4 x 4 tiles are the same set at every width.
      for (int ty = 0; ty < sb.tiles_y; ++ty)
        for (int x4 = 0; x4 < sb.tiles_x * ww / 4; ++x4) {
          auto bit = [&](const StripBuffer& b, int w) {
            return (b.tiles[size_t(kTileWords) * (size_t(ty) * size_t(b.tiles_x) + size_t(x4 * 4 / w)) + 3] >>
                    (x4 % (w / 4))) & 1;
          };
          if (x4 * 4 < ref.tiles_x * 8) ASSERT_EQ(bit(sb, ww), bit(ref, 8)) << mode_name(m) << " width " << ww;
        }
    }
  }
}
