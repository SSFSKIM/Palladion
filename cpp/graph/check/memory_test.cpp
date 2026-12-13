// graph-cost's memory arms (memory_arms.h) without a GPU: the plans' schedules on the CPU (banded equal to the whole
// frame, cycled equal to new, distinct equal to same, and a missing halo seen), their shapes, every graph valid, and
// every plan recorded and submitted on the trace device of each class. The lines as the job prints them, with no time.
#include <gtest/gtest.h>

#include <cstdio>
#include <set>

#include "memory_arms.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check::memory {
namespace {

// The CPU's runs: sizes divided by 16 (4K is 240x135), the strip budget with them.
constexpr std::uint32_t kScale = 16;

using Outputs = std::vector<std::vector<std::array<float, 4>>>;

// Empty when equal; else the first differing output and texel.
std::string difference(const Outputs& a, const Outputs& b, std::uint32_t w) {
  if (a.size() != b.size()) return std::to_string(a.size()) + " outputs against " + std::to_string(b.size());
  for (std::size_t o = 0; o < a.size(); ++o) {
    if (a[o].size() != b[o].size()) return "output " + std::to_string(o) + "'s sizes differ";
    for (std::size_t t = 0; t < a[o].size(); ++t)
      if (a[o][t] != b[o][t])
        return "output " + std::to_string(o) + " at (" + std::to_string(t % w) + ", " + std::to_string(t / w) + ")";
  }
  return "";
}

TEST(MemoryArms, TheChainsAndTheBandsFormsWriteTheSameOnTheCpu) {
  for (const Line& l : lines(kScale)) {
    if (l.arm == "first touch") continue;  // its distinct form has twenty outputs: the case below
    const Outputs first = model(l.forms.front());
    for (std::size_t i = 1; i < l.forms.size(); ++i)
      EXPECT_EQ(difference(model(l.forms[i]), first, l.forms[i].w), "")
          << l.arm << " " << l.forms[i].w << "x" << l.forms[i].h << ": " << l.forms[i].form << " against "
          << l.forms.front().form;
  }
}

TEST(MemoryArms, TheDistinctFormsOutputsEachEqualTheSameForms) {
  for (const Line& l : lines_of("first touch", kScale)) {
    const auto same = model(l.forms[0]), distinct = model(l.forms[1]);
    ASSERT_EQ(same.size(), 1u);
    ASSERT_EQ(distinct.size(), kPasses);
    for (const auto& o : distinct) EXPECT_TRUE(o == same[0]) << l.forms[0].w << "x" << l.forms[0].h;
  }
}

// A form's digest is its first output's: the first-touch arm's distinct form (twenty outputs) and its same-buffer form
// (one) compare equal when every output is the same image, and a later output that differs is named.
TEST(MemoryArms, AFormsDigestIsItsFirstOutputsAndALaterDifferenceIsNamed) {
  const std::vector<std::uint8_t> image = {1, 2, 3, 4, 5, 6, 7, 8};
  std::string why;
  const std::uint64_t one = form_digest({image}, &why);
  EXPECT_EQ(why, "");
  std::vector<std::vector<std::uint8_t>> twenty(kPasses, image);
  EXPECT_EQ(form_digest(twenty, &why), one);
  EXPECT_EQ(why, "");
  twenty.back()[3] ^= 1;
  form_digest(twenty, &why);
  EXPECT_EQ(why, "output " + std::to_string(kPasses - 1) + " differs from output 0");
}

// Many thin strips over an odd frame: every strip boundary and both frame edges inside the filter's reach.
TEST(MemoryArms, ThinStripsOverAnOddFrameWriteTheWholeFramesBytes) {
  for (Width x : {Width::H16, Width::F32}) {
    const std::uint64_t per_row = 37 * (16 + 3 * (x == Width::H16 ? 8 : 16));
    const Plan whole = bands(37, 29, x, 0), banded = bands(37, 29, x, per_row * 7);
    EXPECT_EQ(banded.strip_rows, 3u);
    EXPECT_EQ(banded.strips, 10u);
    EXPECT_EQ(difference(model(banded), model(whole), 37), "");
  }
}

// Without the halo (the passes before the filter over the strip's rows alone) the filter reads rows no pass of the
// strip wrote: the CPU's model sees it, so the equalities above are not vacuous.
TEST(MemoryArms, AMissingHaloIsSeen) {
  Plan banded = bands(37, 29, Width::H16, 37 * 40 * 7);
  ASSERT_GT(banded.strips, 1u);
  const auto right = model(banded);
  for (std::size_t i = 0; i < banded.timed.size(); ++i) {
    Step& s = banded.timed[i];
    if (i % kPasses >= kFilterAt) continue;
    const std::uint32_t y0 = std::uint32_t(i / kPasses) * banded.strip_rows;
    s.y0 = y0, s.rows = std::min(banded.h, y0 + banded.strip_rows) - y0;
  }
  EXPECT_NE(difference(model(banded), right, 37), "");
  EXPECT_NE(difference(model(banded), model(bands(37, 29, Width::H16, 0)), 37), "");
}

TEST(MemoryArms, PlansHoldTheirShapes) {
  for (const Line& l : lines()) {
    for (const Plan& p : l.forms) {
      const std::string what = p.arm + " " + std::to_string(p.w) + "x" + std::to_string(p.h) + " " + p.form;
      std::vector<std::uint32_t> rb;
      const gpu::PassGraph g = graph_of(p, &rb);
      EXPECT_EQ(gpu::validate(g), "") << what;
      EXPECT_EQ(rb.size(), p.outputs.size()) << what;
      EXPECT_GT(p.bytes, 0) << what;
      // Every step in range and never reading what it writes.
      for (const Step& s : p.timed) {
        EXPECT_LT(s.out, p.products.size()) << what;
        EXPECT_NE(s.in, s.out) << what;
        EXPECT_LE(s.y0 + s.rows, p.h) << what;
      }
      // New and distinct: no two timed steps write one product.
      if (p.form == "new products" || p.form == "distinct buffers") {
        std::set<std::uint32_t> written;
        for (const Step& s : p.timed) EXPECT_TRUE(written.insert(s.out).second) << what << ": a product written twice";
      }
      if (p.form == "distinct buffers") {
        std::set<std::uint32_t> read;
        for (const Step& s : p.timed) EXPECT_TRUE(read.insert(s.in).second) << what << ": an input read twice";
        EXPECT_EQ(p.before.size(), kPasses) << what << ": every input is written before the first timestamp";
      }
      if (p.form.rfind("cycled over ", 0) == 0)
        EXPECT_EQ(p.products.size(), 2 + std::stoul(p.form.substr(12))) << what;
      if (p.form == "banded") {
        EXPECT_LE(p.strip_set, p.budget) << what;
        EXPECT_GT(p.strips, 1u) << what;
        EXPECT_EQ(p.timed.size(), std::size_t(p.strips) * kPasses) << what;
        // The filter and the passes after it cover every row once; the passes before it each strip's rows and halo.
        std::vector<int> covered(p.h, 0);
        for (std::size_t i = 0; i < p.timed.size(); ++i) {
          const Step& s = p.timed[i];
          const std::uint32_t y0 = std::uint32_t(i / kPasses) * p.strip_rows, y1 = std::min(p.h, y0 + p.strip_rows);
          if (i % kPasses == kFilterAt) {
            for (std::uint32_t y = s.y0; y < s.y0 + s.rows; ++y) ++covered[y];
            EXPECT_EQ(s.op, Op::Filter) << what;
          }
          if (i % kPasses < kFilterAt) {
            EXPECT_EQ(s.y0, y0 >= kRadius ? y0 - kRadius : 0) << what;
            EXPECT_EQ(s.y0 + s.rows, std::min(p.h, y1 + kRadius)) << what;
          } else {
            EXPECT_EQ(s.y0, y0) << what;
            EXPECT_EQ(s.rows, y1 - y0) << what;
          }
        }
        for (std::uint32_t y = 0; y < p.h; ++y) EXPECT_EQ(covered[y], 1) << what << ": row " << y;
      }
    }
  }
}

// The lines as graph-cost prints them, with no time (the GPU's run fills the figures and the digests).
TEST(MemoryArms, LinesWithoutTimes) {
  for (const Line& l : lines()) std::printf("graph-cost trace memory, %s\n", line_text(l, {}, {}).c_str());
  std::fflush(stdout);
}

class MemoryTrace : public ::testing::TestWithParam<gpu::DeviceClass> {};

TEST_P(MemoryTrace, EveryPlanIsRecordedAndSubmitted) {
  auto td = gpu::trace::TraceDevice::create(GetParam());
  gpu::trace::TraceDevice* t = td.get();
  {
    Kernels k = kernels(td->device());
    ASSERT_EQ(k.error, "");
    for (const Line& l : lines(kScale))
      for (const Plan& p : l.forms) {
        const Ran r = run(td->device(), k, p, [t] { t->completeAll(); });
        EXPECT_EQ(r.error, "") << p.arm << " " << p.form;
        ASSERT_EQ(r.outputs.size(), p.outputs.size()) << p.arm << " " << p.form;
        for (std::size_t i = 0; i < r.outputs.size(); ++i)
          EXPECT_EQ(r.outputs[i].size(), std::size_t(p.w) * p.h * texel_bytes(p.products[p.outputs[i]]));
      }
  }
  EXPECT_EQ(td->device().errorCount(), 0u);
  EXPECT_EQ(td->badFrees(), 0u);
  EXPECT_EQ(td->lifetimeViolations(), 0u) << td->lastLifetimeViolation();
}

INSTANTIATE_TEST_SUITE_P(Classes, MemoryTrace, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(i.param == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"); });

}  // namespace
}  // namespace palladion::graph::check::memory
