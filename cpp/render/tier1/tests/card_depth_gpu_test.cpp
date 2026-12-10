// CardDepthGpu (K6.g): the production card depth (shaders/tier1/tier1_depth.slang, cardPlaneDepth, and
// a sample's depth, sampleDepthAt) on the device, bit for bit the CPU's (internal.h, card_centre_depth)
// at every pixel of a 512 x 512 block of 4K and 640 x 360 frames, for tilted cards under perspective.
// The CPU evaluates the expression in the order the shader writes it, without contraction; the products
// are exact, so a contraction on the device changes nothing, and what this catches is a device or
// compiler that reorders the sums (fast math) or rounds an addition otherwise: a card's layers would
// then no longer be guaranteed the same bits whatever stage computes them. Labelled gpu: the gate's
// gpu-smoke runs it on the mini and the L4.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../src/internal.h"
#include "palladion/rhi/rhi.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace rhi = palladion::rhi;
namespace t1 = palladion::render::tier1::detail;
namespace t1s = palladion::render::tier1::shaders;

namespace {

constexpr uint32_t kBlock = 512;  // tier1_card_depth_check.slang

using M = std::array<double, 16>;  // columns
M mul(const M& a, const M& b) {
  M r{};
  for (int c = 0; c < 4; ++c)
    for (int i = 0; i < 4; ++i)
      for (int k = 0; k < 4; ++k) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k];
  return r;
}
M plane_matrix(double ax, double ay, double tx, double ty, double tz) {
  const double cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay);
  return {cy, 0, -sy, 0, sy * sx, cx, cy * sx, 0, sy * cx, -sx, cy * cx, 0, tx, ty, tz, 1};
}
M perspective(double fov, double aspect, double n, double f) {
  const double t = 1 / std::tan(fov / 2);
  return {t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, n / (f - n), -1, 0, 0, f * n / (f - n), 0};
}

// msaa.slang's standard 4x positions; tier1_depth.slang's sampleDepthAt, in its order.
constexpr float kSx[4] = {0.375f, 0.875f, 0.125f, 0.625f}, kSy[4] = {0.125f, 0.375f, 0.625f, 0.875f};
float sample_depth(float centre, float a, float b, int s) {
  const float z = centre + a * (kSx[s] - 0.5f) + b * (kSy[s] - 0.5f);
  return std::clamp(z, 0.0f, 1.0f);
}

TEST(CardDepthGpu, TheDeviceComputesTheCardDepthBitForBitAsTheCpu) {
#if defined(__APPLE__)
  const rhi::Backend backend = rhi::Backend::Metal;
#else
  const rhi::Backend backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceOptions o;
  o.validation = true;
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(backend, o);
  if (!dev) {
    const char* v = std::getenv("PALLADION_REQUIRE_GPU");
    if (v && std::string(v) == "1") FAIL() << "no " << rhi::backendName(backend) << " device, and PALLADION_REQUIRE_GPU=1";
    GTEST_SKIP() << "no " << rhi::backendName(backend) << " device";
  }
  rhi::Device& d = *dev;
  rhi::ShaderModule* m = rhi::createShaderModule(d, t1s::tier1_card_depth_check());
  rhi::BindGroupLayout* layout = rhi::createBindGroupLayout(d, t1s::tier1_card_depth_check(), 0);
  ASSERT_TRUE(m && layout);
  rhi::BindGroupLayout* layouts[] = {layout};
  rhi::ComputePipelineDesc pd;
  pd.compute = {m, "csCardDepth"};
  pd.bindGroupLayouts = layouts;
  pd.label = "test.card_depth";
  rhi::ComputePipeline* pipe = d.createComputePipeline(pd);
  ASSERT_TRUE(pipe);
  const uint64_t out_bytes = uint64_t(kBlock) * kBlock * 5 * 4;
  rhi::Buffer* out = d.createBuffer({out_bytes, rhi::kBufStorage | rhi::kBufCopySrc, "test.card_depth.out"});
  rhi::Buffer* args = d.createBuffer({80, rhi::kBufStorage | rhi::kBufCopyDst, "test.card_depth.args"});
  rhi::Buffer* rb = d.createBuffer({out_bytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.card_depth.read"});
  ASSERT_TRUE(out && args && rb);
  const rhi::BindGroupEntry entries[] = {{0, out}, {1, args}};
  rhi::BindGroup* group = d.createBindGroup({layout, std::span(entries, 2), "test.card_depth"});
  ASSERT_TRUE(group);

  struct Case {
    const char* name;
    uint32_t W, H;
    double ax, ay, tx, ty, tz;
  };
  const Case cases[] = {{"640x360, the example's tilt", 640, 360, -1.4, 0.6, 0.4, 0.3, -6},
                        {"4K, steep, far corner", 3840, 2160, -1.45, 0.3, 3.6, 2.0, -6},
                        {"4K, steep the other way, far corner", 3840, 2160, 1.35, -1.2, -3.5, -1.9, -5.5},
                        {"4K, slight tilt", 3840, 2160, -0.2, 0.15, 0.1, -0.2, -4}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const M mvp = mul(perspective(0.9, double(c.W) / c.H, 0.1, 100), plane_matrix(c.ax, c.ay, c.tx, c.ty, c.tz));
    float mf[16];
    for (int i = 0; i < 16; ++i) mf[i] = float(mvp[i]);
    const t1::CardPlane q = t1::card_depth_plane(mf, c.W, c.H);
    const std::array<float, 2> sl = t1::card_sample_slopes(q);
    const uint32_t xy = std::bit_cast<uint32_t>(q[10]);
    const uint32_t bw = std::min(kBlock, c.W), bh = std::min(kBlock, c.H);
    const uint32_t x0 = uint32_t(std::clamp<int>(int(xy & 0xFFFFu) - int(bw / 2), 0, int(c.W - bw)));
    const uint32_t y0 = uint32_t(std::clamp<int>(int(xy >> 16) - int(bh / 2), 0, int(c.H - bh)));
    uint32_t a[20] = {};
    std::memcpy(a, q.data(), sizeof q);
    a[16] = c.W, a[17] = c.H, a[18] = x0, a[19] = y0;
    d.writeBuffer(args, 0, a, sizeof a);
    rhi::CommandEncoder* e = d.beginCommands();
    rhi::BindGroup* groups[] = {group};
    rhi::ComputePass* p = e->beginComputePass({groups, "test.card_depth"});
    p->setPipeline(pipe);
    p->setBindGroup(0, group);
    p->dispatch(bw / 8, bh / 8, 1);
    p->end();
    e->copyBufferToBuffer(out, 0, rb, 0, out_bytes);
    d.wait(d.submit(e));
    const uint32_t* got = static_cast<const uint32_t*>(d.mapRead(rb));
    ASSERT_TRUE(got);
    size_t compared = 0, differ = 0, shown = 0;
    for (uint32_t y = 0; y < bh; ++y)
      for (uint32_t x = 0; x < bw; ++x) {
        const int px = int(x0 + x), py = int(y0 + y);
        const float z = t1::card_centre_depth(q, px, py);
        uint32_t want[5] = {std::bit_cast<uint32_t>(z)};
        for (int s = 0; s < 4; ++s) want[1 + s] = std::bit_cast<uint32_t>(sample_depth(z, sl[0], sl[1], s));
        for (int k = 0; k < 5; ++k) {
          const uint32_t g = got[(size_t(y) * kBlock + x) * 5 + size_t(k)];
          ++compared;
          if (g != want[k]) {
            ++differ;
            if (shown++ < 5)
              ADD_FAILURE() << "pixel " << px << "," << py << (k ? " sample " + std::to_string(k - 1) : std::string(" centre")) << ": device "
                            << std::hex << g << ", CPU " << want[k] << std::dec;
          }
        }
      }
    EXPECT_EQ(compared, size_t(bw) * bh * 5);
    EXPECT_EQ(differ, 0u) << "of " << compared << " depths";
  }
  d.destroy(group);
  d.destroy(rb);
  d.destroy(args);
  d.destroy(out);
  d.destroy(pipe);
  d.destroy(layout);
  d.destroy(m);
  EXPECT_EQ(d.errorCount(), 0u);
}

}  // namespace
