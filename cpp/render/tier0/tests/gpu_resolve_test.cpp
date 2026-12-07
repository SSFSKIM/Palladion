// The GPU resolve on every backend this host has, under its validation (FD2: zero errors):
// against the CPU mirror within FD15 (colour within one code, b_s and entity identical) in every
// mode and wide-tile width, identical across widths, Y5 from a snapshot's overlay section with one
// step and with n, and frames in flight under derived synchronisation bit-identical to oracle mode
// (FD7).
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/rhi/frames.h"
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
    slots.release(slot, dev_->submit(enc), [dst, po, pe, ob, eb] {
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
    EXPECT_EQ(got[f].overlay.empty(), sbs[f].paints.empty()) << "frame " << f;
  }
  EXPECT_EQ(dev_->syncCounters().fullBarriers, 0u);
}

INSTANTIATE_TEST_SUITE_P(Backends, GpuResolveTest, ::testing::ValuesIn(backends()),
                         [](const auto& info) { return std::string(rhi::backendName(info.param)); });
