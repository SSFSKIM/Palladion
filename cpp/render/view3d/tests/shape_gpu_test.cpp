// Motion of a face covering one sample, not the centre. Check what goes to the tile list before filtering.
#include "../src/shutter_step.h"
#include "palladion/scene/moments.h"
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

void edge(bool ways, bool jump = false) {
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
  if (jump) {
    // The pose jumps just before the view, then travels 2 px in two steps. The jump is not
    // the speed of the surface through the shutter's second half.
    std::memcpy(f.to, f.now, sizeof f.to);
    f.ends.end[0][0][3] = -160;
    f.ends.end[1][0][3] = 2;
  }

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
      const ShapePush push{a, now, now, a + offsetof(Face, to), a + offsetof(Face, indices), jump ? 4.f / 3 : 1.f, 1, 0, 0, 0, jump ? 1u : 0u};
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
  } else if (jump) EXPECT_NEAR(sample[0], 4, .01);
  else EXPECT_LE(std::hypot(sample[0], sample[1]), .125f);
  EXPECT_TRUE(testkit::noErrors(*dev));
}
TEST(ShutterShape, TheMotionOfAGrazingFaceIsBoundedByItsCorners) { edge(false); }
TEST(ShutterShape, AStillEdgeStaysPutAtBothEnds) { edge(true); }
TEST(ShutterShape, AChangeOfPoseDoesNotSweepThroughTheSpaceBetween) { edge(false, true); }
// A point five pixels from the pivot. In each view its triangle covers the centre of pixel (1,1).
// The two views must not get the same chord: each turns through its own half of the shutter.
TEST(ShutterShape, TurningCopiesFollowTheSameArcAsAnOrdinaryMesh) {
  using namespace gpu;
  using enum Access;
  PLD_GPU_OPEN(dev, testkit::options());
  if (dev->deviceClass() != DeviceClass::VulkanCore) GTEST_SKIP() << "shutter is registered only on VulkanCore";
  PLD_GPU_COMPARES_KERNEL_BYTES(*dev);
  auto draw = dev->renderPipeline(shape_copies_pipeline());
  auto load = battery::Kernels(*dev).compute(battery::msaa(), "csLoadColor");
  ASSERT_TRUE(draw && load);
  struct FaceOfCopy {
    DrawEnds ends{};
    abi::Place places[2]{};
    ShapeMesh mesh{};
    abi::Chunk chunk{};
    float points[3][6]{{2, -3, .5f}, {8, -3, .5f}, {5, 3, .5f}};
    U indices[3]{0, 1, 2};
  };
  gpu::testing::Builder b;
  const U input = b.recorded(sizeof(FaceOfCopy)), result = b.readback(16);
  const U color = b.texture(kTexColorTarget | kTexSampled, Format::RGBA16Float, 4, 4);
  const U depth = b.texture(kTexDepthTarget, Format::Depth32Float, 4, 4);
  b.slot(color).texture.samples = b.slot(depth).texture.samples = 4;
  b.render({{input, Read, kStageVertex}, {color, Write, kStageColorTarget}, {depth, Write, kStageDepthTarget}});
  b.compute({{result, Write, kStageCompute}, {color, Read, kStageCompute}});
  const auto g = b.build();
  for (const int degrees : {10, 60, 150})
    for (const U view : {0u, 1u}) {
      SCOPED_TRACE(degrees);
      SCOPED_TRACE(view);
      const double angle = degrees * std::acos(-1.) / 180;
      FaceOfCopy f;
      f.ends.extent = 4 | (4 << 16);
      auto& clip = f.ends.clip;
      clip[0] = .5f, clip[5] = -.5f, clip[10] = clip[13] = clip[15] = 1, clip[12] = -1;
      for (auto& e : f.ends.end) e[0][0] = e[1][1] = e[2][3] = e[3][2] = 1;
      f.chunk.triangles = 1, f.chunk.places = kFlagDoubleSided;
      scene::Between::Place model[2]{};
      for (U k = 0; k < 2; ++k) {
        const double t = (double(k) - view) * angle;
        const double c = std::cos(t), s = std::sin(t);
        model[k] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, -3.5, 1.5, 0, 1};
        for (U j = 0; j < 9; ++j) f.places[k].turn[j] = float(model[k][j / 3 * 4 + j % 3]);
        f.places[k].high[0] = -3.5f, f.places[k].high[1] = 1.5f;
      }
      const auto out = battery::runGraph(*dev, g, [&](List& l, U pass, Frame&) {
        if (!pass) {
          const Attachment targets[] = {{.use = 1}, {.use = 2}};
          auto* e = l.render(pass, targets);
          if (!e) return false;
          const Address a = e->address(0), first = a + offsetof(FaceOfCopy, places);
          f.mesh = {a + offsetof(FaceOfCopy, points), a + offsetof(FaceOfCopy, points), a + offsetof(FaceOfCopy, points), a + offsetof(FaceOfCopy, indices)};
          std::memcpy(e->stream(0).data(), &f, sizeof f);
          const ShapeCopiesPush push{a, a + offsetof(FaceOfCopy, chunk), a + offsetof(FaceOfCopy, mesh),
                                     first + view * sizeof(abi::Place), first, first + sizeof(abi::Place), 0, 1, 1, 0, view ? -.5f : .5f, 0};
          e->draw(draw.get(), &push, sizeof push, 3);
          e->end();
        } else {
          auto* e = l.compute(pass);
          if (!e) return false;
          using Block = battery::push::msaa::gMsaa;
          Address probe[Block::size / sizeof(Address)]{};
          probe[Block::offset::dst / sizeof(Address)] = e->address(0);
          probe[Block::offset::color / sizeof(Address)] = e->handle(1);
          e->dispatch(load.get(), probe, sizeof probe, 1);
          e->end();
        }
        return true;
      }, {result});
      ASSERT_EQ(out.size(), 1u);
      float sample[4]{};
      std::memcpy(sample, out[0].data(), sizeof sample);
      const scene::Between turn(model[0], model[1]);
      const auto from = turn.at(8 * view), to = turn.at(8 * view + 8);
      for (U j = 0; j < 2; ++j) EXPECT_NEAR(sample[j], 5 * (to[j] - from[j]), .01);
      // Integrate the point's velocity over this view's span independently of the two transforms.
      double dx = 0, dy = 0;
      for (int i = 0; i < 128; ++i) {
        const double t = angle * ((i + .5) / 128 - .5);
        dx -= 5 * angle * std::sin(t) / 128, dy += 5 * angle * std::cos(t) / 128;
      }
      EXPECT_NEAR(sample[0], dx, .01);
      EXPECT_NEAR(sample[1], dy, .01);
    }
  EXPECT_TRUE(testkit::noErrors(*dev));
}
}  // namespace
}  // namespace palladion::render::view3d::shutter_step
