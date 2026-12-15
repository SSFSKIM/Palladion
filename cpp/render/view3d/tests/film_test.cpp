// Film boundary probe, not a raster preset. Two shutter steps, one pixel,
// a moving opaque white stroke and a half-opaque lit surface over black.
// Production Tier 0 does the actual path coverage and overlay composition.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "../../tier0/tests/scene.h"

namespace {
using namespace palladion::render::tier0;

SamplePattern pattern(bool wide) {
  auto p = standard_4x();
  std::vector<SamplePosition> positions(p.begin(), p.end());
  if (wide) positions.insert(positions.end(), {{1.f / 16, 11.f / 16}, {5.f / 16, 15.f / 16},
                                               {9.f / 16, 3.f / 16}, {13.f / 16, 7.f / 16}});
  return make_pattern(positions);
}

struct Label {
  std::vector<float> rgba, points;
  bool operator==(const Label&) const = default;
};

Label stroke(const SamplePattern& p, float x) {
  if (p.bits.empty() || p.bits.size() % 4 || p.positions.size() != p.bits.size())
    throw std::invalid_argument("probe needs whole point packets");
  tier0_test::Scene scene(1, 1);
  x -= 1.f / 256;  // Keep edges off exact sample ties.
  scene.add(tier0_test::polygon({{x, 0}, {x + .125f, 0}, {x + .125f, 1}, {x, 1}}), {1, 1, 1, 1});
  ThreadPool pool(1);
  StripBuffer strips;
  SamplePattern packet = p;
  packet.positions.resize(4);
  packet.bits.resize(4);
  StripBuilder(pool).build(scene.list, {Mode::Mask64, 8, &packet}, strips);
  // Every partial edge has the full coverage mask in Mask64. Extract
  // successive point packets from that one build. This is NOT valid for
  // ALPHA commands, whose point coverage was fixed at build time.
  Label result;
  for (size_t base = 0; base < p.bits.size(); base += 4) {
    strips.sample_bits = 0;
    for (size_t k = 0; k < 4; ++k) {
      const auto i = base + k;
      strips.sample_bits |= uint32_t(p.bits[i]) << (8 * k);
      strips.positions[k] = p.positions[i];
    }
    Overlay o;
    resolve(strips, pool, o);
    if (!base) result.rgba = o.rgba;
    EXPECT_EQ(o.rgba, result.rgba);
    for (size_t k = 0; k < 4; ++k)
      result.points.push_back(o.alpha_at[k]);
  }
  return result;
}

// Scalar reference for this shot only. One lit hit per step; its
// index is in the film pattern, not the overlay's 64-row mask.
struct Hit {
  size_t index;
  double radiance;
};

double enc(double x) {
  return x <= .0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - .055;
}

double dec(double e) {
  return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4);
}

int expose(const std::array<Label, 2>& steps, Hit first, Hit second) {
  const Hit hits[] = {first, second};
  double linear = 0, weight = 0, light = 0;
  size_t count = 0;
  for (size_t i = 0; i < steps.size(); ++i) {
    const auto& label = steps[i];
    double total = 0;
    for (float a : label.points) total += 1 - a;
    const double q = total ? (1 - label.points.at(hits[i].index)) / total : 1. / label.points.size();
    weight += q * .5;
    light += q * .5 * hits[i].radiance;
    ++count;
    if (i + 1 < steps.size() && label == steps[i + 1]) continue;
    const double x = weight ? light / weight : 0;
    const double mapped = std::min(1., x * (1 + x / 16) / (1 + x));
    const double back = weight / count * mapped;
    linear += count * dec(label.rgba[0] + (1 - label.rgba[3]) * enc(back));
    count = 0;
    weight = light = 0;
  }
  return int(std::floor(255 * enc(linear / steps.size()) + .5));
}

TEST(FilmBoundary, CoverageAndBackdropStayPairedAtEveryPointAndShutterStep) {
  const auto four = pattern(false);
  const auto a = stroke(four, 0), b = stroke(four, .25f);
  EXPECT_EQ(a, b);
  EXPECT_EQ(a.points, std::vector<float>(4, 0));
  // Move the stroke onto two of the standard positions instead.
  const auto c = stroke(four, .0625f), d = stroke(four, .3125f);
  EXPECT_EQ(expose({c, d}, {2, 4}, {0, 4}), 32);
  EXPECT_EQ(expose({c, d}, {0, 4}, {2, 4}), 131);

  const auto eight = pattern(true);
  // A single stroke straddles both packets. Neither may replace the other.
  EXPECT_EQ(stroke(eight, .0625f).points, (std::vector<float>{0, 0, 1, 0, 1, 0, 0, 0}));
  const auto left = stroke(eight, 0), right = stroke(eight, .25f);
  EXPECT_EQ(left.rgba, std::vector<float>(4, .125f));
  EXPECT_EQ(right.rgba, left.rgba);
  EXPECT_EQ(left.points, (std::vector<float>{0, 0, 0, 0, 1, 0, 0, 0}));
  EXPECT_EQ(right.points, (std::vector<float>{0, 0, 0, 0, 0, 1, 0, 0}));
  // The true area is unchanged. Hiding the lit sample at each step
  // leaves only the white stroke. Swapping the hits exposes both.
  EXPECT_EQ(expose({left, right}, {4, 4}, {5, 4}), 32);
  EXPECT_EQ(expose({left, right}, {5, 4}, {4, 4}), 98);
  // Even when the two point-weighted terms are individually correct,
  // combining them before tone mapping changes the result. One step
  // emits only the stroke; the other exposes radiance 4 at weight 1/14.
  EXPECT_EQ(expose({left, right}, {5, 0}, {4, 4}), 74);
  // A real hold has one run: tone map the pooled radiance (2) once.
  EXPECT_EQ(expose({left, left}, {5, 0}, {5, 4}), 89);
}
}  // namespace
