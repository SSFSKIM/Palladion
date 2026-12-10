// HalfEncode: the production half encodes over every finite float and both infinities, against the
// CPU's integer encodes (C1 FD10, Rounding). Tier 1's f2h (shaders/tier1/half16.slang) is compared
// with detail::half_bits, Tier 0's (shaders/tier0/half.slang) with tier0::to_half.
//
// Reported, not gated: it prints what differs (a count, the first inputs, and how many of them are
// half subnormals the device flushed, which tier1_card.slang's cardLayerKept depends on) and writes
// the report to $PALLADION_ARTIFACTS, and fails nothing on a mismatch. Tier 0's encode is gated
// elsewhere, by tier0-gpu's mirror row and tier0-xbackend.
//
// It runs only inside a gate job (PALLADION_GATE_HOST set) on a machine that sets no GPU load limit:
// the gate's GPU hosts are the mini and the L4, and the owner's MacBook, which drives a display, sets
// PALLADION_LOAD_CEILING in its machine.env (tools/env), so a gate role taken there with `--as`
// still skips it. Elsewhere it skips. A NaN is
// outside the rule (clamp and min are undefined on one in SPIR-V), so NaN inputs are not compared.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../src/internal.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/rhi/rhi.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace rhi = palladion::rhi;
namespace t1s = palladion::render::tier1::shaders;

namespace {

constexpr uint32_t kGroupsX = 4096, kGroupSize = 64;                 // tier1_half_encode_check.slang
constexpr uint32_t kRowThreads = kGroupsX * kGroupSize;
constexpr uint32_t kChunkWords = 1u << 25;                           // two inputs a word: 2^26 inputs a dispatch
constexpr uint32_t kChunks = uint32_t((uint64_t(1) << 32) / (2ull * kChunkWords));
constexpr uint64_t kChunkBytes = uint64_t(kChunkWords) * 4;

bool is_nan(uint32_t x) { return (x & 0x7F800000u) == 0x7F800000u && (x & 0x7FFFFFu) != 0; }

struct Report {
  std::string name;
  uint64_t compared = 0, mismatched = 0, flushed = 0;  // flushed: the rule gives a non-zero subnormal, the device ±0
  std::vector<std::pair<uint32_t, std::pair<uint16_t, uint16_t>>> first;  // input bits, (want, got)
  double seconds = 0;
};

class HalfEncode : public ::testing::Test {
 protected:
  void SetUp() override {
    if (!std::getenv("PALLADION_GATE_HOST"))
      GTEST_SKIP() << "runs only inside a gate job (PALLADION_GATE_HOST): the exhaustive encode runs on the gate's GPU hosts";
    if (std::getenv("PALLADION_LOAD_CEILING"))
      GTEST_SKIP() << "not on a machine with a GPU load limit (PALLADION_LOAD_CEILING, machine.env): it drives a display";
#if defined(__APPLE__)
    const rhi::Backend b = rhi::Backend::Metal;
#else
    const rhi::Backend b = rhi::Backend::Vulkan;
#endif
    rhi::DeviceOptions o;
    o.validation = false;  // 2^32 inputs; the module is the production encode, validated in every frame test
    dev_ = rhi::createDevice(b, o);
    if (!dev_) {
      const char* v = std::getenv("PALLADION_REQUIRE_GPU");
      if (v && std::string(v) == "1") FAIL() << "no " << rhi::backendName(b) << " device, and PALLADION_REQUIRE_GPU=1";
      GTEST_SKIP() << "no " << rhi::backendName(b) << " device";
    }
  }
  void TearDown() override {
    if (dev_) EXPECT_EQ(dev_->errorCount(), 0u);
  }

  // Every input through `entry`, each chunk compared on the CPU with `rule` while the GPU runs the next.
  Report run(const char* entry, const char* name, uint16_t (*rule)(float)) {
    rhi::Device& d = *dev_;
    Report r;
    r.name = name;
    const auto start = std::chrono::steady_clock::now();
    rhi::ShaderModule* m = rhi::createShaderModule(d, t1s::tier1_half_encode_check());
    rhi::BindGroupLayout* layout = rhi::createBindGroupLayout(d, t1s::tier1_half_encode_check(), 0);
    EXPECT_TRUE(m && layout);
    if (!m || !layout) {
      if (layout) d.destroy(layout);
      if (m) d.destroy(m);
      return r;
    }
    rhi::BindGroupLayout* layouts[] = {layout};
    rhi::ComputePipelineDesc pd;
    pd.compute = {m, entry};
    pd.bindGroupLayouts = layouts;
    pd.label = "test.half_encode";
    rhi::ComputePipeline* pipe = d.createComputePipeline(pd);
    EXPECT_TRUE(pipe);
    if (!pipe) {
      d.destroy(layout);
      d.destroy(m);
      return r;
    }
    rhi::Buffer* out[2] = {};
    rhi::Buffer* base[2] = {};
    rhi::Buffer* rb[2] = {};
    rhi::BindGroup* group[2] = {};
    for (int k = 0; k < 2; ++k) {
      out[k] = d.createBuffer({kChunkBytes, rhi::kBufStorage | rhi::kBufCopySrc, "test.half_encode.out"});
      base[k] = d.createBuffer({16, rhi::kBufStorage | rhi::kBufCopyDst, "test.half_encode.base"});
      rb[k] = d.createBuffer({kChunkBytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.half_encode.read"});
      const rhi::BindGroupEntry entries[] = {{0, out[k]}, {1, base[k]}};
      if (out[k] && base[k] && rb[k]) group[k] = d.createBindGroup({layout, std::span(entries, 2), "test.half_encode"});
    }
    auto release = [&] {
      for (int k = 0; k < 2; ++k) {
        if (group[k]) d.destroy(group[k]);
        if (rb[k]) d.destroy(rb[k]);
        if (base[k]) d.destroy(base[k]);
        if (out[k]) d.destroy(out[k]);
      }
      d.destroy(pipe);
      d.destroy(layout);
      d.destroy(m);
    };
    if (!group[0] || !group[1]) {
      ADD_FAILURE() << name << ": the probe's buffers or bind groups could not be made";
      release();
      return r;
    }
    auto submit = [&](uint32_t c) {
      const int k = int(c % 2);
      const uint32_t first = uint32_t(uint64_t(c) * 2 * kChunkWords);
      d.writeBuffer(base[k], 0, &first, 4);
      rhi::CommandEncoder* e = d.beginCommands();
      rhi::BindGroup* groups[] = {group[k]};
      rhi::ComputePass* p = e->beginComputePass({groups, "test.half_encode"});
      p->setPipeline(pipe);
      p->setBindGroup(0, group[k]);
      p->dispatch(kGroupsX, kChunkWords / kRowThreads);
      p->end();
      e->copyBufferToBuffer(out[k], 0, rb[k], 0, kChunkBytes);
      return d.submit(e);
    };
    const unsigned threads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    std::vector<Report> part(threads);
    rhi::SubmitSerial pending = submit(0);
    for (uint32_t c = 0; c < kChunks; ++c) {
      d.wait(pending);
      if (c + 1 < kChunks) pending = submit(c + 1);
      const uint32_t* got = static_cast<const uint32_t*>(d.mapRead(rb[c % 2]));
      if (!got) {
        ADD_FAILURE() << name << ": chunk " << c << "'s readback could not be mapped";
        if (c + 1 < kChunks) d.wait(pending);
        release();
        return r;
      }
      const uint32_t first = uint32_t(uint64_t(c) * 2 * kChunkWords);
      std::vector<std::thread> pool;
      for (unsigned t = 0; t < threads; ++t)
        pool.emplace_back([&, t] {
          Report& p = part[t];
          const uint32_t lo = uint32_t(uint64_t(kChunkWords) * t / threads), hi = uint32_t(uint64_t(kChunkWords) * (t + 1) / threads);
          for (uint32_t w = lo; w < hi; ++w)
            for (uint32_t k = 0; k < 2; ++k) {
              const uint32_t x = first + 2 * w + k;
              if (is_nan(x)) continue;
              ++p.compared;
              const uint16_t want = rule(std::bit_cast<float>(x)), have = uint16_t(got[w] >> (16 * k));
              if (want == have) continue;
              ++p.mismatched;
              p.flushed += (want & 0x7C00u) == 0 && (want & 0x3FFu) != 0 && (have & 0x7FFFu) == 0;
              if (p.first.size() < 8) p.first.push_back({x, {want, have}});
            }
        });
      for (std::thread& t : pool) t.join();
    }
    for (const Report& p : part) {
      r.compared += p.compared;
      r.mismatched += p.mismatched;
      r.flushed += p.flushed;
      r.first.insert(r.first.end(), p.first.begin(), p.first.end());
    }
    std::sort(r.first.begin(), r.first.end());  // the lowest inputs first, whichever worker met them
    if (r.first.size() > 8) r.first.resize(8);
    release();
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return r;
  }

  // Printed and written to the artifacts; fails nothing on a mismatch (FD10: reported, not gated).
  void report(const Report& r) {
    std::string line = "HalfEncode " + r.name + " on " + dev_->caps().adapter + " (driver " + dev_->caps().driverVersion + ")" + ": " + std::to_string(r.compared) +
                       " inputs, " + std::to_string(r.mismatched) + " differ from the rule (" + std::to_string(r.flushed) +
                       " subnormals flushed), " + std::to_string(r.seconds) + " s";
    for (const auto& [x, wh] : r.first) {
      char b[64];
      std::snprintf(b, sizeof b, "; %08x: rule %04x device %04x", x, wh.first, wh.second);
      line += b;
    }
    std::printf("%s\n", line.c_str());
    RecordProperty(r.name + "_mismatched", std::to_string(r.mismatched));
    if (const char* dir = std::getenv("PALLADION_ARTIFACTS")) std::ofstream(std::string(dir) + "/half-encode-" + r.name + ".txt") << line << "\n";
    // The one assertion: every non-NaN input was compared (2^32 - (2^24 - 2)).
    EXPECT_EQ(r.compared, (uint64_t(1) << 32) - ((uint64_t(1) << 24) - 2)) << r.name;
  }

  std::unique_ptr<rhi::Device> dev_;
};

TEST_F(HalfEncode, Tier1EncodeAgainstTheRule) {
  report(run("csHalfEncode", "tier1", &palladion::render::tier1::detail::half_bits));
}

TEST_F(HalfEncode, Tier0EncodeAgainstTheRule) {
  report(run("csHalfEncodeY5", "tier0", &palladion::render::tier0::to_half));
}

}  // namespace
