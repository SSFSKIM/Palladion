// Recycling a shutter step's private view (C12 N3, Fragment::recyclable): graphs that declare nothing keep their
// instances byte for byte; a declared group is recycled or declined by name (Unit::recycling).
#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;

std::string short_hash(const std::string& s) {
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).hex().substr(0, 16);
}

// ---- Graphs that declare nothing ----------------------------------------------------------------------------------

/// The instance print's hash of graphs that declare nothing, over the stand-ins and the test kinds, on both classes and
/// under the tunings that move the order (lists, stream_steps, band_bytes, dispatch_ns): pinned at bbbb9e64d, before a
/// fragment could declare its main product recyclable. The print holds every slot, pass and list in order, so an equal
/// hash is an equal order, reuse and reservation.
TEST(RecycleUndeclared, InstancePrintsArePinned) {
  struct Case {
    std::string name;
    bool standins;
    std::function<Graph(const RegistrySnapshot&)> make;
    std::uint32_t steps;
  };
  const std::vector<Case> cases{
      {"3d8", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 8)); }, 8},
      {"3d2ids", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 2, true)); }, 2},
      {"3d1", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 1)); }, 1},
      {"three", false, [](const RegistrySnapshot& r) { return three_segments(r); }, 1},
  };
  const std::vector<std::vector<std::pair<std::string, std::uint64_t>>> tunings{
      {},
      {{"lists_per_frame", 4}, {"stream_steps", 1}},
      {{"band_bytes", 1 << 16}, {"lists_per_frame", 2}},
      {{"dispatch_ns", 100'000}},
  };
  std::vector<std::string> got;
  for (const Case& c : cases)
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
      for (std::size_t t = 0; t < tunings.size(); ++t) {
        World w(c.standins, cls);
        const Graph g = c.make(*w.snapshot());
        const ResolvedPreset pr = w.preset(tunings[t], c.steps);
        const Planned p = plan_of(g, pr, w.r);
        ASSERT_TRUE(p.plan) << p.error;
        FixedResolver res(w.td->device(), Answer::Keep);
        const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
        const Instantiated in = instantiate(ctx);
        const std::string print = in.instance ? in.instance->print() : "refused: " + in.error;
        got.push_back(c.name + " " + gpu::className(cls) + " " + std::to_string(t) + " " + short_hash(print));
      }
  const std::vector<std::string> pinned{
    "3d8 vulkan_core 0 a9a1a84a43f8d371",
    "3d8 vulkan_core 1 6050e9102cb0a8f4",
    "3d8 vulkan_core 2 a0f2a28e80eadd49",
    "3d8 vulkan_core 3 a9a1a84a43f8d371",
    "3d8 apple_tile 0 f7534564225ec693",
    "3d8 apple_tile 1 88cab01ada825dda",
    "3d8 apple_tile 2 f7534564225ec693",
    "3d8 apple_tile 3 f7534564225ec693",
    "3d2ids vulkan_core 0 4d917fb35e07e73f",
    "3d2ids vulkan_core 1 30884ef294c7e5d4",
    "3d2ids vulkan_core 2 4d917fb35e07e73f",
    "3d2ids vulkan_core 3 4d917fb35e07e73f",
    "3d2ids apple_tile 0 deafe1a7db18882c",
    "3d2ids apple_tile 1 ec92a17841bae45f",
    "3d2ids apple_tile 2 deafe1a7db18882c",
    "3d2ids apple_tile 3 deafe1a7db18882c",
    "3d1 vulkan_core 0 6b25f086873c4ecf",
    "3d1 vulkan_core 1 372b2860d6438708",
    "3d1 vulkan_core 2 026bea8e9781f659",
    "3d1 vulkan_core 3 6b25f086873c4ecf",
    "3d1 apple_tile 0 9bd738397fa1733a",
    "3d1 apple_tile 1 9caf526642d8335b",
    "3d1 apple_tile 2 0bc75bb292b2cd87",
    "3d1 apple_tile 3 9bd738397fa1733a",
    "three vulkan_core 0 3fb53a68aede4129",
    "three vulkan_core 1 9be691130775b5a4",
    "three vulkan_core 2 caaaba5caa809c08",
    "three vulkan_core 3 3fb53a68aede4129",
    "three apple_tile 0 2a51e848cf4a0e24",
    "three apple_tile 1 6fe8d7e23e265a85",
    "three apple_tile 2 2a51e848cf4a0e24",
    "three apple_tile 3 2a51e848cf4a0e24",
  };
  EXPECT_EQ(got, pinned);
}

}  // namespace
}  // namespace palladion::graph
