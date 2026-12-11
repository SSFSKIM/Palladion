// The GPU resolve on every backend this host has, under its validation (FD2: zero errors):
// against the CPU mirror within FD15 (colour within one code, b_s and entity identical) in every
// mode and wide-tile width, identical across widths, Y5 from a snapshot's overlay section with one
// step and with n, and frames in flight under derived synchronisation bit-identical to oracle mode
// (FD7).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/testing.h"
#include "fragment_probes.h"
#include "scene.h"
#include "snapshot_scene.h"

using namespace tier0_test;
namespace rhi = palladion::rhi;

namespace {

bool require_gpu() {
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  return v && std::string(v) == "1";
}

// The backends to test: every one built, or those named in PLD_TIER0_GPU_BACKENDS ("metal",
// "vulkan"; on macOS ctest runs Metal and KosmicKrisp in separate processes).
std::vector<rhi::Backend> backends() {
  const char* only = std::getenv("PLD_TIER0_GPU_BACKENDS");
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

// Y5 of one frame, read back.
struct Readback {
  std::vector<uint32_t> overlay, entity;
};

// The entity buffer is read only when requested; otherwise Readback::entity stays empty.
Readback run(rhi::Device& dev, palladion::render::tier0::GpuResolve& gpu, std::span<const StripBuffer* const> steps,
             bool entity = true) {
  rhi::CommandEncoder* enc = dev.beginCommands();
  GpuOutput out = gpu.record(*enc, 0, steps, entity);
  if (out.steps == 0) {  // an empty overlay: nothing recorded, nothing to read
    dev.wait(dev.submit(enc));
    return {};
  }
  EXPECT_EQ(out.entity != nullptr, entity);
  uint64_t ob = uint64_t(out.steps) * out.width * out.height * kY5RecordBytes, eb = uint64_t(out.width) * out.height * 4;
  rhi::Buffer* ro = dev.createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "test.overlay"});
  rhi::Buffer* re = entity ? dev.createBuffer({eb, rhi::kBufReadback | rhi::kBufCopyDst, "test.entity"}) : nullptr;
  enc->copyBufferToBuffer(out.overlay, 0, ro, 0, ob);
  if (re) enc->copyBufferToBuffer(out.entity, 0, re, 0, eb);
  dev.wait(dev.submit(enc));
  Readback r;
  r.overlay.resize(ob / 4);
  std::memcpy(r.overlay.data(), dev.mapRead(ro), ob);
  dev.destroy(ro);
  if (re) {
    r.entity.resize(eb / 4);
    std::memcpy(r.entity.data(), dev.mapRead(re), eb);
    dev.destroy(re);
  }
  return r;
}

StripBuffer strips(const DisplayList& list, Mode m, int ww) {
  ThreadPool pool(4);
  StripBuilder b(pool);
  StripBuffer sb;
  b.build(list, {m, ww, nullptr}, sb);
  return sb;
}

Overlay mirror(const StripBuffer& sb) {
  ThreadPool pool(4);
  Overlay o;
  resolve(sb, pool, o);
  return o;
}

class GpuResolveTest : public ::testing::TestWithParam<rhi::Backend> {
 protected:
  void SetUp() override {
    dev_ = device(GetParam());
    if (!dev_) {
      if (required(GetParam())) FAIL() << "no " << rhi::backendName(GetParam()) << " device";
      GTEST_SKIP() << "no " << rhi::backendName(GetParam()) << " device";
    }
    ASSERT_TRUE(dev_->caps().validation) << "validation is not active";
  }
  void TearDown() override {
    if (dev_) EXPECT_EQ(dev_->errorCount(), 0u);
  }
  std::unique_ptr<rhi::Device> dev_;
};

}  // namespace

TEST_P(GpuResolveTest, MatchesTheMirrorInEveryModeAndWidthAndNoWidthChangesABit) {
  GpuResolve gpu(*dev_);
  Scene s = busy_scene();
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64}) {
    Readback first;
    for (int ww : {8, 16, 32, 64}) {
      StripBuffer sb = strips(s.list, m, ww);
      Overlay o = mirror(sb);
      const StripBuffer* steps[] = {&sb};
      Readback r = run(*dev_, gpu, steps);
      MirrorDiff d = compare_with_mirror(o, r.overlay.data(), r.entity.data());
      EXPECT_TRUE(d.within_fd15()) << mode_name(m) << " width " << ww << ": max " << d.max_code << " codes, "
                                   << d.bs_mismatch << " b_s and " << d.entity_mismatch << " entity mismatches";
      if (ww == 8) first = r;
      else {
        EXPECT_EQ(r.overlay, first.overlay) << mode_name(m) << " width " << ww;
        EXPECT_EQ(r.entity, first.entity) << mode_name(m) << " width " << ww;
      }
    }
  }
}

TEST_P(GpuResolveTest, FragmentDecisionsAndColoursAreTheMirrorsBitForBit) {
  // Every pixel of these frames takes its colour from fragments, which are integer on both sides:
  // the GPU's colour halves equal to_half of the mirror's floats exactly, not just within a code.
  GpuResolve gpu(*dev_);
  struct Probe {
    const char* name;
    Scene scene;
  };
  std::deque<Probe> probes;
  probes.push_back({"tie", tie_probe(50, 40, 11)});
  probes.push_back({"reuse", reuse_probe(50, 40, 12)});
  probes.push_back({"zero", zero_probe(20, 10, -0.f)});
  for (const Probe& p : probes)
    for (Mode m : {Mode::Hybrid64, Mode::Mask64})
      for (int ww : {8, 64}) {
        StripBuffer sb = strips(p.scene.list, m, ww);
        Overlay o = mirror(sb);
        const StripBuffer* steps[] = {&sb};
        Readback r = run(*dev_, gpu, steps);
        MirrorDiff d = compare_with_mirror(o, r.overlay.data(), r.entity.data());
        EXPECT_TRUE(d.within_fd15()) << p.name << " " << mode_name(m) << " width " << ww << ": max " << d.max_code
                                     << " codes, " << d.invalid << " invalid";
        uint64_t differ = 0;
        for (size_t i = 0; i < o.rgba.size(); ++i)
          differ += uint16_t(r.overlay[4 * (i / 4) + (i % 4) / 2] >> (16 * (i % 2))) != to_half(o.rgba[i]);
        EXPECT_EQ(differ, 0u) << p.name << " " << mode_name(m) << " width " << ww;
      }
}

TEST_P(GpuResolveTest, ATranslucentStackKeepsItsAlphaInComplexAndSimpleTiles) {
  // 1024 draws at alpha 2^-16: 0.0155 by closed-form source-over, in a complex tile's fragments
  // (pixel (3, 3), equal to the mirror's bit for bit) and a simple tile (pixel (16, 12)).
  GpuResolve gpu(*dev_);
  StripBuffer sb = strips(translucent_stack(0x1p-16f, 1024).list, Mode::Hybrid64, 8);
  Overlay o = mirror(sb);
  const StripBuffer* steps[] = {&sb};
  Readback r = run(*dev_, gpu, steps);
  EXPECT_TRUE(compare_with_mirror(o, r.overlay.data(), r.entity.data()).within_fd15());
  const double want = 1 - std::pow(1 - 0x1p-16, 1024);
  for (auto [x, y] : {std::pair{3, 3}, std::pair{16, 12}}) {
    const size_t i = size_t(y) * 32 + size_t(x);
    float alpha = from_half(uint16_t(r.overlay[4 * i + 1] >> 16));
    EXPECT_NEAR(alpha, want, 1e-4) << x << "," << y;
  }
  EXPECT_EQ(uint16_t(r.overlay[4 * (3 * 32 + 3) + 1] >> 16), to_half(o.rgba[4 * (3 * 32 + 3) + 3]));
}

TEST_P(GpuResolveTest, RefusesStripsBuiltForAnotherSampleOrder) {
  // The standard positions in reverse order make a valid pattern, but b_i would not be sample i.
  std::vector<SamplePosition> rev(standard_4x().rbegin(), standard_4x().rend());
  SamplePattern reversed = make_pattern(rev);
  Scene s = busy_scene();
  ThreadPool pool(4);
  StripBuilder b(pool);
  StripBuffer sb;
  b.build(s.list, {Mode::Hybrid64, 8, &reversed}, sb);
  GpuResolve gpu(*dev_);
  const StripBuffer* steps[] = {&sb};
  rhi::CommandEncoder* enc = dev_->beginCommands();
  EXPECT_THROW(gpu.record(*enc, 0, steps), std::invalid_argument);
  dev_->wait(dev_->submit(enc));
  StripBuffer ok = strips(s.list, Mode::Hybrid64, 8);
  steps[0] = &ok;
  EXPECT_FALSE(run(*dev_, gpu, steps).overlay.empty());
}

TEST_P(GpuResolveTest, TheEmptyFormKeysOnCommandsAndEmptyStepsKeepTheirPlace) {
  GpuResolve gpu(*dev_);
  Scene off(64, 36);  // a visible draw wholly outside the frame: a paint, no command
  off.add(polygon({{100, 100}, {120, 100}, {120, 120}}), {1, 0, 0, 1});
  StripBuffer e = strips(off.list, Mode::Hybrid64, 8);
  ASSERT_FALSE(e.paints.empty());
  ASSERT_TRUE(e.commands.empty());
  const StripBuffer* one[] = {&e};
  rhi::CommandEncoder* enc = dev_->beginCommands();
  GpuOutput out = gpu.record(*enc, 0, one, true);
  dev_->wait(dev_->submit(enc));
  EXPECT_EQ(out.steps, 0u);
  EXPECT_EQ(out.overlay, nullptr);
  EXPECT_EQ(out.entity, nullptr);

  Scene on(64, 36);
  on.add(polygon({{3.3f, 2.1f}, {40.7f, 5.2f}, {20.1f, 30.6f}}), {0, 1, 0, 0.75f});
  StripBuffer d = strips(on.list, Mode::Hybrid64, 8);
  const StripBuffer* two[] = {&e, &d};
  Readback r = run(*dev_, gpu, two);
  const size_t px = size_t(64) * 36;
  ASSERT_EQ(r.overlay.size(), 2 * px * 4);
  EXPECT_TRUE(std::all_of(r.overlay.begin(), r.overlay.begin() + std::ptrdiff_t(px * 4), [](uint32_t w) { return w == 0; }));
  EXPECT_TRUE(std::all_of(r.entity.begin(), r.entity.end(), [](uint32_t w) { return w == 0; }));  // step 0's
  Overlay o = mirror(d);
  EXPECT_TRUE(compare_with_mirror(o, r.overlay.data() + px * 4, nullptr).within_fd15());
}

TEST_P(GpuResolveTest, RefusesAFrameLargerThanOneBindingWithItsSizes) {
  GpuResolve gpu(*dev_, 1, uint64_t(1) << 20);  // a 1 MiB binding limit
  Scene s = busy_scene();  // 301 x 157: 756,112 bytes a step
  StripBuffer sb = strips(s.list, Mode::Hybrid64, 8);
  const StripBuffer* two[] = {&sb, &sb};
  rhi::CommandEncoder* enc = dev_->beginCommands();
  try {
    gpu.record(*enc, 0, two);
    ADD_FAILURE() << "no refusal";
  } catch (const Y5TooLarge& e) {
    EXPECT_STREQ(e.buffer, "overlay");
    EXPECT_EQ(e.needed, 2u * 301u * 157u * 16u);
    EXPECT_EQ(e.limit, uint64_t(1) << 20);
    EXPECT_NE(std::string(e.what()).find("1512224"), std::string::npos) << e.what();
  }
  dev_->wait(dev_->submit(enc));
  const StripBuffer* one[] = {&sb};  // one step fits, and the refusal left nothing behind
  Readback r = run(*dev_, gpu, one);
  EXPECT_TRUE(compare_with_mirror(mirror(sb), r.overlay.data(), r.entity.data()).within_fd15());
}

TEST_P(GpuResolveTest, NoBufferExceedsABindingLimitBelowTheMinimumAllocation) {
  GpuResolve gpu(*dev_, 1, 192);  // below the 256-byte minimum a buffer would otherwise get
  Scene s(2, 1);
  s.add(polygon({{0.2f, 0.1f}, {1.7f, 0.3f}, {0.6f, 0.9f}}), {1, 0, 0, 0.5f});
  StripBuffer sb = strips(s.list, Mode::Hybrid64, 8);
  const StripBuffer* one[] = {&sb};
  rhi::CommandEncoder* enc = dev_->beginCommands();
  GpuOutput out = gpu.record(*enc, 0, one, true);
  dev_->wait(dev_->submit(enc));
  ASSERT_EQ(out.steps, 1u);
  EXPECT_LE(out.overlay->desc.size, 192u);
  EXPECT_LE(out.entity->desc.size, 192u);
}

TEST_P(GpuResolveTest, Y5FromASnapshotWithOneStepAndWithN) {
  GpuResolve gpu(*dev_);
  for (int n : {1, 3}) {
    SnapshotScene scene(16, 9);
    for (int k = 0; k < n; ++k) populate(scene, scene.step(), float(k));
    std::vector<uint8_t> buf = scene.pack();
    ASSERT_TRUE(palladion::ir::validate_snapshot(buf, 3).items().empty());
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<S::FrameSnapshot>(buf.data()), 640, 360,
                  [&](const S::Hash256& h) { return scene.resource(h); }, kFlattenTolerance, lists);
    ASSERT_EQ(lists.steps.size(), size_t(n));
    std::vector<StripBuffer> sbs;
    for (const DisplayList& l : lists.steps) sbs.push_back(strips(l, Mode::Hybrid64, 16));
    std::vector<const StripBuffer*> steps;
    for (const StripBuffer& sb : sbs) steps.push_back(&sb);
    Readback r = run(*dev_, gpu, steps);
    ASSERT_EQ(r.overlay.size(), size_t(n) * 640 * 360 * 4);
    for (int k = 0; k < n; ++k) {
      Overlay o = mirror(sbs[size_t(k)]);
      MirrorDiff d = compare_with_mirror(o, r.overlay.data() + size_t(k) * 640 * 360 * 4, k == 0 ? r.entity.data() : nullptr);
      EXPECT_TRUE(d.within_fd15()) << n << " steps, step " << k << ": max " << d.max_code << " codes, "
                                   << d.bs_mismatch << " b_s and " << d.entity_mismatch << " entity mismatches";
      uint64_t covered = 0;
      for (size_t i = 0; i < size_t(640) * 360; ++i) covered += o.rgba[4 * i + 3] > 0;
      EXPECT_GT(covered, 10000u);
    }
    for (int w = 0; w < 4; ++w) {  // the frame's corners: no draw touches them, four zero words
      EXPECT_EQ(r.overlay[size_t(w)], 0u);
      EXPECT_EQ(r.overlay[4 * (size_t(640) * 360 - 1) + size_t(w)], 0u);
    }
    if (n == 3) {  // the steps differ, and each record holds its own step
      EXPECT_NE(std::memcmp(r.overlay.data(), r.overlay.data() + 640 * 360 * 4, 640 * 360 * 16), 0);
    }
  }
}

TEST_P(GpuResolveTest, Y5HoldsItsStatedSampleOrderZeroPixelsAndEmptyForm) {
  GpuResolve gpu(*dev_);
  // Quarter squares that each hold one 3D sample position (y5_contract_test): b_i at index i.
  Scene q(8, 5);
  q.add(polygon({{2, 1}, {2.5f, 1}, {2.5f, 1.5f}, {2, 1.5f}}), {1, 1, 1, 0.5f});
  q.add(polygon({{5.5f, 1}, {6, 1}, {6, 1.5f}, {5.5f, 1.5f}}), {1, 1, 1, 0.5f});
  q.add(polygon({{2, 3.5f}, {2.5f, 3.5f}, {2.5f, 4}, {2, 4}}), {1, 1, 1, 0.5f});
  q.add(polygon({{5.5f, 3.5f}, {6, 3.5f}, {6, 4}, {5.5f, 4}}), {1, 1, 1, 0.5f});
  StripBuffer sb = strips(q.list, Mode::Hybrid64, 8);
  const StripBuffer* steps[] = {&sb};
  Readback r = run(*dev_, gpu, steps);
  const int px[4][2] = {{2, 1}, {5, 1}, {2, 3}, {5, 3}};
  for (int k = 0; k < 4; ++k) {
    const uint32_t* rec = &r.overlay[4 * (size_t(px[k][1]) * 8 + size_t(px[k][0]))];
    for (int i = 0; i < 4; ++i)
      EXPECT_EQ(uint16_t(rec[2 + i / 2] >> (16 * (i % 2))), i == k ? 0x3800 : 0) << "draw " << k << " b_" << i;
    EXPECT_EQ(r.entity[size_t(px[k][1]) * 8 + size_t(px[k][0])], k == 0 ? 1u : 0u) << "draw " << k;
  }
  for (size_t i : {size_t(0), size_t(7), size_t(39)})  // pixels no draw touches: four zero words
    for (int w = 0; w < 4; ++w) EXPECT_EQ(r.overlay[4 * i + size_t(w)], 0u) << "pixel " << i;

  // An empty overlay section (one step, no draws), and one whose only draw is invisible: no buffer.
  for (float alpha : {1.f, 0.f}) {
    SnapshotScene scene(16, 9);
    auto& st = scene.step();
    if (alpha == 0.f) st.draws.push_back(inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 0}, 1, 1));
    std::vector<uint8_t> buf = scene.pack();
    ASSERT_TRUE(palladion::ir::validate_snapshot(buf, 1).items().empty());
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<S::FrameSnapshot>(buf.data()), 64, 36,
                  [&](const S::Hash256& h) { return scene.resource(h); }, kFlattenTolerance, lists);
    ASSERT_EQ(lists.steps.size(), 1u);
    StripBuffer e = strips(lists.steps[0], Mode::Hybrid64, 8);
    const StripBuffer* es[] = {&e};
    rhi::CommandEncoder* enc = dev_->beginCommands();
    GpuOutput out = gpu.record(*enc, 0, es);
    dev_->wait(dev_->submit(enc));
    EXPECT_EQ(out.steps, 0u);
    EXPECT_EQ(out.overlay, nullptr);
    EXPECT_EQ(out.entity, nullptr);
  }
}

TEST_P(GpuResolveTest, WithoutTheEntityBufferTheRecordsAreTheSame) {
  GpuResolve gpu(*dev_);
  Scene s = busy_scene();
  StripBuffer sb = strips(s.list, Mode::Hybrid64, 32);
  const StripBuffer* steps[] = {&sb};
  Readback with = run(*dev_, gpu, steps, true);
  Readback without = run(*dev_, gpu, steps, false);  // the default: no entity buffer, none bound
  EXPECT_FALSE(with.entity.empty());
  EXPECT_TRUE(without.entity.empty());
  EXPECT_EQ(without.overlay, with.overlay);
}

TEST_P(GpuResolveTest, WithoutTheEntityBufferNoPassDeclaresItAtOneStepAndAtThree) {
  // Each record without the entity buffer is the first on a device of its own: Metal keeps a compute
  // binding set by an earlier pass on the same device, which would hide a pass that declares the
  // entity binding without one set. Both kernels run (simple and complex wide tiles), and the records
  // equal the mirror and those written beside the entity buffer.
  std::deque<Scene> scenes;
  for (int k = 0; k < 3; ++k) scenes.push_back(busy_scene(float(k) * 2.5f));
  std::vector<StripBuffer> sbs;
  for (const Scene& s : scenes) {
    sbs.push_back(strips(s.list, Mode::Hybrid64, 8));
    ASSERT_FALSE(sbs.back().simple.empty());
    ASSERT_FALSE(sbs.back().complex.empty());
  }
  for (size_t n : {size_t(1), size_t(3)}) {
    std::vector<const StripBuffer*> steps;
    for (size_t k = 0; k < n; ++k) steps.push_back(&sbs[k]);
    Readback without, with;
    {
      auto dev = device(GetParam());
      ASSERT_TRUE(dev);
      GpuResolve gpu(*dev);
      without = run(*dev, gpu, steps, false);
      EXPECT_EQ(dev->errorCount(), 0u) << n << " steps";
    }
    {
      auto dev = device(GetParam());
      ASSERT_TRUE(dev);
      GpuResolve gpu(*dev);
      with = run(*dev, gpu, steps, true);
      EXPECT_EQ(dev->errorCount(), 0u) << n << " steps";
    }
    EXPECT_TRUE(without.entity.empty());
    EXPECT_EQ(without.overlay, with.overlay) << n << " steps";
    const size_t px = size_t(sbs[0].width) * size_t(sbs[0].height);
    ASSERT_EQ(without.overlay.size(), n * px * 4);
    for (size_t k = 0; k < n; ++k) {
      MirrorDiff d = compare_with_mirror(mirror(sbs[k]), without.overlay.data() + k * px * 4, nullptr);
      EXPECT_TRUE(d.within_fd15()) << n << " steps, step " << k << ": max " << d.max_code << " codes, " << d.bs_mismatch
                                   << " b_s mismatches";
    }
  }
}

TEST_P(GpuResolveTest, FramesInFlightAreBitIdenticalToOracleMode) {
  // Frames through three slots under derived synchronisation, against the same frames one at a
  // time on an oracle device. Frame sizes change on the way, so slots regrow, and every "nothing to
  // do" path sits between non-empty frames: a frame with no complex wide tile (analytic), one with
  // no simple wide tile (a single wide tile where two draws meet), and empty overlays.
  std::deque<Scene> scenes;  // a Scene's draws point into it: never copied
  for (int f = 0; f < 6; ++f) scenes.push_back(busy_scene(float(f) * 3.5f));
  Scene& tiny = scenes.emplace_back(8, 4);
  tiny.add(polygon({{0.3f, 0.2f}, {7.6f, 1.1f}, {1.2f, 3.7f}}), {1, 0.5f, 0, 0.7f});
  tiny.add(polygon({{6.9f, 0.4f}, {7.8f, 3.9f}, {0.4f, 2.8f}}), {0, 0.4f, 1, 0.6f});
  Scene& empty = scenes.emplace_back(333, 190);
  std::vector<StripBuffer> sbs;
  for (int f = 0; f < 6; ++f) {
    DisplayList l = scenes[size_t(f)].list;
    if (f >= 3) l.width = 333, l.height = 190;
    sbs.push_back(strips(l, f == 1 ? Mode::Analytic : f % 2 ? Mode::Mask64 : Mode::Hybrid64, f % 3 ? 8 : 64));
    if (f == 1) EXPECT_TRUE(sbs.back().complex.empty());
    if (f == 2 || f == 4) sbs.push_back(strips(empty.list, Mode::Hybrid64, 8));
    if (f == 3) {
      sbs.push_back(strips(tiny.list, Mode::Hybrid64, 8));
      EXPECT_TRUE(sbs.back().simple.empty());
      EXPECT_FALSE(sbs.back().complex.empty());
    }
  }
  const size_t nf = sbs.size();
  // Entity requested on every other frame: a slot alternates between binding the entity buffer and
  // not, and an unrequested frame's pass declares no entity write.
  auto entity_of = [](size_t f) { return f % 2 == 0; };
  std::vector<Readback> want;
  {
    auto oracle = device(GetParam(), rhi::SyncMode::Oracle);
    ASSERT_TRUE(oracle);
    GpuResolve gpu(*oracle);
    for (size_t f = 0; f < nf; ++f) {
      const StripBuffer* steps[] = {&sbs[f]};
      want.push_back(run(*oracle, gpu, steps, entity_of(f)));
    }
    EXPECT_EQ(oracle->errorCount(), 0u);
  }
  GpuResolve gpu(*dev_, 3);
  rhi::FrameSlots slots(*dev_, 3);
  std::vector<rhi::Buffer*> ro(3), re(3);
  std::vector<Readback> got(nf);
  for (size_t f = 0; f < nf; ++f) {
    uint32_t slot = slots.acquire();
    const StripBuffer* steps[] = {&sbs[f]};
    rhi::CommandEncoder* enc = dev_->beginCommands();
    const bool ent = entity_of(f);
    GpuOutput out = gpu.record(*enc, slot, steps, ent);
    if (out.steps == 0) {  // an empty overlay records nothing
      slots.release(slot, dev_->submit(enc));
      continue;
    }
    EXPECT_EQ(out.entity != nullptr, ent) << "frame " << f;
    uint64_t ob = uint64_t(out.width) * out.height * kY5RecordBytes, eb = ent ? uint64_t(out.width) * out.height * 4 : 0;
    if (ro[slot]) dev_->destroy(ro[slot]);
    if (re[slot]) dev_->destroy(re[slot]);
    ro[slot] = dev_->createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "test.overlay"});
    re[slot] = ent ? dev_->createBuffer({eb, rhi::kBufReadback | rhi::kBufCopyDst, "test.entity"}) : nullptr;
    enc->copyBufferToBuffer(out.overlay, 0, ro[slot], 0, ob);
    if (ent) enc->copyBufferToBuffer(out.entity, 0, re[slot], 0, eb);
    const void* po = dev_->mapRead(ro[slot]);
    const void* pe = ent ? dev_->mapRead(re[slot]) : nullptr;
    Readback* dst = &got[f];
    slots.release(slot, dev_->submit(enc), [dst, po, pe, ob, eb](rhi::SubmitOutcome o) {
      EXPECT_EQ(o, rhi::SubmitOutcome::Completed);
      dst->overlay.resize(ob / 4);
      std::memcpy(dst->overlay.data(), po, ob);
      if (pe) {
        dst->entity.resize(eb / 4);
        std::memcpy(dst->entity.data(), pe, eb);
      }
    });
  }
  slots.drain();
  for (rhi::Buffer* b : ro)
    if (b) dev_->destroy(b);
  for (rhi::Buffer* b : re)
    if (b) dev_->destroy(b);
  for (size_t f = 0; f < nf; ++f) {
    EXPECT_EQ(got[f].overlay, want[f].overlay) << "frame " << f;
    EXPECT_EQ(got[f].entity, want[f].entity) << "frame " << f;
    EXPECT_EQ(got[f].overlay.empty(), sbs[f].commands.empty()) << "frame " << f;
  }
  EXPECT_EQ(dev_->syncCounters().fullBarriers, 0u);
}

namespace {
// Many translucent polygons over a w x h frame: strips of several MiB once there are thousands.
Scene dense_scene(int w, int h, int n, uint64_t seed) {
  Scene s(w, h);
  Rng rng{seed};
  for (int k = 0; k < n; ++k) {
    Point c{rng.range(0, w), rng.range(0, h)};
    Path p;
    p.move_to({c.x + rng.range(-60, 60), c.y + rng.range(-60, 60)});
    for (int v = 0; v < 5; ++v) p.line_to({c.x + rng.range(-60, 60), c.y + rng.range(-60, 60)});
    p.close();
    s.add(p, {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), rng.range(0.2, 0.8)},
          k % 3 ? FillRule::NonZero : FillRule::EvenOdd);
  }
  return s;
}
uint64_t word_bytes(const StripBuffer& sb) {
  return 4 * uint64_t(sb.tiles.size() + sb.commands.size() + sb.data.size() + sb.simple.size() + sb.complex.size());
}
}  // namespace

// C1 K2.i (rhi.h, writeBuffer): when the strip words' upload is refused for want of staging memory
// while the paints and uniforms are staged, the frame's submission runs nothing, not a resolve of
// this frame's offsets over the slot's earlier words: it fails, the slot's output holds the earlier
// frame's bytes, and the next frame on the same slot and device is the clean render's, bit for bit.
TEST_P(GpuResolveTest, ARefusedWordsUploadRunsNothingAndTheNextFrameIsClean) {
  std::mutex m;
  std::vector<std::string> errors;
  rhi::DeviceOptions o;
  o.validation = true;
  o.onError = [&](const char* msg) {
    std::lock_guard lock(m);
    errors.emplace_back(msg);
  };
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(GetParam(), o);
  ASSERT_TRUE(dev);
  auto naming = [&](const std::string& fragment) {
    std::lock_guard lock(m);
    size_t n = 0;
    for (const std::string& e : errors) n += e.find(fragment) != std::string::npos;
    return n;
  };
  constexpr int W = 512, H = 384;
  const Scene small = dense_scene(W, H, 12, 7), large = dense_scene(W, H, 700, 11);
  const StripBuffer s1 = strips(small.list, Mode::Hybrid64, 64), s2 = strips(large.list, Mode::Hybrid64, 64);
  // The large frame's words need a staging chunk of their own (over the 4 MiB the small uploads share); its
  // paints and uniforms fit the one chunk the frame's first upload takes.
  ASSERT_GT(word_bytes(s2), uint64_t(5) << 20);
  ASSERT_LT(s2.paints.size() * sizeof(Paint), uint64_t(1) << 20);
  const StripBuffer* steps1[] = {&s1};
  const StripBuffer* steps2[] = {&s2};
  Readback want;
  {
    auto clean = device(GetParam());
    ASSERT_TRUE(clean);
    GpuResolve g(*clean);
    want = run(*clean, g, steps2);
  }

  GpuResolve gpu(*dev);
  const Readback first = run(*dev, gpu, steps1);
  ASSERT_EQ(dev->errorCount(), 0u);
  rhi::Texture* staged = dev->createTexture({rhi::Format::RGBA8Unorm, 4, 4, 1, rhi::kTexCopyDst, "test.staged"});
  ASSERT_NE(staged, nullptr);
  const std::vector<uint8_t> texels(64, 1);
  rhi::CommandEncoder* enc = dev->beginCommands();
  // Staged on both backends (Metal writes a buffer in place only with no upload queued and nothing in
  // flight), so the strip uploads after it are staged too; it takes the chunk the paints and uniforms share.
  dev->writeTexture(staged, texels.data(), 16);
  rhi::testing::failStagingAllocations(*dev, 2);  // the words' new chunk, and the attempt after the idle ones go
  const GpuOutput out = gpu.record(*enc, 0, steps2, true);
  ASSERT_EQ(out.steps, 1u);
  EXPECT_EQ(naming("writeBuffer: buffer 'tier0.words'"), 1u);
  EXPECT_EQ(naming("'tier0.paints'"), 0u);
  EXPECT_EQ(naming("'tier0.uniforms'"), 0u);
  const uint64_t ob = uint64_t(W) * H * kY5RecordBytes, eb = uint64_t(W) * H * 4;
  rhi::Buffer* ro = dev->createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "test.overlay"});
  enc->copyBufferToBuffer(out.overlay, 0, ro, 0, ob);
  const rhi::SubmitSerial s = dev->submit(enc);
  EXPECT_THROW(dev->wait(s), rhi::SubmissionFailed) << "the frame whose words were refused did not fail";
  EXPECT_EQ(dev->mapRead(ro), nullptr) << "what the failed frame copied was readable";
  // The refusal, the failed submission, and mapRead's refusal of what it copied (which quotes the failure).
  EXPECT_EQ(dev->errorCount(), 3u) << "the refusal, the failed submission and mapRead's refusal";
  EXPECT_EQ(naming("runs nothing"), 2u);
  dev->destroy(ro);

  // Nothing of it ran: the slot's output is the earlier frame's.
  {
    rhi::Buffer* r1 = dev->createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "test.overlay"});
    rhi::Buffer* r2 = dev->createBuffer({eb, rhi::kBufReadback | rhi::kBufCopyDst, "test.entity"});
    rhi::CommandEncoder* e = dev->beginCommands();
    e->copyBufferToBuffer(out.overlay, 0, r1, 0, ob);
    e->copyBufferToBuffer(out.entity, 0, r2, 0, eb);
    dev->wait(dev->submit(e));
    std::vector<uint32_t> overlay(ob / 4), entity(eb / 4);
    std::memcpy(overlay.data(), dev->mapRead(r1), ob);
    std::memcpy(entity.data(), dev->mapRead(r2), eb);
    EXPECT_EQ(overlay, first.overlay) << "the failed frame's resolve wrote the overlay";
    EXPECT_EQ(entity, first.entity) << "the failed frame's resolve wrote the entity buffer";
    dev->destroy(r1);
    dev->destroy(r2);
  }

  // The next frame on the same slot is the clean render's.
  const Readback again = run(*dev, gpu, steps2);
  EXPECT_EQ(again.overlay, want.overlay);
  EXPECT_EQ(again.entity, want.entity);
  EXPECT_EQ(dev->errorCount(), 3u) << "an error after the failed frame";
  dev->destroy(staged);
}

INSTANTIATE_TEST_SUITE_P(Backends, GpuResolveTest, ::testing::ValuesIn(backends()),
                         [](const auto& info) { return std::string(rhi::backendName(info.param)); });
