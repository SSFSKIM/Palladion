// W-3d through the frame pipeline on this host's backend, under its validation with zero errors:
// derived synchronisation bit-identical to oracle mode, and on Metal the tile variant within one
// code of abuf_px_cs with the same entity buffer (FD15's rows for variants and for same-host
// identity), on two frames at a small size.
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

#include "closedform_render.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/frame/frame.h"
#include "palladion/render/tier1/tier1.h"
#include "palladion/rhi/rhi.h"

namespace fr = palladion::render::frame;
namespace rhi = palladion::rhi;
namespace w3d = palladion::perf::w3d;
using palladion::ir::Hash;

namespace {

rhi::Backend host_backend() {
#ifdef __APPLE__
  return rhi::Backend::Metal;
#else
  return rhi::Backend::Vulkan;
#endif
}

std::unique_ptr<rhi::Device> device(rhi::SyncMode sync) {
  rhi::DeviceOptions o;
  o.validation = true;
  o.sync = sync;
  o.onError = [](const char* m) { ADD_FAILURE() << "backend error: " << m; };
  return rhi::createDevice(host_backend(), o);
}

fr::CpuFrame render(rhi::Device& dev, const w3d::Workload& w, uint32_t frame, std::string_view variant) {
  fr::FrameRenderer r(dev, fr::testing::resolve(w.preset(320, 180), dev.caps(), variant), {});
  const std::vector<uint8_t> snap = w.snapshot(frame);
  fr::FrameInput in;
  in.snapshot = snap;
  const auto* res = &w.resources();
  in.resources = [res](const Hash& h) -> std::span<const uint8_t> {
    auto it = res->find(h);
    return it == res->end() ? std::span<const uint8_t>() : std::span<const uint8_t>(it->second);
  };
  in.entity = true;
  // Metal reports a GPU error only when its feedback is drained (errorCount, device_mtl.mm), so each
  // render and read is looked after, by the frame and variant (the caller's SCOPED_TRACE).
  uint32_t seen = dev.errorCount();
  const fr::FrameOutput out = r.render(in);
  EXPECT_EQ(dev.errorCount(), seen) << "device error(s) new after the render";
  seen = dev.errorCount();
  fr::CpuFrame f = r.read(out);
  EXPECT_EQ(dev.errorCount(), seen) << "device error(s) new after the read";
  return f;
}

}  // namespace

TEST(W3dGpu, DerivedMatchesOracleAndTheVariantsAgree) {
  auto dev = device(rhi::SyncMode::Derived), oracle = device(rhi::SyncMode::Oracle);
  if (!dev || !oracle) {
    if (std::getenv("PALLADION_REQUIRE_GPU")) FAIL() << "no device";
    GTEST_SKIP() << "no device";
  }
  ASSERT_TRUE(dev->caps().validation) << "validation is not active";
  w3d::Options o;
  o.frames = 40;
  const w3d::Workload w(o);
  for (uint32_t f : {0u, 37u}) {
    const std::string frame = "frame " + std::to_string(f);
    const fr::CpuFrame a = [&] {
      SCOPED_TRACE(frame + ", abuf_px_cs");
      return render(*dev, w, f, palladion::render::tier1::kAbufPxCs);
    }();
    const fr::CpuFrame b = [&] {
      SCOPED_TRACE(frame + ", abuf_px_cs, oracle mode");
      return render(*oracle, w, f, palladion::render::tier1::kAbufPxCs);
    }();
    EXPECT_EQ(a.rgba8, b.rgba8) << "frame " << f << ": derived against oracle";
    EXPECT_EQ(a.entity, b.entity) << "frame " << f;
    if (host_backend() != rhi::Backend::Metal) continue;
    const fr::CpuFrame t = [&] {
      SCOPED_TRACE(frame + ", tile");
      return render(*dev, w, f, palladion::render::tier1::kTile);
    }();
    int most = 0;
    for (size_t i = 0; i < a.rgba8.size(); ++i) most = std::max(most, std::abs(int(a.rgba8[i]) - int(t.rgba8[i])));
    EXPECT_LE(most, 1) << "frame " << f << ": tile against abuf_px_cs";
    EXPECT_EQ(a.entity, t.entity) << "frame " << f << ": tile against abuf_px_cs";
    std::printf("[ w3d ] frame %u: tile against abuf_px_cs, largest difference %d code(s)\n", f, most);
  }
  EXPECT_EQ(dev->errorCount(), 0u);
  EXPECT_EQ(oracle->errorCount(), 0u);
}
