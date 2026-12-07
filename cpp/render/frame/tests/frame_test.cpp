// The frame pipeline's CPU-side contract: the view-transform table, K6's diagnostic codes, and K6's
// closed-form fixtures (valid snapshots, expectations that say what their summaries say).
#include <gtest/gtest.h>

#include <cmath>
#include <set>
#include <string>

#include "palladion/ir/diagnostics.h"
#include "palladion/reference/closedform.h"
#include "palladion/render/frame/view_transform.h"

namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

const cf::Fixture& fixture(const std::string& name) {
  for (const cf::Fixture& f : cf::fixtures())
    if (f.name == name) return f;
  throw std::runtime_error("no fixture " + name);
}

int code_of(double linear) { return int(std::floor(255.0 * cf::srgb_encode(std::clamp(linear, 0.0, 1.0)) + 0.5)); }

}  // namespace

TEST(ViewTransforms, TheTableHoldsTheOneFormulaEntryOfK6a) {
  ASSERT_EQ(fr::view_transforms().size(), 1u);
  const fr::ViewTransformEntry* e = fr::find_view_transform("test:reinhard-w4");
  ASSERT_NE(e, nullptr);
  EXPECT_EQ(e->kind, fr::ViewTransformKind::Formula);
  EXPECT_EQ(fr::find_view_transform("AgX"), nullptr);
  EXPECT_EQ(fr::reinhard_w4(4.0), 1.0);
  EXPECT_EQ(fr::reinhard_w4(2.0), 0.75);
  EXPECT_EQ(fr::reinhard_w4(0.0), 0.0);
  EXPECT_EQ(fr::reinhard_w4(100.0), 1.0);
}

TEST(Diagnostics, EveryCodeTheFramePipelineRaisesIsRegistered) {
  for (const char* c : {"FRAME_VIEW_TRANSFORM_UNAVAILABLE", "FRAME_OUTPUT_TRANSFORM_UNAVAILABLE", "FRAME_SAMPLES_UNSUPPORTED",
                        "FRAME_VARIANT_UNAVAILABLE", "FRAME_OVERLAY_INVALID", "FRAME_OVERLAY_TOO_LARGE",
                        "TIER1_KERNEL_GEOMETRY_UNSUPPORTED", "TIER1_CARD_UNSUPPORTED", "TIER1_LIGHTS_EXCEEDED",
                        "TIER1_DRAWS_EXCEEDED", "TIER1_RESOURCE_INVALID", "TIER1_POOL_EXHAUSTED", "SNAPSHOT_INVALID"}) {
    const auto* code = palladion::ir::find_diagnostic_code(c);
    ASSERT_NE(code, nullptr) << c;
    EXPECT_EQ(code->severity, palladion::ir::Severity::Error) << c;
  }
}

TEST(K6Fixtures, AreRegisteredAndPassTheRunnersOwnChecks) {
  std::set<std::string> mine;
  for (const cf::Fixture& f : cf::fixtures())
    if (f.name.rfind("k6-", 0) == 0) mine.insert(f.name);
  EXPECT_EQ(mine, (std::set<std::string>{"k6-grey-card", "k6-half-white-over-background", "k6-half-white-over-surface",
                                         "k6-partial-coverage"}));
  for (const std::string& n : mine) {
    const cf::Fixture& f = fixture(n);
    const cf::Built b = f.build();
    const cf::Result r = cf::prepare(f, b);
    EXPECT_TRUE(r.error.empty()) << n << ": " << r.error;
  }
}

TEST(K6Fixtures, HalfOpacityWhiteIsCode128OverTheBackgroundAndOverABlackSurface) {
  for (const char* n : {"k6-half-white-over-background", "k6-half-white-over-surface"}) {
    const cf::Built b = fixture(n).build();
    for (const cf::Rgb& v : b.expect.linear) ASSERT_EQ(code_of(v[0]), 128) << n;
  }
}

TEST(K6Fixtures, PartialCoverageReadsFD10OverTheBackgroundAndTM2OverAWall) {
  const cf::Built b = fixture("k6-partial-coverage").build();
  const uint32_t W = b.expect.width, H = b.expect.height;
  const cf::Rgb bg = b.expect.linear[size_t(H - 1) * W + 0], wall = b.expect.linear[size_t(H - 1) * W + W - 1];
  EXPECT_NEAR(bg[0], 0.5 + 0.5 * cf::srgb_decode(0.5), 1e-6);  // c TM(R / c) + (1 - c) dec(background)
  EXPECT_NEAR(wall[0], 0.75, 1e-6);                             // TM(0.5 x 4 + 0.5 x 0)
}

TEST(K6Fixtures, TheGreyCardLandsOnItsCode) {
  const cf::Built b = fixture("k6-grey-card").build();
  const uint32_t W = b.expect.width, H = b.expect.height;
  const double pi = 3.14159265358979323846;
  // 18% grey at 1000 lux: diffuse 0.96 x 0.18 / pi plus the specular of a head-on dielectric, 0.04 x (1 / pi) x 0.25.
  const double L = (0.96 * 0.18 / pi + 0.04 / pi * 0.25) * 1000.0;
  const double x = L / (1.2 * 64.0);
  const double expected = std::clamp(x * (1 + x / 16) / (1 + x), 0.0, 1.0);
  EXPECT_NEAR(b.expect.linear[size_t(H / 2) * W + W / 2][1], expected, 1e-6);
  EXPECT_EQ(code_of(expected), 179);
  EXPECT_EQ(b.expect.linear[0][0], 0.0);
}
