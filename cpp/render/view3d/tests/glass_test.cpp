// glass_step.h on the trace device: a node that embeds it is lowered, sized and recorded on both device classes, with one
// judged point for its two views, and its colour by display-linear surfaces takes room only where a frame has them.
#include "glass_frames.h"

namespace palladion::render::view3d::glass_test {
namespace {

TEST(GlassStep, ANodeEmbedsItForTwoViews) {
  const Sheets sheets;
  const Extent x;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    for (const bool linear : {false, true})
      for (const A ns : {0, 400'000}) {
        SCOPED_TRACE(::testing::Message() << int(cls) << " linear " << linear << " dispatch_ns " << ns);
        const auto trace = gpu::trace::TraceDevice::create(cls);
        gpu::Device& d = trace->device();
        const auto reg = registry(x);
        TestStore store(d);
        Shot shot{{{0, 0, 0, 1, 1, .3f, {1, .5f, .2f, .5f}, linear}, {1, 0, -1, 2, 1, 0, {1, 1, 1, 1}, false, true}}, {}};
        Prepared p;
        ASSERT_NO_FATAL_FAILURE(prepare_shot(d, *reg, describe(sheets, shot, x), sheets, store, x, p, ns));
        std::vector<std::uint8_t> out;
        U attempts = 0;
        ASSERT_NO_FATAL_FAILURE(draw(d, trace.get(), x, reg, p, sheets, 0, out, attempts));
        EXPECT_EQ(attempts, 1u);
      }
}

}  // namespace
}  // namespace palladion::render::view3d::glass_test
