// The forms that read a view's raster (raster_outputs.h) on a GPU: for every output kind, at extents that take every
// kernel of it, whole and cut, each writes the bytes that the view, the composite and the output kind write one after
// another on the same device.
#include "palladion/gpu/testkit.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

// The linear plane without what its rows hold past the even width, which is unspecified.
std::vector<std::uint8_t> tight(const std::vector<std::uint8_t>& plane, U width, U height) {
  const loop::Extent e = loop::even_extent(width, height);
  const U pitch = loop::surface_pitch(width);
  std::vector<std::uint8_t> out;
  for (std::size_t at = 0; at + pitch <= plane.size(); at += pitch)
    out.insert(out.end(), plane.begin() + at, plane.begin() + at + e.width);
  EXPECT_EQ(out.size(), std::size_t(e.width) * e.height * 3 / 2);
  return out;
}

// One frame by the form and by the passes it replaces.
struct Pair {
  std::vector<std::uint8_t> chain, fused;
};
void draw(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
          const Meshes& meshes, TestStore& store, const Scene& scene, Ask ask, Pair& out) {
  const auto desc = describe(meshes, scene, ask.width, ask.height);
  for (bool on : {false, true}) {
    ask.fused = on;
    Frame f;
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
    const bool lists = scene.translucent || scene.layers;
    ASSERT_EQ(f.ran().contains((lists ? list_output_id : raster_output_id)(ask.form, d.deviceClass())), on);
    ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, on ? out.fused : out.chain));
  }
  ASSERT_FALSE(out.chain.empty());
  if (ask.form == FusedOutput::Linear)
    for (auto* bytes : {&out.chain, &out.fused}) *bytes = tight(*bytes, ask.width, ask.height);
  ASSERT_EQ(out.fused.size(), out.chain.size());
}
// How many bytes differ, and the most that one does.
::testing::AssertionResult same(const Pair& p) {
  std::size_t differ = 0, first = 0;
  int most = 0;
  for (std::size_t i = p.chain.size(); i-- > 0;)
    if (const int by = std::abs(int(p.chain[i]) - int(p.fused[i]))) ++differ, first = i, most = std::max(most, by);
  if (!differ) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << differ << " of " << p.chain.size() << " bytes differ, by " << most
                                       << " at most, the first at " << first;
}

TEST(RasterOutputsGpu, EveryFormWritesTheBytesOfThePassesItReplaces) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  const Meshes meshes;
  TestStore store(*dev);
  // Whole words, a width of 2 mod 4, padded columns and rows, one block; the last with work for more than one chunk.
  constexpr std::pair<U, U> extents[] = {{256, 144}, {130, 74}, {65, 33}, {2, 2}, {1366, 91}, {1367, 45}};
  struct Look {
    Scene scene;
    const char* transform;
  };
  constexpr Look looks[] = {{{}, "AgX"}, {{.overlay = true}, "AgX"}, {{.empty = true}, "AgX"}, {{.overlay = true}, "test:reinhard-w4"},
                            {{.overlay = true, .formula = true}, "AgX"},
                            // Lists: short ones, then of tens of links, of hundreds and of more than 512 in a few pixels.
                            {{.translucent = true}, "AgX"}, {{.overlay = true, .translucent = true, .layers = 30, .formula = true}, "AgX"},
                            {{.overlay = true, .layers = 900}, "test:reinhard-w4"}};
  for (FusedOutput form : loop::kFusedOutputs) {
    if (form == FusedOutput::Linear && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    const auto reg = registry(form == FusedOutput::Linear);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    const auto tiled = registry(form == FusedOutput::Linear, true, true);
    const auto tiled_pl = Pipelines::warm(*tiled, *dev, nullptr, &why);
    ASSERT_TRUE(tiled_pl) << why;
    U shown = 0;  // frames in which the overlay's or the scene's many colours reach the bytes
    for (const Look& look : looks)
      for (const auto& [width, height] : extents)
        for (A ns : {0, 20'000}) {
          SCOPED_TRACE(std::string(loop::name(form)) + (look.scene.overlay ? " overlay" : "") + (look.scene.empty ? " empty" : "") + (look.scene.formula ? " formula" : "") + " layers " + std::to_string(look.scene.layers) + " " +
                       look.transform + " " + std::to_string(width) + "x" + std::to_string(height) + " dispatch_ns " + std::to_string(ns));
          Pair p;
          ASSERT_NO_FATAL_FAILURE(draw(*dev, reg, pl, meshes, store, look.scene,
                                       {.form = form, .width = width, .height = height, .dispatch_ns = ns,
                                        .links = look.scene.layers ? 128u : 8u, .transform = look.transform}, p));
          EXPECT_TRUE(same(p));
          if (look.scene.overlay) {
            Pair t;
            ASSERT_NO_FATAL_FAILURE(draw(*dev, tiled, tiled_pl, meshes, store, look.scene,
                                         {.form = form, .width = width, .height = height, .dispatch_ns = ns, .transform = look.transform}, t));
            EXPECT_TRUE(same({p.chain, t.fused})) << "from the overlay's tiles";
            EXPECT_TRUE(same({p.chain, t.chain})) << "the chain from the overlay's tiles";
          }
          shown += std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size() > 32;
        }
    EXPECT_GE(shown, 24u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The view's raster module may be compiled otherwise with one target than with the two that the stored view has, and no
// API promises equal positions then. Here a camera moves over triangles smaller than a pixel, so that any vertex put
// elsewhere moves samples.
TEST(RasterOutputsGpu, AMovingCameraOverTrianglesSmallerThanAPixel) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  const bool hardware = dev->facts().executor == gpu::Executor::Hardware;
  const Meshes meshes;
  TestStore store(*dev);
  const auto reg = registry(dev->deviceClass() == gpu::DeviceClass::VulkanCore);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
  ASSERT_TRUE(pl) << why;
  for (const auto& [width, height] : {std::pair{640u, 360u}, {1920u, 1080u}}) {
    if (!hardware && width > 640) continue;
    for (int k = 0; k < (hardware ? 24 : 3); ++k) {
      SCOPED_TRACE(::testing::Message() << width << "x" << height << " camera " << k);
      Pair p;
      const Scene scene{.overlay = k % 2 == 1, .translucent = k % 4 > 1, .hills = true, .camera = .0137f * float(k - 8), .layers = k % 4 == 3 ? 12u : 0u};
      ASSERT_NO_FATAL_FAILURE(draw(*dev, reg, pl, meshes, store, scene, {.width = width, .height = height, .links = 24}, p));
      EXPECT_TRUE(same(p));
      EXPECT_GT(std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size(), 128u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
