// The delegate on every backend this host has, under its validation (FD2: zero backend errors).
// Same-host identity rows of FD15 for the path a built package takes: a second process-local
// delegate over a fresh PackageFrames (replay), frames rendered in a shuffled order, derived
// synchronisation against oracle mode, 1, 2 and 3 frames in flight, and the reuse of a run of
// equal frame keys, each against every frame rendered.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>

#include "palladion/render/delegate/delegate.h"
#include "skeleton_package.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace fr = palladion::render::frame;

namespace {

bool require_gpu() {
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  return v && std::string(v) == "1";
}

std::vector<rhi::Backend> backends() {
  const char* only = std::getenv("PLD_DELEGATE_GPU_BACKENDS");
  std::vector<rhi::Backend> out;
  for (rhi::Backend b : rhi::builtBackends())
    if (!only || std::string(only).find(rhi::backendName(b)) != std::string::npos) out.push_back(b);
  return out;
}

bool required(rhi::Backend b) {
#ifdef __APPLE__
  return b == rhi::Backend::Metal && require_gpu();
#else
  return b == rhi::Backend::Vulkan && require_gpu();
#endif
}

std::unique_ptr<rhi::Device> device(rhi::Backend b, rhi::SyncMode sync = rhi::SyncMode::Derived) {
  rhi::DeviceOptions o;
  o.validation = true;
  o.sync = sync;
  o.onError = [](const char* m) { ADD_FAILURE() << "backend error: " << m; };
  return rhi::createDevice(b, o);
}

using Frames = std::map<std::int64_t, std::vector<std::uint8_t>>;

struct Rendered {
  Frames frames;
  dl::RenderStats stats;
};

Rendered render(rhi::Device& dev, const std::vector<std::uint8_t>& package, std::vector<std::int64_t> order,
           std::uint32_t slots, bool reuse, bool entity = true) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
  EXPECT_NE(pkg, nullptr);
  std::string error;
  auto preset = dl::resolve_builtin("preview", dev.caps(), 160, 90, &error);
  EXPECT_TRUE(preset) << error;
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 2;
  dl::RenderDelegate delegate(dev, std::move(*preset), o);
  if (order.empty())
    for (std::int64_t f = 0; f < pkg->frame_count(); ++f) order.push_back(f);
  Rendered run;
  run.stats = dl::render_frames(delegate, *pkg, order, [&](const dl::FrameResult& r) {
    run.frames[r.frame] = r.pixels->rgba8;
  }, entity, reuse);
  return run;
}

TEST(DelegateGpu, SameHostIdentity) {
  const std::vector<std::uint8_t> package = dl::test::skeleton_package();
  for (rhi::Backend b : backends()) {
    SCOPED_TRACE(rhi::backendName(b));
    auto dev = device(b);
    if (!dev) {
      if (required(b)) ADD_FAILURE() << "no " << rhi::backendName(b) << " device";
      continue;
    }
    const Rendered first = render(*dev, package, {}, 0, true);
    ASSERT_EQ(first.frames.size(), 16u);
    // The hold (frames 6-11, and 12, where the fade starts from the held opacity) is rendered
    // once; the slide and the rest of the fade change every frame.
    EXPECT_EQ(first.stats.rendered, 6u + 1u + 3u);
    EXPECT_EQ(first.stats.reused, 6u);
    // Something is drawn, and it moves.
    EXPECT_NE(first.frames.at(0), first.frames.at(5));
    EXPECT_EQ(first.frames.at(6), first.frames.at(11));

    EXPECT_EQ(render(*dev, package, {}, 0, false).frames, first.frames) << "reuse changed a pixel";
    EXPECT_EQ(render(*dev, package, {}, 0, true).frames, first.frames) << "replay differs";
    std::vector<std::int64_t> shuffled;
    for (std::int64_t f = 0; f < 16; ++f) shuffled.push_back(f);
    std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(7));
    EXPECT_EQ(render(*dev, package, shuffled, 0, false).frames, first.frames) << "frame order";
    for (std::uint32_t slots : {1u, 2u, 3u})
      EXPECT_EQ(render(*dev, package, {}, slots, false).frames, first.frames) << slots << " frames in flight";
    auto oracle = device(b, rhi::SyncMode::Oracle);
    ASSERT_NE(oracle, nullptr);
    EXPECT_EQ(render(*oracle, package, {}, 1, false).frames, first.frames) << "derived against oracle mode";
    // The daemon's normal path renders without the entity buffer. On Metal that path trips
    // shader validation in Tier 0's resolve until K6's fix is on trunk (sent to C1), so this
    // checks it on Vulkan only for now.
    if (b == rhi::Backend::Vulkan)
      EXPECT_EQ(render(*dev, package, {}, 0, true, false).frames, first.frames) << "without the entity buffer";
    EXPECT_EQ(dev->errorCount(), 0u);
    EXPECT_EQ(oracle->errorCount(), 0u);
  }
}

}  // namespace
