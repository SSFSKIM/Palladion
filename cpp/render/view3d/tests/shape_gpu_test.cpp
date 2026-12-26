// Motion of a face covering one sample, not the centre. Check what goes to the tile list before filtering.
#include "../src/shutter_step.h"
#include "../../../gpu/tests/battery/battery.h"

namespace palladion::render::view3d::shutter_step {
namespace {
struct Face {
  DrawEnds ends{};
  // In pixels. Only (1.375,1.125) is covered at (1,1), halfway from edge AB to C. The centre lies
  // six and a half times that way. Depth rises from .25 to .75 across the strip.
  float now[3][6]{{0, 1.09375f, .25f}, {4, 1.09375f, .25f}, {1.375f, 1.15625f, .75f}};
  float to[3][6];
  U indices[3]{0, 1, 2};
};

void edge(bool ways) {
  using namespace gpu;
  using enum Access;
  PLD_GPU_OPEN(dev, testkit::options());
  if (dev->deviceClass() != DeviceClass::VulkanCore) GTEST_SKIP() << "shutter is registered only on VulkanCore";
  PLD_GPU_COMPARES_KERNEL_BYTES(*dev);
  Face f;
  std::memcpy(f.to, f.now, sizeof f.to);
  if (!ways) f.to[2][0] += .125f;  // only C moves; for the one-view form the face rests
  f.ends.extent = 4 | (4 << 16);
  auto& clip = f.ends.clip;
  clip[0] = .5f, clip[5] = -.5f, clip[10] = clip[13] = clip[15] = 1, clip[12] = -1;
  for (auto& e : f.ends.end) e[0][0] = e[1][1] = e[2][3] = e[3][2] = 1;

  auto draw = dev->renderPipeline(shape_pipeline(ways));
  auto load = battery::Kernels(*dev).compute(battery::msaa(), "csLoadColor");
  ASSERT_TRUE(draw && load);
  gpu::testing::Builder b;
  const auto input = b.stream(sizeof f), result = b.readback(ways ? 32 : 16);
  const auto texture = [&](bool depth) {
    const U t = b.texture(depth ? kTexDepthTarget : kTexColorTarget | kTexSampled, depth ? Format::Depth32Float : Format::RGBA16Float, 4, 4);
    b.slot(t).texture.samples = 4;
    return t;
  };
  const U color = texture(false), depth = texture(true);
  if (ways) {
    const U other = texture(false);
    b.render({{input, Read, kStageVertex}, {color, Write, kStageColorTarget}, {other, Write, kStageColorTarget}, {depth, Write, kStageDepthTarget}});
    b.compute({{result, Write, kStageCompute}, {color, Read, kStageCompute}, {other, Read, kStageCompute}});
  } else {
    b.render({{input, Read, kStageVertex}, {color, Write, kStageColorTarget}, {depth, Write, kStageDepthTarget}});
    b.compute({{result, Write, kStageCompute}, {color, Read, kStageCompute}});
  }
  const auto g = b.build();
  const auto out = battery::runGraph(*dev, g, [&](List& l, U pass, Frame&) {
    if (!pass) {
      const Attachment targets[] = {{.use = 1}, {.use = 2}, {.use = 3}};
      auto* e = l.render(pass, {targets, ways ? 3u : 2u});
      if (!e) return false;
      const Address a = e->address(0), now = a + offsetof(Face, now);
      const ShapePush push{a, now, now, a + offsetof(Face, to), a + offsetof(Face, indices), 1, 1, 0, 0, 0};
      e->draw(draw.get(), &push, sizeof push, 3);
      e->end();
    } else {
      auto* e = l.compute(pass);
      if (!e) return false;
      // The battery's probe reads pixel (1,1), sample zero.
      using Block = battery::push::msaa::gMsaa;
      for (U i = 0; i < (ways ? 2u : 1u); ++i) {
        Address probe[Block::size / sizeof(Address)]{};
        probe[Block::offset::dst / sizeof(Address)] = e->address(0) + 16 * i;
        probe[Block::offset::color / sizeof(Address)] = e->handle(1 + i);
        e->dispatch(load.get(), probe, sizeof probe, 1);
      }
      e->end();
    }
    return true;
  }, {result}, {}, [&](Frame& frame) { std::memcpy(frame.stream(g.slots[input].key, sizeof f).bytes.data(), &f, sizeof f); });
  ASSERT_EQ(out.size(), 1u);
  ASSERT_EQ(out[0].size(), ways ? 32u : 16u);
  float sample[8]{};
  std::memcpy(sample, out[0].data(), out[0].size());
  const auto* mark = sample + (ways ? 4 : 0);
  ASSERT_EQ(mark[3], 1);
  EXPECT_GE(mark[2], .25f);
  EXPECT_LE(mark[2], .75f);
  if (ways) {
    for (U j = 0; j < 4; ++j) EXPECT_NEAR(sample[j], 0, .001);
    for (U j = 0; j < 2; ++j) EXPECT_NEAR(mark[j], 1, .001);
  } else EXPECT_LE(std::hypot(sample[0], sample[1]), .125f);
  EXPECT_TRUE(testkit::noErrors(*dev));
}
TEST(ShutterShape, TheMotionOfAGrazingFaceIsBoundedByItsCorners) { edge(false); }
TEST(ShutterShape, AStillEdgeStaysPutAtBothEnds) { edge(true); }
}  // namespace
}  // namespace palladion::render::view3d::shutter_step
