// The frame entry point on every backend this host has, under its validation (FD2: zero backend
// errors): every closed-form fixture of K4.b's registry (S3's and K6's) within FD15; the composite
// recomputed in float64 from the GPU's own intermediate buffers within one code; derived
// synchronisation bit-identical to oracle mode, also on frames where a pass has nothing to do; frames
// in flight bit-identical to one; pools too small ending in an exact frame or an error; entity fields
// kept out of colour; a 2D-only frame equal to the same overlay beside 3D content; the refusals.
#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "closedform_render.h"
#include "palladion/reference/closedform.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/render/frame/frame.h"
#include "palladion/render/frame/view_transform.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace kit = palladion::reference::closedform::kit;
namespace fr = palladion::render::frame;
namespace S = palladion::schema;
using palladion::ir::Hash;

namespace {

bool require_gpu() {
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  return v && std::string(v) == "1";
}

std::vector<rhi::Backend> backends() {
  const char* only = std::getenv("PLD_FRAME_GPU_BACKENDS");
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

template <class T>
cf::Bytes pack(const T& t) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(T::TableType::Pack(fbb, &t));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

S::FrameSnapshotT unpack_snapshot(const cf::Bytes& b) {
  S::FrameSnapshotT t;
  flatbuffers::GetRoot<S::FrameSnapshot>(b.data())->UnPackTo(&t);
  return t;
}

const cf::Fixture& fixture(const std::string& name) {
  for (const cf::Fixture& f : cf::fixtures())
    if (f.name == name) return f;
  throw std::runtime_error("no fixture " + name);
}

fr::FrameInput input(const cf::Built& b, bool entity = true) {
  fr::FrameInput in;
  in.snapshot = b.snapshot;
  const auto* res = &b.resources;
  in.resources = [res](const Hash& h) -> std::span<const std::uint8_t> {
    auto it = res->find(h);
    return it == res->end() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(it->second);
  };
  in.entity = entity;
  return in;
}

fr::FrameOptions options(uint32_t slots = 1) {
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 4;
  return o;
}

fr::CpuFrame render(rhi::Device& dev, const cf::Built& b, fr::FrameOptions o = options(), fr::FrameStats* stats = nullptr) {
  fr::FrameRenderer r(dev, fr::testing::resolve(b.preset, dev.caps()), o);
  const fr::FrameOutput out = r.render(input(b));
  if (stats) *stats = out.stats;
  return r.read(out);
}

// A frame with what the fixtures lack: triangles at odd angles, opaque and translucent, scene- and
// display-referred, crossing pixels in every direction, under overlay rectangles at fractional
// positions, so 3D edges and overlay edges meet inside pixels (unresolved pixels whose b_s differ).
cf::Built stress(uint32_t W, uint32_t H, bool with_3d = true, bool with_overlay = true) {
  kit::Scene s(W, H, 1);
  s.snapshot().view->background = std::make_unique<S::Vec3f>(0.10f, 0.15f, 0.25f);
  cf::Built b;
  std::mt19937 rng(20261207);
  std::uniform_real_distribution<double> ux(0, W), uy(0, H), uc(0, 1);
  auto tri = [&](double z) {
    S::MeshDataT m;
    const double cx = W / 2.0, cy = H / 2.0;
    double p[3][2];
    for (auto& q : p) {
      q[0] = ux(rng) - cx;
      q[1] = cy - uy(rng);
    }
    // counter-clockwise seen from +Z
    const double cross = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
    if (cross < 0) std::swap(p[1], p[2]);
    m.positions = {p[0][0], p[0][1], -z, p[1][0], p[1][1], -z, p[2][0], p[2][1], -z};
    m.indices = {0, 1, 2};
    cf::Bytes bytes = pack(m);
    const Hash h = palladion::ir::blake3(bytes);
    b.resources.emplace(h, std::move(bytes));
    return h;
  };
  if (with_3d) {
    for (int i = 0; i < 24; ++i) {
      const bool translucent = i % 3 != 0;
      const bool display = i % 5 == 1;
      const cf::Rgb c{uc(rng), uc(rng), uc(rng)};
      const Hash h = tri(2.0 + 30.0 * uc(rng));
      if (display)
        s.draw(h, uint32_t(i + 1), S::RadiometricDomain::DisplayReferred, translucent, c, translucent ? 0.3 + 0.5 * uc(rng) : 1.0, {0, 0, 0});
      else
        s.draw(h, uint32_t(i + 1), S::RadiometricDomain::SceneReferred, translucent, {0, 0, 0}, translucent ? 0.3 + 0.5 * uc(rng) : 1.0,
               {3 * c[0], 3 * c[1], 3 * c[2]});
    }
  }
  if (with_overlay)
    for (int i = 0; i < 6; ++i) {
      const double x0 = ux(rng), y0 = uy(rng);
      s.overlay_rect(0, {x0 + 0.3, y0 + 0.7, std::min<double>(W, x0 + 0.3 + W / 3.0 * uc(rng)), std::min<double>(H, y0 + 0.7 + H / 3.0 * uc(rng))},
                     {uc(rng), uc(rng), uc(rng)}, 0.25 + 0.75 * uc(rng), uint32_t(100 + i));
    }
  // Resources the kit made (its quads, none here) join the triangles.
  cf::Built k;
  s.finish(k, "test:reinhard-w4", 4);
  b.snapshot = std::move(k.snapshot);
  b.preset = std::move(k.preset);
  for (auto& [h, v] : k.resources) b.resources.emplace(h, std::move(v));
  return b;
}

// ---- reading the GPU's intermediates ------------------------------------------------------------

std::vector<uint8_t> read_texture(rhi::Device& dev, rhi::Texture* t, uint32_t bpp) {
  const uint32_t w = t->desc.width, h = t->desc.height, row = (w * bpp + 255) / 256 * 256;
  rhi::Buffer* rb = dev.createBuffer({uint64_t(row) * h, rhi::kBufReadback | rhi::kBufCopyDst, "test.read"});
  rhi::CommandEncoder* e = dev.beginCommands();
  e->copyTextureToBuffer(t, rb, 0, row);
  dev.wait(dev.submit(e));
  std::vector<uint8_t> out(size_t(w) * h * bpp);
  const uint8_t* p = static_cast<const uint8_t*>(dev.mapRead(rb));
  for (uint32_t y = 0; y < h; ++y) std::memcpy(&out[size_t(y) * w * bpp], p + size_t(y) * row, size_t(w) * bpp);
  dev.destroy(rb);
  return out;
}

std::vector<uint32_t> read_buffer(rhi::Device& dev, rhi::Buffer* b, uint64_t bytes) {
  std::vector<uint32_t> out(bytes / 4);
  if (!bytes) return out;
  rhi::Buffer* rb = dev.createBuffer({bytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.read"});
  rhi::CommandEncoder* e = dev.beginCommands();
  e->copyBufferToBuffer(b, 0, rb, 0, bytes);
  dev.wait(dev.submit(e));
  std::memcpy(out.data(), dev.mapRead(rb), bytes);
  dev.destroy(rb);
  return out;
}

double h2d(uint16_t h) {
  const int e = (h >> 10) & 0x1F, m = h & 0x3FF;
  const double v = e == 0 ? std::ldexp(double(m), -24) : std::ldexp(double(m | 0x400), e - 25);
  return (h & 0x8000) ? -v : v;
}
double lo(uint32_t w) { return h2d(uint16_t(w & 0xFFFF)); }
double hi(uint32_t w) { return h2d(uint16_t(w >> 16)); }

struct Recompute {
  uint64_t pixels = 0, beyond_one = 0, unresolved = 0, unresolved_partial = 0;
  int max_code = 0;
};

// The composite of FD10 for a one-step frame, in float64, from Y10 and Y5 as the GPU left them.
Recompute recompute(rhi::Device& dev, const fr::FrameOutput& out, const fr::CpuFrame& frame, const S::FrameSnapshot& snap) {
  const uint32_t W = out.width, H = out.height;
  const size_t n = size_t(W) * H;
  std::vector<uint32_t> y5 = out.overlay.overlay ? read_buffer(dev, out.overlay.overlay, n * 16) : std::vector<uint32_t>(n * 4, 0);
  std::vector<uint8_t> ow, sv, edge;
  std::vector<uint32_t> store;
  if (out.backdrop) {
    ow = read_texture(dev, out.backdrop->ow, 8);
    sv = read_texture(dev, out.backdrop->s, 8);
    edge = read_texture(dev, out.backdrop->edge, 4);
    store = read_buffer(dev, out.backdrop->store, std::min<uint64_t>(out.backdrop->store->desc.size, (out.stats.unresolved + 1) * 64));
  }
  const auto bg = palladion::render::tier1::Tier1Pass::background_linear(*snap.view());
  Recompute r;
  r.pixels = n;
  for (size_t i = 0; i < n; ++i) {
    const uint32_t* rec = &y5[i * 4];
    const double o_hat[3] = {lo(rec[0]), hi(rec[0]), lo(rec[1])}, a = hi(rec[1]);
    const double b[4] = {lo(rec[2]), hi(rec[2]), lo(rec[3]), hi(rec[3])};
    double O[3] = {bg[0], bg[1], bg[2]}, Wt = 0, Sv[3] = {0, 0, 0};
    if (out.backdrop) {
      uint32_t e;
      std::memcpy(&e, &edge[i * 4], 4);
      const uint16_t* q = reinterpret_cast<const uint16_t*>(&ow[i * 8]);
      const uint16_t* s = reinterpret_cast<const uint16_t*>(&sv[i * 8]);
      if (e == 0) {
        for (int c = 0; c < 3; ++c) {
          O[c] = h2d(q[c]);
          Sv[c] = h2d(s[c]);
        }
        Wt = h2d(q[3]);
      } else {
        ++r.unresolved;
        if (!(b[0] == b[1] && b[1] == b[2] && b[2] == b[3])) ++r.unresolved_partial;
        double qs[4], sum = 0;
        for (int j = 0; j < 4; ++j) sum += (qs[j] = 1.0 - b[j]);
        for (double& x : qs) x = sum > 0 ? x / sum : 0.25;
        for (int c = 0; c < 3; ++c) O[c] = Sv[c] = 0;
        for (int j = 0; j < 4; ++j) {
          const uint32_t* w = &store[(size_t(e - 1) * 4 + size_t(j)) * 4];
          const double so[3] = {lo(w[0]), hi(w[0]), lo(w[1])}, sw = hi(w[1]), ss[3] = {lo(w[2]), hi(w[2]), lo(w[3])};
          for (int c = 0; c < 3; ++c) {
            O[c] += qs[j] * so[c];
            Sv[c] += qs[j] * ss[c];
          }
          Wt += qs[j] * sw;
        }
      }
    }
    int worst = 0;
    for (int c = 0; c < 3; ++c) {
      const double L = Wt > 0 ? Sv[c] / Wt : 0;
      const double B = O[c] + Wt * fr::reinhard_w4(L);
      const double v = a == 0 ? B : a == 1 ? cf::srgb_decode(o_hat[c]) : cf::srgb_decode(o_hat[c] + (1 - a) * cf::srgb_encode(B));
      const int want = int(std::floor(255.0 * cf::srgb_encode(std::clamp(v, 0.0, 1.0)) + 0.5));
      worst = std::max(worst, std::abs(want - int(frame.rgba8[i * 4 + size_t(c)])));
    }
    r.max_code = std::max(r.max_code, worst);
    r.beyond_one += worst > 1;
  }
  return r;
}

class FrameGpuTest : public ::testing::TestWithParam<rhi::Backend> {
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

void expect_same(const fr::CpuFrame& a, const fr::CpuFrame& b, const std::string& what) {
  ASSERT_EQ(a.rgba8.size(), b.rgba8.size()) << what;
  size_t diff = 0;
  for (size_t i = 0; i < a.rgba8.size(); ++i) diff += a.rgba8[i] != b.rgba8[i];
  EXPECT_EQ(diff, 0u) << what << ": colour bytes differ";
  EXPECT_EQ(a.entity, b.entity) << what << ": entity buffers differ";
}

}  // namespace

TEST_P(FrameGpuTest, EveryClosedFormFixturePassesWithinFD15) {
  const std::vector<cf::Result> results = cf::run([&](const cf::RenderInput& in) { return fr::testing::render(*dev_, in); });
  ASSERT_GE(results.size(), 14u);
  for (const cf::Result& r : results) {
    std::string worst;
    for (const cf::WorstPixel& w : r.worst)
      worst += " (" + std::to_string(w.x) + "," + std::to_string(w.y) + " c" + std::to_string(w.channel) + ": want " +
               std::to_string(w.expected) + " [" + std::to_string(w.expected_code) + "] got " + std::to_string(w.got) + ")";
    EXPECT_TRUE(r.pass) << r.name << ": " << r.error << " max " << r.max_code_diff << " beyond " << r.pixels_beyond_tolerance
                        << " entity mismatches " << r.entity_mismatches << worst;
  }
}

TEST_P(FrameGpuTest, TheCompositeRecomputedInFloat64FromTheGpusIntermediatesAgreesWithinOneCode) {
  std::vector<std::pair<std::string, cf::Built>> frames;
  for (const char* n : {"f12", "swap-pixel-a", "swap-pixel-b", "swap-pixel-a-display", "k6-partial-coverage", "k6-half-white-over-surface",
                        "k6-half-white-over-background", "k6-grey-card"})
    frames.emplace_back(n, fixture(n).build());
  frames.emplace_back("stress", stress(331, 197));
  uint64_t partial = 0;
  for (const auto& [name, b] : frames) {
    fr::FrameRenderer r(*dev_, fr::testing::resolve(b.preset, dev_->caps()), options());
    const fr::FrameOutput out = r.render(input(b));
    const fr::CpuFrame frame = r.read(out);
    const Recompute rc = recompute(*dev_, out, frame, *flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data()));
    EXPECT_EQ(rc.beyond_one, 0u) << name << ": largest difference " << rc.max_code;
    partial += rc.unresolved_partial;
    std::printf("[ recompute ] %s: max %d code(s), %llu unresolved pixels, %llu under an overlay whose b_s differ\n", name.c_str(),
                rc.max_code, (unsigned long long)rc.unresolved, (unsigned long long)rc.unresolved_partial);
  }
  EXPECT_GT(partial, 0u) << "no pixel exercised the correlated resolve inside a pixel";
}

TEST_P(FrameGpuTest, DerivedSynchronisationIsBitIdenticalToOracleModeIncludingPassesWithNothingToDo) {
  std::unique_ptr<rhi::Device> oracle = device(GetParam(), rhi::SyncMode::Oracle);
  ASSERT_TRUE(oracle);
  std::vector<std::pair<std::string, cf::Built>> frames;
  for (const char* n : {"f12", "tm-mean", "swap-steps-a", "swap-pixel-b", "k6-half-white-over-background", "k6-grey-card"})
    frames.emplace_back(n, fixture(n).build());  // empty Tier-1 section; empty overlay (the grey card)
  frames.emplace_back("stress", stress(256, 160));
  {  // transparency geometry entirely off screen: the build pass has draws and generates no fragment
    cf::Built b = fixture("k6-partial-coverage").build();
    S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
    std::array<float, 16> m{};
    for (int i = 0; i < 16; ++i) m[size_t(i)] = t.tier1->draws[1]->model[0].m()->Get(i);
    m[12] = 10000.0f;
    t.tier1->draws[1]->model[0] = S::Mat4f(flatbuffers::span<const float, 16>(m.data(), 16));
    b.snapshot = pack(t);
    frames.emplace_back("translucent off screen", std::move(b));
  }
  for (const auto& [name, b] : frames) expect_same(render(*dev_, b), render(*oracle, b), name);
  EXPECT_EQ(oracle->errorCount(), 0u);
}

TEST_P(FrameGpuTest, ThreeFramesInFlightAreBitIdenticalToOne) {
  // Frames of one preset (f12's: 1920 x 1080, one step) that differ, rendered with one slot, then
  // with three in flight: a slot comes round again only after its frame was finished.
  const std::vector<cf::Built> frames = {fixture("f12").build(), stress(1920, 1080), fixture("swap-pixel-a").build()};
  std::vector<fr::CpuFrame> one;
  {
    fr::FrameRenderer r(*dev_, fr::testing::resolve(frames[0].preset, dev_->caps()), options(1));
    for (const cf::Built& b : frames) one.push_back(r.read(r.render(input(b))));
  }
  fr::FrameRenderer r(*dev_, fr::testing::resolve(frames[0].preset, dev_->caps()), options(3));
  std::vector<std::pair<fr::Ticket, size_t>> queue;
  size_t finished = 0;
  auto finish_front = [&] {
    const fr::FrameOutput out = r.finish(queue.front().first);
    expect_same(r.read(out), one[queue.front().second], "in flight, frame " + std::to_string(finished++));
    queue.erase(queue.begin());
  };
  for (size_t i = 0; i < 3 * frames.size(); ++i) {
    if (queue.size() == 3) finish_front();
    queue.emplace_back(r.submit(input(frames[i % frames.size()])), i % frames.size());
  }
  while (!queue.empty()) finish_front();
  EXPECT_THROW(r.finish(fr::Ticket{0, 1}), std::logic_error);  // a ticket is finished once
}

TEST_P(FrameGpuTest, PoolsTooSmallEndInTheExactFrameOrAnError) {
  const cf::Built f12 = fixture("f12").build();
  const cf::Built st = stress(331, 197);
  fr::FrameStats base_stats;
  const fr::CpuFrame f12_base = render(*dev_, f12, options(), &base_stats);
  const fr::CpuFrame st_base = render(*dev_, st);
  {  // a small node pool and store: rendered again, with larger ones
    fr::FrameOptions o = options();
    o.limits.initial_nodes = 1000;
    o.limits.initial_store = 64;
    fr::FrameStats stats;
    expect_same(render(*dev_, st, o, &stats), st_base, "grown pools");
    EXPECT_GT(stats.renders, 1u);
  }
  {  // a binding too small for the frame's nodes: the build splits into bands
    fr::FrameOptions o = options();
    o.limits.binding_limit = 16ull << 20;
    fr::FrameStats stats;
    expect_same(render(*dev_, f12, o, &stats), f12_base, "banded");
    EXPECT_GT(stats.bands, 1u);
    EXPECT_GT(stats.renders, 1u);
    std::printf("[ pools     ] f12 needs %llu nodes in one band; with a 16 MiB binding: %u bands after %u renders\n",
                (unsigned long long)base_stats.nodes, stats.bands, stats.renders);
  }
  {  // a binding too small even for one row: an error, never a truncated frame
    fr::FrameOptions o = options();
    o.limits.binding_limit = 64ull * 64 * 4;  // the heads of a 64 x 64 frame and nothing more
    kit::Scene s(64, 64, 1);
    const Hash quad = s.quad_mesh({0, 0, 64, 64}, 5.0);
    for (int i = 0; i < 40; ++i)
      s.draw(s.quad_mesh({0, 0, 64, 64}, 5.0 + i), uint32_t(i + 1), S::RadiometricDomain::SceneReferred, true, {0, 0, 0}, 0.1, {1, 1, 1});
    (void)quad;
    cf::Built b;
    s.finish(b, "test:reinhard-w4", 4);
    fr::FrameRenderer r(*dev_, fr::testing::resolve(b.preset, dev_->caps()), o);
    try {
      r.render(input(b));
      ADD_FAILURE() << "a frame that cannot be exact was rendered";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("TIER1_POOL_EXHAUSTED")) << e.what();
    }
  }
}

TEST_P(FrameGpuTest, EntityFieldsNeverReachColour) {
  for (const char* n : {"f12", "swap-pixel-a", "k6-partial-coverage"}) {
    const cf::Built b = fixture(n).build();
    cf::Built scrambled = b;
    S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
    uint32_t k = 7777;
    for (auto& d : t.tier1->draws) d->entity = (k = k * 1664525u + 1013904223u) % 100000u + 1;
    for (auto& step : t.overlay->steps)
      for (auto& d : step->draws) d->entity = (k = k * 1664525u + 1013904223u) % 100000u + 1;
    scrambled.snapshot = pack(t);
    const fr::CpuFrame x = render(*dev_, b), y = render(*dev_, scrambled);
    EXPECT_EQ(x.rgba8, y.rgba8) << n;
    EXPECT_NE(x.entity, y.entity) << n;
  }
}

TEST_P(FrameGpuTest, ATwoDOnlyFrameEqualsTheSameOverlayBesideThreeDContent) {
  const cf::Built flat = stress(331, 197, false, true);
  cf::Built mixed = stress(331, 197, false, true);
  // The same overlay, and one opaque scene-referred quad in the lower-left corner.
  S::FrameSnapshotT t = unpack_snapshot(mixed.snapshot);
  kit::Scene s(331, 197, 1);
  s.draw(s.quad_mesh({10, 120, 90, 190}, 5.0), 1, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, {2, 1, 0.5});
  cf::Built q;
  s.finish(q, "test:reinhard-w4", 4);
  S::FrameSnapshotT qt = unpack_snapshot(q.snapshot);
  t.tier1 = std::move(qt.tier1);
  t.view->exposure_ev100 = qt.view->exposure_ev100;
  t.view->steps = std::move(qt.view->steps);
  mixed.snapshot = pack(t);
  for (auto& [h, v] : q.resources) mixed.resources.emplace(h, v);
  const fr::CpuFrame a = render(*dev_, flat), b = render(*dev_, mixed);
  size_t differ_outside = 0, differ_inside = 0;
  for (uint32_t y = 0; y < 197; ++y)
    for (uint32_t x = 0; x < 331; ++x) {
      const size_t i = (size_t(y) * 331 + x) * 4;
      const bool same = std::equal(&a.rgba8[i], &a.rgba8[i] + 4, &b.rgba8[i]);
      const bool inside = x >= 10 && x < 90 && y >= 120 && y < 190;
      (inside ? differ_inside : differ_outside) += !same;
    }
  EXPECT_EQ(differ_outside, 0u);
  EXPECT_GT(differ_inside, 0u);
}

TEST_P(FrameGpuTest, RefusesWhatK6aDoesNotDrawWithRegisteredDiagnostics) {
  auto refused = [&](const cf::Built& b, const std::string& code, const std::string& view = "") {
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&p);
    if (!view.empty()) p.settings->view_transform = view;
    try {
      fr::FrameRenderer r(*dev_, fr::testing::resolve(pack(p), dev_->caps()), options());
      r.render(input(b));
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains(code)) << code << ": " << e.what();
      return;
    }
    ADD_FAILURE() << "not refused: " << code;
  };
  // A view transform the table lacks: refused only where scene-referred content reads it.
  refused(fixture("k6-grey-card").build(), "FRAME_VIEW_TRANSFORM_UNAVAILABLE", "AgX");
  for (const char* n : {"k6-half-white-over-background", "swap-pixel-a-display"}) {
    const cf::Built b = fixture(n).build();
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&p);
    p.settings->view_transform = "AgX";
    fr::FrameRenderer r(*dev_, fr::testing::resolve(pack(p), dev_->caps()), options());
    const fr::CpuFrame agx = r.read(r.render(input(b)));
    EXPECT_EQ(agx.rgba8, render(*dev_, b).rgba8) << n << " under AgX";
  }
  {  // kernel geometry
    cf::Built b = fixture("k6-grey-card").build();
    S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
    S::KernelGeometryT k;
    k.kernel = std::make_unique<S::Hash256>();
    k.outputs = {0, 1, 2};
    k.u_samples = k.v_samples = 2;
    k.domain = std::make_unique<S::Vec4f>(0.f, 1.f, 0.f, 1.f);
    t.tier1->draws[0]->geometry.Set(std::move(k));
    b.snapshot = pack(t);
    refused(b, "TIER1_KERNEL_GEOMETRY_UNSUPPORTED");
  }
  {  // a snapshot outside its one encoding
    cf::Built b = fixture("tm-mean").build();
    S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
    t.overlay.reset();
    b.snapshot = pack(t);
    refused(b, "SNAPSHOT_INVALID");
  }
  {  // a mesh that is not among the resources
    cf::Built b = fixture("k6-grey-card").build();
    b.resources.clear();
    refused(b, "TIER1_RESOURCE_INVALID");
  }
  {  // an output transform other than sRGB, refused when the renderer is made
    const cf::Built b = fixture("k6-half-white-over-background").build();
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&p);
    p.settings->output_transform = "Rec.709";
    try {
      fr::FrameRenderer r(*dev_, fr::testing::resolve(pack(p), dev_->caps()), options());
      ADD_FAILURE() << "an output transform other than sRGB was accepted";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE")) << e.what();
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Backends, FrameGpuTest, ::testing::ValuesIn(backends()),
                         [](const auto& info) { return std::string(rhi::backendName(info.param)); });
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(FrameGpuTest);
