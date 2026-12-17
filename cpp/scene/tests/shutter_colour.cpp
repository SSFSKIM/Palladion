// Private diagnostic: folding adjacent pose weights can integrate coverage
// exactly while failing the display integral. Fixed solid ink over black.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>

#include "corpus.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"

namespace palladion::scene::test {
namespace {
namespace t0 = render::tier0;

double decode(double x) {
  return x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4);
}
double code(double l) {
  return 255 * (l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055);
}

// Integral of decode(c*u) from u=0 to 1: pixel crossed by the edge
// at constant speed. The two tails of that pixel's exposure are
// constant. This applies to one edge, not overlapping area masks.
double ramp(double c) {
  if (c <= .04045) return c / (2 * 12.92);
  auto primitive = [](double x) { return 1.055 / 3.4 * std::pow((x + .055) / 1.055, 3.4); };
  return (.04045 * .04045 / (2 * 12.92) + primitive(c) - primitive(.04045)) / c;
}

struct Exposure {
  struct Pixel { double alpha = 0; std::array<double, 3> rgb{}; };
  std::array<Pixel, 128> row{};
  void add(int p, double weight, double alpha, const float* rgb) {
    auto& v = row.at(p);
    v.alpha += weight * alpha;
    for (int k = 0; k < 3; ++k) v.rgb[k] += weight * decode(rgb[k]);
  }
};

struct Error {
  double alpha = 0, peak = 0;
  int different = 0;
};
Error compare(const char* label, const Exposure& ref, const Exposure& candidate) {
  Error e;
  for (int p = 0; p < 128; ++p) {
    auto& a = ref.row[p];
    auto& b = candidate.row[p];
    e.alpha = std::max(e.alpha, std::abs(a.alpha - b.alpha));
    bool different = false;
    for (int k = 0; k < 3; ++k) {
      const double x = code(a.rgb[k]), y = code(b.rgb[k]);
      e.peak = std::max(e.peak, std::abs(x - y));
      different |= std::lround(x) != std::lround(y);
    }
    e.different += different;
  }
  std::printf("%s alpha=%.9g peak=%.9g changed=%d\n", label, e.alpha, e.peak, e.different);
  return e;
}

TEST(ShutterProbe, ExactAreaDoesNotPreserveDecodedEnergy) {
  Package s(30);
  const auto square = s.path(0, unit_square());
  styled(s, square, 0);
  const auto tick = s.b.time() * (30.0 * 256);
  const auto zero = s.b.constant(0);
  // The original f2 and a slower diagnostic with the same spatial path.
  const auto x = max(zero, 1.0 - abs(tick - (512 + 76)) * (1.0 / 3)) +
                 max(zero, 1.0 - abs(tick - (768 + 128)) * (1.0 / 96));
  s.base(square, P::Translation, expr({x.id, zero.id, zero.id}));
  s.t().root = s.frames(4);
  const auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics diag;
  const auto o = OpenedScene::open(built->file, diag);
  ASSERT_TRUE(o) << messages(diag);
  const auto& evaluator = o->evaluator();
  t0::OverlayLists base;
  const auto bytes = evaluator.snapshot(0, 1, diag);
  ASSERT_TRUE(bytes);
  t0::overlay_lists(*flatbuffers::GetRoot<S::FrameSnapshot>(bytes->data()), 128, 72,
                    [&](const S::Hash256& h) {
                      ir::Hash key;
                      std::memcpy(key.bytes.data(), h.bytes()->data(), 32);
                      return evaluator.resource(key).value();
                    }, t0::kFlattenTolerance, base);
  auto& list = base.steps.at(0);
  ASSERT_EQ(list.draws.size(), 1u);
  auto& draw = list.draws.front();
  ASSERT_EQ(draw.transform.e, 64);
  ASSERT_EQ(draw.transform.a, 9);
  ASSERT_EQ(draw.color[3], 1);
  t0::ThreadPool pool(1);
  t0::StripBuilder builder(pool);
  t0::StripBuffer strips;
  t0::Overlay raster;
  for (int f : {2, 3}) {
    const double center = f == 2 ? 76 : 128, radius = f == 2 ? 3 : 96;
    const double move = 2 * radius / 256, cell = move / 9, hold = 1 - move;
    const auto start = evaluator.grid().frame_start(f);
    const auto length = evaluator.grid().frame_start(f + 1) - start;
    Exposure exact, dense, uniform;
    for (int p = 55; p < 82; ++p) {
      const bool swept = p < 64 || p >= 73;
      const double full = p < 64 ? hold + (p - 55) * cell : p < 73 ? 1 : (81 - p) * cell;
      const double partial = swept ? cell : 0;
      exact.row[p].alpha = full + partial * .5;
      for (int k = 0; k < 3; ++k)
        exact.row[p].rgb[k] = full * decode(draw.color[k]) + partial * ramp(draw.color[k]);
    }
    // This package varies only by an x translation. Evaluate that
    // transform at an actual Flick; keep the opening path and paint.
    auto sample = [&](Exposure& out, std::int64_t at, double mass) {
      const auto world = evaluator.evaluate(at).nodes.at(square).world;
      draw.transform.e = 64 + 9 * float(world[12]);
      builder.build(list, {}, strips);
      t0::resolve(strips, pool, raster);
      for (int p = 0; p < 128; ++p) {
        const auto* rgb = &raster.rgba[4 * (36 * 128 + p)];
        out.add(p, mass, rgb[3], rgb);
      }
    };
    auto flick = [&](double t) { return start + std::llround(t * length / 256); };
    for (auto at : evaluator.step_times(f, 8)) sample(uniform, at, 1. / 8);
    sample(dense, start, hold);
    const auto opening = raster;
    constexpr int subdivisions = 9 * 64;
    for (int j = 0; j < subdivisions; ++j) {
      const double offset = (j + .5) * radius / subdivisions;
      for (double sign : {-1., 1.}) sample(dense, flick(center + sign * offset), move / (2 * subdivisions));
    }
    std::printf("frame %d motion=%.8f\n", f, move);
    compare("uniform8", exact, uniform);
    const auto check = compare("dense", exact, dense);
    EXPECT_LT(check.alpha, .0002);
    EXPECT_LT(check.peak, .1);
    // The opening plus known travel should suffice here. Refuse
    // subpixel alignment: a filtered opening is not the source field.
    const auto sweep = [&](const t0::Overlay& plane) -> std::optional<Exposure> {
      // The test scene supplies the proof: one constant ink, black
      // outside the row, known rigid motion and grid-aligned boundaries.
      // Binary stored alpha alone would not prove these conditions.
      std::array<double, 3> solid{}, crossing{};
      for (int k = 0; k < 3; ++k) {
        solid[k] = decode(draw.color[k]);
        crossing[k] = ramp(draw.color[k]);
      }
      // One pixel of travel visits each neighbouring pair in order.
      // Equal endpoints stay constant; either transition sweeps the
      // whole response curve, in one direction or the other.
      auto alpha = [&](int i) { return i < 0 ? 0.f : plane.rgba.at(4 * (36 * 128 + i) + 3); };
      int filled = 0, ramps = 0;
      auto update = [&](int i, int sign) {
        const auto a = alpha(i), b = alpha(i - 1);
        filled += sign * (a == 1 && b == 1);
        ramps += sign * (a != b);
      };
      Exposure out;
      for (int p = 0; p < 128; ++p) {
        const double a = alpha(p);
        if (a != 0 && a != 1) return std::nullopt;
        update(p, 1);
        update(p - 9, -1);
        const double whole = hold * a + filled * cell;
        out.row[p].alpha = whole + ramps * cell / 2;
        for (int k = 0; k < 3; ++k)
          out.row[p].rgb[k] = whole * solid[k] + ramps * cell * crossing[k];
      }
      return out;
    };
    const auto one = sweep(opening);
    ASSERT_TRUE(one);
    const auto fused = compare("one row", exact, *one);
    EXPECT_LT(fused.alpha, 1e-12);
    EXPECT_LT(fused.peak, 1e-4);
    EXPECT_EQ(fused.different, 0);
    Exposure ignored;
    sample(ignored, flick(center - radius + radius / 18), 1);
    ASSERT_GT(raster.rgba[4 * (36 * 128 + 73) + 3], 0);
    ASSERT_LT(raster.rgba[4 * (36 * 128 + 73) + 3], 1);
    EXPECT_FALSE(sweep(raster));
    for (bool separate : {false, true}) {
      Exposure ideal, packed;
      auto pose = [&](double shift, double weight, double time) {
        for (int p = 0; p < 128; ++p) {
          const double a = std::max(0., std::min(p + 1., 73 + shift) - std::max(double(p), 55 + shift));
          float c[3];
          for (int k = 0; k < 3; ++k) c[k] = float(a * draw.color[k]);
          ideal.add(p, weight, a, c);
        }
        sample(packed, flick(time), weight);
      };
      if (separate) {
        pose(0, (center - radius) / 256, 0);
        pose(0, (256 - center - radius) / 256, center + radius);
      }
      // Integrate the ten linear hat functions, then take each
      // neighbouring pair at its centre of mass (cinematic 87cb4d6d1).
      for (int j = 0; j < 9; j += 2) {
        const double a = j == 0 ? cell / 2 + (separate ? 0 : hold) : cell;
        const double b = j == 8 ? cell / 2 : cell;
        const double shift = j + b / (a + b);
        pose(shift, a + b, center - radius + shift * radius / 9);
      }
      const auto geom = compare(separate ? "ideal7" : "ideal5", exact, ideal);
      const auto actual = compare(separate ? "packed7" : "packed5", exact, packed);
      EXPECT_LT(geom.alpha, 1e-12);
      EXPECT_GT(geom.peak, .1);
      EXPECT_GT(actual.peak, .1);
    }
  }
}
}  // namespace
}  // namespace palladion::scene::test
