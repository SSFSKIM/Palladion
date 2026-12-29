// Every pipeline that a daemon can draw with is made on the device, under its validation: the tests that draw make those alone
// that their frames use (graph::Pipelines::begin with no thread for the rest).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include <gtest/gtest.h>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/exec.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/source/setup.h"

namespace palladion::render::source {
namespace {
namespace tk = gpu::testkit;

// The registries of a daemon (cpp/daemon/jobs/src/loop_request.cpp), each made from the one before by one of setup.h's functions,
// so that what they share is made once. A scene's own formulas and shaders are drawn by the tests of those.
TEST(FormsGpu, EveryOneOfADaemonsRegistriesIsMade) {
  PLD_GPU_OPEN(dev, tk::options());
  const bool vulkan = dev->deviceClass() == gpu::DeviceClass::VulkanCore;
  Parts parts;
  parts.overlay = coverage2d::kGroup, parts.rays = dev->facts().rays.enabled;
  auto registry = add_kernels(*make_registry(dev->deviceClass(), parts), std::make_shared<const exprnodes::Package>());
  std::shared_ptr<const graph::Pipelines> made;
  // Of 16 at once the validation takes 25 GB, so whoever starts the suites may say fewer.
  const std::uint32_t threads = std::getenv("PALLADION_WARM_THREADS") ? 0 : std::max(1u, std::thread::hardware_concurrency());
  const auto make = [&](const char* what) {
    ASSERT_TRUE(registry) << what;
    std::string why;
    const auto from = std::chrono::steady_clock::now();
    const auto next = graph::Pipelines::warm(*registry, *dev, made.get(), &why, threads);
    ASSERT_TRUE(next) << what << ": " << why;
    std::printf("[forms] %s: %zu pipelines in %.1f s\n", what, next->created(), std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
    made = next;
    EXPECT_TRUE(tk::noErrors(*dev)) << what;
  };
  ASSERT_NO_FATAL_FAILURE(make("a scene without more"));
  // Any of them may bring nothing of its own to one that has what it needs already, as kept layers don't beside cards.
  struct Further {
    const char* what;
    std::shared_ptr<const graph::RegistrySnapshot> (*add)(const graph::RegistrySnapshot&);
    bool here;
    bool instead = false;  // of the one before it: a registry has only one of the two
  };
  auto before = registry;
  for (const Further& f : {Further{"kept layers", add_kept_layers, vulkan}, {"drawings in the world", add_world, true}, {"drawings on planes", [](const graph::RegistrySnapshot& r) { return add_planes(r); }, true},
                           {"a film's two views", [](const graph::RegistrySnapshot& r) { return add_two_views(r); }, vulkan},
                           {"its one view", [](const graph::RegistrySnapshot& r) { return add_two_views(r, true); }, vulkan, true}, {"all the light", add_all_light, vulkan && parts.rays},
                           {"a finish", add_finish, true}, {"a meter", add_meter, true}, {"coats, sheens and glosses", add_layers, vulkan}}) {
    if (!f.here) continue;
    if (!f.instead) before = registry;
    registry = f.add(*before);
    ASSERT_NO_FATAL_FAILURE(make(f.what));
  }
}

}  // namespace
}  // namespace palladion::render::source
