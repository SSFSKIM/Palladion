// graph-check's arms on the trace device (a CPU test, in unit and unit-sanitize): every arm's graphs plan,
// instantiate, pass L5, record (lists on threads), submit and complete on each class with no refusal and no error, and
// their structure holds (the fused forms taken, the splits and cuts, the roots read back), so the structure is proved
// before a GPU sees it. The trace device runs no kernel: bytes are graph-check's.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "arms.h"
#include "exact.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

class Trace : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  void SetUp() override {
    td_ = gpu::trace::TraceDevice::create(GetParam());
    std::string e;
    gpu::trace::TraceDevice* td = td_.get();
    auto x = make_exec(td->device(), false, [td] { td->completeAll(); }, &e);
    ASSERT_TRUE(x) << e;
    ex_ = std::move(*x);
  }
  void TearDown() override {
    EXPECT_EQ(td_->device().errorCount(), 0u);
    EXPECT_EQ(td_->badFrees(), 0u);
    EXPECT_EQ(td_->lifetimeViolations(), 0u) << td_->lastLifetimeViolation();
    ex_ = {};
  }
  std::unique_ptr<gpu::trace::TraceDevice> td_;
  Exec ex_;
};

TEST_P(Trace, Fusion) { fusion_arm(ex_); }
TEST_P(Trace, Insertion) { insertion_arm(ex_); }
TEST_P(Trace, IdentityGroup) { identity_arm(ex_); }
TEST_P(Trace, Roots) { roots_arm(ex_); }
TEST_P(Trace, EntityRule) { entity_arm(ex_); }
TEST_P(Trace, Tuning) { tuning_arm(ex_); }
// The recorded hardware rounding runs its graphs; the trace device runs no kernel, so nothing is compared or printed.
TEST_P(Trace, HardwareRoundingRecorded) {
  const std::string report = hardware_rounding_record(ex_);
  EXPECT_EQ(report, "");  // the trace device runs no kernel: nothing is compared, on either class
}
TEST_P(Trace, TheWholeJobRuns) { EXPECT_FALSE(job_captures(ex_).empty()); }

// A frame let go: after a run no frame memory stays charged, so no handle outlived it (the first part's third
// condition).
TEST_P(Trace, EachRunLetsItsFrameGo) {
  const std::uint64_t before = td_->device().frameBudget().used();
  for (const check::Run& r : job_runs()) {
    const Outcome o = execute(ex_, r);
    EXPECT_EQ(o.error, "");
    EXPECT_EQ(td_->device().frameBudget().used(), before) << r.name;
  }
}

// ---- The forms' rounding on the CPU: the oracle (exact.h) -------------------------------------------------------------

float host_half(float x) { return float(static_cast<_Float16>(x)); }  // the host's conversion: round to nearest even
std::uint32_t word(float f) { return std::bit_cast<std::uint32_t>(f); }

// roundHalf's integer steps equal the host's float to half to float conversion on every finite value up to the clamp:
// a dense sweep of both signs, and every value near the subnormal range's two ends.
TEST(Forms, RoundHalfIsRoundToNearestEven) {
  std::uint64_t checked = 0;
  const auto check = [&](std::uint32_t u) {
    for (std::uint32_t sign : {0u, 0x80000000u}) {
      const float x = std::bit_cast<float>(u | sign);
      ASSERT_EQ(word(round_half(x)), word(host_half(x))) << std::hexfloat << x;
      ++checked;
    }
  };
  for (std::uint32_t u = 0; u <= 0x477FE000u; u += 61) check(u);  // up to 65504
  for (std::uint32_t c : {0x33000000u, 0x33800000u, 0x387FC000u, 0x38800000u})  // 2^-25, 2^-24, the subnormal ends
    for (std::uint32_t u = c - 70000; u <= c + 70000; ++u) check(u);
  EXPECT_GT(checked, 30000000u);
}

TEST(Forms, RoundHalfAtItsBoundaries) {
  const auto ldx = [](float m, int e) { return std::ldexp(m, e); };
  EXPECT_EQ(round_half(1.0f + ldx(1, -11)), 1.0f);                 // a tie, down to the even neighbour
  EXPECT_EQ(round_half(1.0f + 3 * ldx(1, -11)), 1.0f + ldx(1, -9));  // a tie, up to the even neighbour
  EXPECT_EQ(round_half(-(1.0f + 3 * ldx(1, -11))), -(1.0f + ldx(1, -9)));
  EXPECT_EQ(round_half(ldx(1023, -24)), ldx(1023, -24));            // the largest subnormal half
  EXPECT_EQ(round_half(ldx(1, -14)), ldx(1, -14));                  // the smallest normal half
  EXPECT_EQ(round_half(ldx(2047, -25)), ldx(1, -14));               // their tie, to the even (normal) one
  EXPECT_EQ(round_half(ldx(1, -24)), ldx(1, -24));                  // the smallest subnormal half
  EXPECT_EQ(word(round_half(ldx(1, -25))), 0u);                     // half of it: a tie, to zero (even)
  EXPECT_EQ(round_half(ldx(3, -26)), ldx(1, -24));                  // above that tie
  EXPECT_EQ(word(round_half(ldx(1, -26))), 0u);                     // below every half
  EXPECT_EQ(word(round_half(-ldx(1, -26))), 0x80000000u);           // keeps its sign: -0
  EXPECT_EQ(word(round_half(std::bit_cast<float>(1u))), 0u);        // a binary32 subnormal
  EXPECT_EQ(word(round_half(0.0f)), 0u);
  EXPECT_EQ(word(round_half(-0.0f)), 0x80000000u);
  // The clamp, a decision: no infinity enters a later pass. 65504 and everything above it give 65504.
  EXPECT_EQ(round_half(65504.0f), 65504.0f);
  EXPECT_EQ(round_half(65519.0f), 65504.0f);
  EXPECT_EQ(round_half(65520.0f), 65504.0f);  // the host's conversion gives infinity here
  EXPECT_EQ(round_half(1e30f), 65504.0f);
  EXPECT_EQ(round_half(-INFINITY), -65504.0f);
}

// ---- Runs A and B (34e3c543b): the explanation of the Vulkan failures, kept as a test --------------------------------

// On both Vulkan executors (NVIDIA on the L4, KosmicKrisp on the mini) the fused kernel's binary16 rounding was the cast
// round trip UnpackHalf2x16(PackHalf2x16(v)), which both drivers dropped (it is in the shipped SPIR-V), while the
// unfused chain's store to the binary16 texture rounded toward zero. The pairing "unfused toward zero, fused none"
// reproduces every count those runs logged, seed by seed; every other pairing misses (exact.h's Half). With the
// integer roundHalf, the fused and unfused chains are the same function: equal by construction.
TEST(Binary16CastDroppedOnVulkan, ReproducesRunsAAndB) {
  const std::uint64_t logged[4][3] = {{65497, 65503, 65462}, {0, 0, 0}, {505, 653, 1153}, {65536, 65536, 65536}};
  std::uint64_t hw8_texels = 0;
  for (std::size_t c = 0; c < chains().size(); ++c) {
    const Chain& ch = chains()[c];
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const auto p = chain_params(ch, seed);
      std::uint64_t words = 0;
      for (std::uint32_t y = 0; y < 128; ++y)
        for (std::uint32_t x = 0; x < 128; ++x) {
          const auto u = chain_texel(ch, p, x, y, seed, Half::TowardZero), f = chain_texel(ch, p, x, y, seed, Half::None);
          bool texel = false;
          for (int i = 0; i < 4; ++i) {
            words += word(u[i]) != word(f[i]);
            texel |= word(u[i]) != word(f[i]);
          }
          if (!ch.hw8.empty()) hw8_texels += texel;  // the 8-bit record's chains: F2, F3, F4
          const auto a = chain_texel(ch, p, x, y, seed), b = chain_texel(ch, p, x, y, seed);
          ASSERT_EQ(std::memcmp(a.data(), b.data(), 16), 0);  // with the fix: one function on both sides
        }
      EXPECT_EQ(words, logged[c][seed - 1]) << ch.fused << " seed " << seed;
    }
  }
  EXPECT_EQ(hw8_texels, 51420u) << "KosmicKrisp's hardware 8-bit record";
  std::uint64_t effect = 0, tuning = 0;
  const Chain tuned{"tuning", {"g.mad.h16", "g.over.f32"}, "", ""};
  const std::array<std::array<float, 8>, 2> tp{link_params("g.mad.h16", 51), link_params("g.over.f32", 52)};
  for (std::uint32_t y = 0; y < 128; ++y)
    for (std::uint32_t x = 0; x < 128; ++x) {
      const auto es = effect_texel(x, y, Half::TowardZero), ef = effect_texel(x, y, Half::None);
      const auto ts = chain_texel(tuned, tp, x, y, 11, Half::TowardZero), tf = chain_texel(tuned, tp, x, y, 11, Half::None);
      for (int i = 0; i < 4; ++i) effect += word(es[i]) != word(ef[i]), tuning += word(ts[i]) != word(tf[i]);
    }
  EXPECT_EQ(effect, 65524u) << "insertion: the effect separate (stored to binary16) against specialised";
  EXPECT_EQ(tuning, 65504u) << "tuning: unfused=1 against the default";
}

// ---- The fusion control's proof: it differs by construction ---------------------------------------------------------

// On every chain and seed the fusion arm runs, the chain with its last multiply operand one ulp off stores at least one
// word that the chain does not, computed with every binary32 operation rounded on its own (exact.cpp): so the control
// can never reach a GPU unable to differ. The counts are printed for the record.
TEST(Control, DiffersByConstructionOnEveryChainAndSeed) {
  for (const Chain& ch : chains())
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const std::uint64_t n = control_differs(ch, seed, 128, 128);
      std::printf("control %s seed %u: %llu of %u words differ\n", ch.fused.c_str(), seed, (unsigned long long)n,
                  128u * 128u * 4u);
      EXPECT_GT(n, 0u) << ch.fused << " seed " << seed;
    }
}

INSTANTIATE_TEST_SUITE_P(Classes, Trace, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(i.param == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"); });

}  // namespace
}  // namespace palladion::graph::check
