// The frame entry point on every backend this host has, under its validation (FD2: zero backend
// errors): every closed-form fixture of K4.b's registry (S3's and K6's) within FD15; the composite
// recomputed in float64 from the GPU's own intermediate buffers (each step's Y10 through the capture
// seam) within one code, for one step and for two steps in one run and in split runs; derived
// synchronisation bit-identical to oracle mode, also on frames where a pass has nothing to do; frames
// in flight bit-identical to one, each with its own Y10; pools too small ending in an exact frame or
// an error; a list longer than the resolve walks refused; meshes pinned while a frame needs them;
// the tie of a translucent and an opaque surface at one depth going to the later draw; the cull mode
// following the winding per step; a refused submit leaving the slot rotation as it was; entity fields
// kept out of colour; a 2D-only frame equal to the same overlay beside 3D content; the refusals.
// K6.b: the OpenColorIO views against OpenColorIO's CPU processor; a KernelGeometry draw against the
// same surface as a mesh; a Slug card of typeset text against the exact area of its outlines; the
// tile variant against abuf_px_cs, entity buffers included.
#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "closedform_render.h"
#include <palladion/ir/snapshot.h>
#include "palladion/reference/closedform.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/reference/exact.h"
#include "palladion/reference/pdl.h"
#include "palladion/reference/ocio_check.h"
#include "palladion/render/frame/frame.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/light_colour.h"
#include "palladion/ir/look.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/rhi/shader.h"
#include "palladion/rhi/testing.h"
#include "palladion/shaders/pld_tier1_shaders.h"
#include "palladion_typeset.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace kit = palladion::reference::closedform::kit;
namespace fr = palladion::render::frame;
namespace S = palladion::schema;
using palladion::ir::Hash;

namespace {

std::vector<rhi::Backend> backends() {
  const char* only = std::getenv("PLD_FRAME_GPU_BACKENDS");
  std::vector<rhi::Backend> out;
  for (rhi::Backend b : rhi::builtBackends())
    if (!only || std::string(only).find(rhi::backendName(b)) != std::string::npos) out.push_back(b);
  return out;
}

bool require_gpu() {
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  return v && std::string(v) == "1";
}

// What the last device() that returned none reported while it tried (the reason it has none).
std::string g_creation_errors;

// The backend's errors fail the running test, except those of a creation that returns no device:
// they are why it has none, and the caller's skip or failure names them. Recorded as failures, they
// would turn SetUp's skip into a run of the body on a null device (issue #2: a missing Vulkan driver).
std::unique_ptr<rhi::Device> device(rhi::Backend b, rhi::SyncMode sync = rhi::SyncMode::Derived) {
  auto live = std::make_shared<std::atomic<bool>>(false);
  auto held = std::make_shared<std::vector<std::string>>();  // written only during createDevice, on this thread
  rhi::DeviceOptions o;
  o.validation = true;
  o.sync = sync;
  o.onError = [live, held](const char* m) {
    if (*live)
      ADD_FAILURE() << "backend error: " << m;
    else
      held->emplace_back(m);
  };
  std::unique_ptr<rhi::Device> d = rhi::createDevice(b, o);
  g_creation_errors.clear();
  if (d) {
    *live = true;
    for (const std::string& m : *held) ADD_FAILURE() << "backend error: " << m;
  } else {
    for (const std::string& m : *held) g_creation_errors += (g_creation_errors.empty() ? "" : "; ") + m;
  }
  return d;
}

// One Vulkan device for the whole process, so the driver stays loaded between the tests' own
// devices: the loader unloads the ICD with the last instance, and NVIDIA's driver, loaded again,
// takes static TLS that glibc does not give back, so a process that creates a few dozen devices one
// after another fails to load it ("cannot allocate memory in static TLS block", seen on the L4).
class KeepTheDriverLoaded : public ::testing::Environment {
 public:
  void SetUp() override {
    for (rhi::Backend b : backends())
      if (b == rhi::Backend::Vulkan) {
        rhi::DeviceOptions o;
        o.validation = false;
        held_ = rhi::createDevice(b, o);
      }
  }
  void TearDown() override { held_.reset(); }

 private:
  std::unique_ptr<rhi::Device> held_;
};
[[maybe_unused]] const auto* const kKeepTheDriverLoaded = ::testing::AddGlobalTestEnvironment(new KeepTheDriverLoaded);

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

// The transparency variant the running test renders with (its parameter): every preset resolves to it.
std::string g_transparency;

rhi::ResolvedPreset resolve(std::span<const uint8_t> preset, const rhi::Caps& caps) {
  return fr::testing::resolve(preset, caps, g_transparency);
}

fr::FrameOptions options(uint32_t slots = 1) {
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 4;
  return o;
}

// Fails on the device errors since `seen`, naming the stage of the fixture they came after (the
// fixture's name is the caller's SCOPED_TRACE), and moves `seen` past them. Metal reports a GPU error
// only when its feedback is drained, which errorCount() does (device_mtl.mm), so a test that renders
// several fixtures looks after each stage; the count is cumulative, so each look compares with the
// last.
void expect_no_new_errors(rhi::Device& dev, uint32_t& seen, const char* stage) {
  const uint32_t now = dev.errorCount();
  EXPECT_EQ(now, seen) << now - seen << " device error(s) new after the " << stage;
  seen = now;
}

fr::CpuFrame render(rhi::Device& dev, const cf::Built& b, fr::FrameOptions o = options(), fr::FrameStats* stats = nullptr) {
  uint32_t seen = dev.errorCount();
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), o);
  const fr::FrameOutput out = r.render(input(b));
  expect_no_new_errors(dev, seen, "render");
  if (stats) *stats = out.stats;
  fr::CpuFrame f = r.read(out);
  expect_no_new_errors(dev, seen, "read");
  return f;
}

// A frame with what the fixtures lack: triangles at odd angles, opaque and translucent, scene- and
// display-referred, crossing pixels in every direction, under overlay rectangles at fractional
// positions, so 3D edges and overlay edges meet inside pixels (unresolved pixels whose b_s differ).
cf::Built stress(uint32_t W, uint32_t H, bool with_3d = true, bool with_overlay = true, uint32_t seed = 20261207) {
  kit::Scene s(W, H, 1);
  s.snapshot().view->background = std::make_unique<S::Vec3f>(0.10f, 0.15f, 0.25f);
  cf::Built b;
  std::mt19937 rng(seed);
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

// Y10 as the capture seam hands it over: per shutter step, copies of ow, s, edge and the store,
// recorded into the frame's encoder right after the step's composite (again on a re-render).
class Y10Capture {
 public:
  explicit Y10Capture(rhi::Device& dev) : dev_(dev) {}
  ~Y10Capture() {
    for (Step& st : steps_)
      for (rhi::Buffer* b : {st.ow, st.s, st.edge, st.store})
        if (b) dev_.destroy(b);
  }
  Y10Capture(const Y10Capture&) = delete;
  Y10Capture& operator=(const Y10Capture&) = delete;

  fr::CaptureFn fn() {
    return [this](rhi::CommandEncoder& e, const fr::StepCapture& c) {
      ++calls_;
      if (!c.backdrop) return;
      if (steps_.size() <= c.step) steps_.resize(c.step + 1);
      Step& st = steps_[c.step];
      st.w = c.backdrop->width;
      st.h = c.backdrop->height;
      st.row8 = (st.w * 8 + 255) / 256 * 256;
      st.row4 = (st.w * 4 + 255) / 256 * 256;
      sized(st.ow, uint64_t(st.row8) * st.h);
      sized(st.s, uint64_t(st.row8) * st.h);
      sized(st.edge, uint64_t(st.row4) * st.h);
      st.store_bytes = c.backdrop->store->desc.size;
      sized(st.store, st.store_bytes);
      e.copyTextureToBuffer(c.backdrop->ow, st.ow, 0, st.row8);
      e.copyTextureToBuffer(c.backdrop->s, st.s, 0, st.row8);
      e.copyTextureToBuffer(c.backdrop->edge, st.edge, 0, st.row4);
      e.copyBufferToBuffer(c.backdrop->store, 0, st.store, 0, st.store_bytes);
    };
  }
  uint32_t calls() const { return calls_; }
  size_t steps() const { return steps_.size(); }
  // How many of its buffers mapRead hands out (none of a frame whose submission failed).
  size_t readable() const {
    size_t n = 0;
    for (const Step& st : steps_)
      for (rhi::Buffer* b : {st.ow, st.s, st.edge, st.store}) n += b && dev_.mapRead(b);
    return n;
  }

  // Step k's backdrop parts at pixel i: (O, W, S) per 3D sample, all four equal where the pixel's
  // samples are (read after finish).
  struct Pixel {
    bool unresolved = false;
    double O[4][3], W[4], S[4][3];
  };
  Pixel at(size_t k, size_t i) const {
    const Step& st = steps_.at(k);
    const size_t x = i % st.w, y = i / st.w;
    const auto* ow = static_cast<const uint8_t*>(dev_.mapRead(st.ow)) + y * st.row8 + x * 8;
    const auto* sv = static_cast<const uint8_t*>(dev_.mapRead(st.s)) + y * st.row8 + x * 8;
    uint32_t e;
    std::memcpy(&e, static_cast<const uint8_t*>(dev_.mapRead(st.edge)) + y * st.row4 + x * 4, 4);
    Pixel p;
    if (e == 0) {
      uint16_t q[4], v[4];
      std::memcpy(q, ow, 8);
      std::memcpy(v, sv, 8);
      for (int j = 0; j < 4; ++j) {
        for (int c = 0; c < 3; ++c) {
          p.O[j][c] = h2d(q[c]);
          p.S[j][c] = h2d(v[c]);
        }
        p.W[j] = h2d(q[3]);
      }
      return p;
    }
    p.unresolved = true;
    const auto* store = static_cast<const uint32_t*>(dev_.mapRead(st.store));
    for (int j = 0; j < 4; ++j) {
      const uint32_t* w = &store[(size_t(e - 1) * 4 + size_t(j)) * 4];
      const double o[3] = {lo(w[0]), hi(w[0]), lo(w[1])}, sv3[3] = {lo(w[2]), hi(w[2]), lo(w[3])};
      for (int c = 0; c < 3; ++c) {
        p.O[j][c] = o[c];
        p.S[j][c] = sv3[c];
      }
      p.W[j] = hi(w[1]);
    }
    return p;
  }

 private:
  struct Step {
    rhi::Buffer *ow = nullptr, *s = nullptr, *edge = nullptr, *store = nullptr;
    uint64_t store_bytes = 0;
    uint32_t w = 0, h = 0, row8 = 0, row4 = 0;
  };
  void sized(rhi::Buffer*& b, uint64_t bytes) {
    if (b && b->desc.size >= bytes) return;
    if (b) dev_.destroy(b);
    b = dev_.createBuffer({bytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.y10"});
  }
  rhi::Device& dev_;
  std::vector<Step> steps_;
  uint32_t calls_ = 0;
};

struct Recompute {
  uint64_t pixels = 0, beyond_one = 0, unresolved = 0, unresolved_partial = 0, split_runs = 0, merged_runs = 0;
  int max_code = 0;
};

// The composite of FD10 in float64 from the GPU's own intermediates: each step's Y10 as captured and
// Y5 as the frame left it, by runs of equal overlay records, then compared with the frame's codes.
Recompute recompute(rhi::Device& dev, const fr::FrameOutput& out, const Y10Capture& y10, const fr::CpuFrame& frame,
                    const S::FrameSnapshot& snap) {
  const uint32_t W = out.width, H = out.height, n = out.stats.steps, ov = out.overlay.steps;
  const size_t np = size_t(W) * H;
  std::vector<uint32_t> y5 = ov ? read_buffer(dev, out.overlay.overlay, uint64_t(ov) * np * 16) : std::vector<uint32_t>();
  const auto bg = palladion::render::tier1::Tier1Pass::background_linear(*snap.view());
  const bool three_d = out.stats.tier1;
  EXPECT_EQ(y10.steps(), three_d ? size_t(n) : size_t(0));
  Recompute r;
  r.pixels = np;
  static const uint32_t kNone[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < np; ++i) {
    double acc[3] = {0, 0, 0};
    std::array<cf::Exposure, 4> run{};  // of each place, of the steps since the overlay's record changed
    uint32_t m = 0;
    const uint32_t* prev = nullptr;
    auto close = [&](const uint32_t* rec) {
      const double o_hat[3] = {lo(rec[0]), hi(rec[0]), lo(rec[1])}, a = hi(rec[1]);
      const double b[4] = {lo(rec[2]), hi(rec[2]), lo(rec[3]), hi(rec[3])};
      const double sum = 4 - b[0] - b[1] - b[2] - b[3];
      cf::Rgb B{};
      for (int j = 0; j < 4; ++j) {
        cf::Exposure e = run[size_t(j)];
        for (int c = 0; c < 3; ++c) e.O[size_t(c)] /= m, e.S[size_t(c)] /= m;
        e.W /= m, e.C /= m;
        const cf::Rgb seen = cf::place_picture(e, [](const cf::Rgb& L) { return cf::Rgb{fr::reinhard_w4(L[0]), fr::reinhard_w4(L[1]), fr::reinhard_w4(L[2])}; });
        for (size_t c = 0; c < 3; ++c) B[c] += (sum > 0 ? (1 - b[j]) / sum : 0.25) * seen[c];
      }
      for (size_t c = 0; c < 3; ++c)
        acc[c] += double(m) / n * (a == 0 ? B[c] : a == 1 ? cf::srgb_decode(o_hat[c]) : cf::srgb_decode(o_hat[c] + (1 - a) * cf::srgb_encode(B[c])));
      run = {};
      m = 0;
    };
    for (uint32_t k = 0; k < n; ++k) {
      const uint32_t* rec = ov ? &y5[((ov == n ? size_t(k) : 0) * np + i) * 4] : kNone;
      if (prev && ov == n && n > 1) {
        if (!std::equal(rec, rec + 4, prev)) {
          close(prev);
          ++r.split_runs;
        } else if (hi(rec[1]) > 0) {
          ++r.merged_runs;
        }
      }
      Y10Capture::Pixel px{};
      if (three_d) {
        px = y10.at(k, i);
        r.unresolved += px.unresolved;
        r.unresolved_partial += px.unresolved && !(lo(rec[2]) == hi(rec[2]) && hi(rec[2]) == lo(rec[3]) && lo(rec[3]) == hi(rec[3]));
      }
      for (size_t j = 0; j < 4; ++j) {
        cf::Exposure& e = run[j];
        // The closed forms work over sRGB's primaries, the brightness that they weigh with too.
        const cf::Rgb light = palladion::ir::from_light(cf::Rgb{px.S[j][0], px.S[j][1], px.S[j][2]});
        for (size_t c = 0; c < 3; ++c) e.O[c] += three_d ? px.O[j][c] : bg[c], e.S[c] += light[c];
        e.W += px.W[j];
        e.C += px.W[j] * (0.2126 * light[0] + 0.7152 * light[1] + 0.0722 * light[2]);
      }
      ++m;
      prev = rec;
    }
    close(prev);
    int worst = 0;
    for (int c = 0; c < 3; ++c) {
      const int want = int(std::floor(255.0 * cf::srgb_encode(std::clamp(acc[c], 0.0, 1.0)) + 0.5));
      worst = std::max(worst, std::abs(want - int(frame.rgba8[i * 4 + size_t(c)])));
    }
    r.max_code = std::max(r.max_code, worst);
    r.beyond_one += worst > 1;
  }
  return r;
}

// A two-step frame: 3D triangles visible in one step or both (so each step has its own Y10) under
// overlay rectangles that, when `overlay_moves`, sit elsewhere in step 1 (records equal in some
// pixels, a merged run, and different in others, split runs), else stay put (one run everywhere).
cf::Built two_steps(uint32_t W, uint32_t H, bool overlay_moves) {
  kit::Scene s(W, H, 2);
  s.snapshot().view->background = std::make_unique<S::Vec3f>(0.10f, 0.15f, 0.25f);
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> ux(0, W), uy(0, H), uc(0, 1);
  for (int i = 0; i < 16; ++i) {
    const double x0 = ux(rng) * 0.8, y0 = uy(rng) * 0.8;
    const kit::PixelRect rect{x0 + 0.37, y0 + 0.61, x0 + 0.37 + W / 4.0 * (0.3 + uc(rng)), y0 + 0.61 + H / 4.0 * (0.3 + uc(rng))};
    const bool translucent = i % 3 != 0;
    std::vector<bool> visible = i % 4 == 0 ? std::vector<bool>{true, false} : i % 4 == 1 ? std::vector<bool>{false, true} : std::vector<bool>{};
    const cf::Rgb c{uc(rng), uc(rng), uc(rng)};
    if (i % 5 == 2)
      s.draw(s.quad_mesh(rect, 2.0 + 20.0 * uc(rng)), uint32_t(i + 1), S::RadiometricDomain::DisplayReferred, translucent, c,
             translucent ? 0.4 : 1.0, {0, 0, 0}, visible);
    else
      s.draw(s.quad_mesh(rect, 2.0 + 20.0 * uc(rng)), uint32_t(i + 1), S::RadiometricDomain::SceneReferred, translucent, {0, 0, 0},
             translucent ? 0.5 : 1.0, {3 * c[0], 3 * c[1], 3 * c[2]}, visible);
  }
  for (int i = 0; i < 5; ++i) {
    const double x0 = ux(rng), y0 = uy(rng), w = W / 3.0 * uc(rng), h = H / 3.0 * uc(rng);
    const cf::Rgb c{uc(rng), uc(rng), uc(rng)};
    const double a = 0.25 + 0.7 * uc(rng);
    s.overlay_rect(0, {x0 + 0.3, y0 + 0.7, std::min<double>(W, x0 + 0.3 + w), std::min<double>(H, y0 + 0.7 + h)}, c, a, uint32_t(100 + i));
    const double dx = overlay_moves ? W / 9.0 : 0;
    s.overlay_rect(1, {std::min<double>(W, x0 + 0.3 + dx), y0 + 0.7, std::min<double>(W, x0 + 0.3 + w + dx), std::min<double>(H, y0 + 0.7 + h)}, c,
                   a, uint32_t(100 + i));
  }
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  return b;
}

// A frame of `n` shutter steps whose overlay differs in every step (so Y5 has n steps), each step
// with overlapping translucent rectangles at fractional positions (simple and complex wide tiles,
// so both resolve kernels run), beside opaque and translucent 3D quads when `with_3d`.
cf::Built shutter_frame(uint32_t W, uint32_t H, uint32_t n, bool with_3d) {
  kit::Scene s(W, H, n);
  s.snapshot().view->background = std::make_unique<S::Vec3f>(0.10f, 0.15f, 0.25f);
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> ux(0, W), uy(0, H), uc(0, 1);
  if (with_3d)
    for (int i = 0; i < 6; ++i) {
      const double x0 = ux(rng) * 0.7, y0 = uy(rng) * 0.7;
      const kit::PixelRect r{x0 + 0.41, y0 + 0.23, x0 + 0.41 + W / 4.0, y0 + 0.23 + H / 4.0};
      const bool translucent = i % 2 == 1;
      s.draw(s.quad_mesh(r, 2.0 + 20.0 * uc(rng)), uint32_t(i + 1), S::RadiometricDomain::SceneReferred, translucent, {0, 0, 0},
             translucent ? 0.5 : 1.0, {2 * uc(rng), 2 * uc(rng), 2 * uc(rng)});
    }
  for (int i = 0; i < 4; ++i) {
    const double x0 = ux(rng) * 0.6, y0 = uy(rng) * 0.6, w = W / 3.0 * (0.3 + uc(rng)), h = H / 3.0 * (0.3 + uc(rng));
    const cf::Rgb c{uc(rng), uc(rng), uc(rng)};
    for (uint32_t k = 0; k < n; ++k) {
      const double dx = k * W / 11.0;
      s.overlay_rect(k, {std::min<double>(W, x0 + 0.3 + dx), y0 + 0.7, std::min<double>(W, x0 + 0.3 + w + dx), std::min<double>(H, y0 + 0.7 + h)},
                     c, 0.3 + 0.6 * uc(rng), uint32_t(100 + i));
    }
  }
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  return b;
}

// A line of text from the typesetting library (Y6) on an in-world card, display-referred white over
// black at `px_per_em`, turned by `degrees` in the card's plane, under an orthographic camera whose
// world unit is one pixel; with the exact-area coverage of the same outlines, as delivered (cubic),
// in the same pixels (K4's reference, flattened at 0.001 px). Glyph j carries entity 100 + j when j
// is odd and none (the card's, 5) when it is even. `path_scale`: each path's points times it and each
// glyph's map's linear part divided by it, the same card in other path units.
struct SlugCard {
  cf::Built built;
  palladion::reference::CoverageResult oracle;
  std::vector<uint32_t> entity;  // per glyph
};
SlugCard slug_card(const std::string& text, double px_per_em, double degrees, double path_scale = 1.0) {
  PldTsRequest rq{};
  rq.kind = PLD_TS_TEXT;
  rq.source = {text.data(), text.size()};
  PldTsResults* res = nullptr;
  if (pld_typeset_batch(&rq, 1, &res) != PLD_TS_OK || res->results[0].status != PLD_TS_OK) {
    pld_typeset_free(res);
    throw std::runtime_error("typesetting failed");
  }
  const PldTsContent& ct = res->results[0].content;
  const double th = degrees * M_PI / 180.0, cs = std::cos(th) * px_per_em, sn = std::sin(th) * px_per_em;
  const double margin = 12;
  // The ink's turned bounds set the frame, with the ink's lower-left corner `margin` in.
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
  for (int q = 0; q < 4; ++q) {
    const double x = q & 1 ? ct.ink[2] : ct.ink[0], y = q & 2 ? ct.ink[3] : ct.ink[1];
    const double u = cs * x - sn * y, v = sn * x + cs * y;
    lo[0] = std::min(lo[0], u), lo[1] = std::min(lo[1], v), hi[0] = std::max(hi[0], u), hi[1] = std::max(hi[1], v);
  }
  const uint32_t W = uint32_t(std::ceil(hi[0] - lo[0] + 2 * margin)), H = uint32_t(std::ceil(hi[1] - lo[1] + 2 * margin));
  // content (em, y up) -> plane (pixels from the frame's lower-left corner, y up), offset by a
  // fraction so edges fall inside pixels.
  const double ox = margin - lo[0] + 0.37, oy = margin - lo[1] + 0.21;

  SlugCard out;
  kit::Scene sc(W, H, 1);
  auto card = std::make_unique<S::InWorldCardT>();
  card->entity = 5;
  {
    const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -float(W) / 2, -float(H) / 2, -10, 1};
    card->plane.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m)));
  }
  card->domain = S::RadiometricDomain::DisplayReferred;
  palladion::reference::pdl::DisplayList dl;
  dl.width = float(W);
  dl.height = float(H);
  dl.fps = 1;
  dl.frame_count = 1;
  dl.n_groups = 1;
  dl.groups.push_back({});
  dl.paints.push_back({});
  std::map<Hash, cf::Bytes> paths;
  for (size_t j = 0; j < ct.item_count; ++j) {
    const PldTsItem& it = ct.items[j];
    const PldTsOutline& o = res->outlines[it.outline];
    S::PathDataT pd;
    pd.verbs.assign(res->verbs + o.first_verb, res->verbs + o.first_verb + o.verb_count);
    for (uint32_t q = 0; q < o.point_count * 2; ++q) pd.points.push_back(double(res->points[size_t(o.first_point) * 2 + q]) * path_scale);
    const cf::Bytes bytes = pack(pd);
    const Hash h = palladion::ir::blake3(bytes);
    paths.emplace(h, bytes);
    // plane <- content <- outline
    const float* t = it.transform;
    const double m[6] = {cs * t[0] - sn * t[1], sn * t[0] + cs * t[1], cs * t[2] - sn * t[3],
                         sn * t[2] + cs * t[3], cs * t[4] - sn * t[5] + ox, sn * t[4] + cs * t[5] + oy};
    auto d = std::make_unique<S::Draw2DT>();
    d->entity = j % 2 ? uint32_t(100 + j) : 0;
    out.entity.push_back(j % 2 ? uint32_t(100 + j) : 5u);
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
    d->geometry.Set(std::move(g));
    const float mf[6] = {float(m[0]), float(m[1]), float(m[2]), float(m[3]), float(m[4]), float(m[5])};
    const float ms[6] = {float(m[0] / path_scale), float(m[1] / path_scale), float(m[2] / path_scale), float(m[3] / path_scale), mf[4], mf[5]};
    d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(ms));
    d->fill_rule = S::FillRule::NonZero;
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(1.0f, 1.0f, 1.0f, 1.0f);
    d->paint.Set(std::move(paint));
    d->opacity = 1.0f;
    card->draws.push_back(std::move(d));
    // The same outline and the same float map into K4's display list, whose pixels run y down.
    palladion::reference::pdl::Path p;
    p.verb_start = uint32_t(dl.verbs.size());
    p.verb_count = o.verb_count;
    p.point_start = uint32_t(dl.points.size() / 2);
    p.point_count = o.point_count;
    dl.verbs.insert(dl.verbs.end(), res->verbs + o.first_verb, res->verbs + o.first_verb + o.verb_count);
    dl.points.insert(dl.points.end(), res->points + size_t(o.first_point) * 2, res->points + size_t(o.first_point + o.point_count) * 2);
    dl.paths.push_back(p);
    palladion::reference::pdl::Node n;
    n.path = uint32_t(dl.paths.size() - 1);
    n.local = {mf[0], -mf[1], mf[2], -mf[3], mf[4], float(H) - mf[5]};
    dl.nodes.push_back(n);
  }
  pld_typeset_free(res);
  sc.snapshot().tier1->cards.push_back(std::move(card));
  sc.finish(out.built, "test:reinhard-w4", 4);
  for (auto& [h, bytes] : paths) out.built.resources.emplace(h, std::move(bytes));
  out.oracle = palladion::reference::exact_coverage(dl, 0, 1.0);
  return out;
}

// A card of unit-square glyphs (the path (0, 0)-(1, 1), its own resource) over a black background:
// `planes` the card's plane per shutter step (plane units -> pixels from the frame's lower-left
// corner, as slug_card's), each glyph a map, a paint and an opacity; scene-referred cards lit by
// one light from the camera's side of `lux`; `backdrop`: an opaque scene-referred wall behind the card;
// `edit` changes the scene before it is finished.
struct SquareGlyph {
  std::array<float, 6> map;
  cf::Rgb colour;
  float opacity = 1;
};
cf::Built square_card(uint32_t W, uint32_t H, const std::vector<std::array<double, 3>>& planes, S::RadiometricDomain domain,
                      const std::vector<SquareGlyph>& glyphs, float lux = 0, bool backdrop = false,
                      const std::function<void(kit::Scene&)>& edit = {}) {
  kit::Scene sc(W, H, uint32_t(planes.size()));
  sc.snapshot().view->background = std::make_unique<S::Vec3f>(0.0f, 0.0f, 0.0f);
  if (backdrop)
    sc.draw(sc.quad_mesh({0, 0, double(W), double(H)}, 20.0), 1, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, {0.05, 0.05, 0.05});
  S::PathDataT pd;
  pd.verbs = {uint8_t(S::PathVerb::MoveTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::LineTo),
              uint8_t(S::PathVerb::Close)};
  pd.points = {0, 0, 1, 0, 1, 1, 0, 1};
  const cf::Bytes bytes = pack(pd);
  const Hash h = palladion::ir::blake3(bytes);
  auto card = std::make_unique<S::InWorldCardT>();
  card->entity = 5;
  card->domain = domain;
  for (const auto& [scale, ox, oy] : planes) {  // pixels a plane unit, the plane's origin in pixels
    const float m[16] = {float(scale), 0, 0, 0, 0, float(scale), 0, 0, 0, 0, 1, 0, float(ox - W / 2.0), float(oy - H / 2.0), -10, 1};
    card->plane.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m)));
  }
  for (size_t j = 0; j < glyphs.size(); ++j) {
    auto d = std::make_unique<S::Draw2DT>();
    d->entity = uint32_t(100 + j);
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
    d->geometry.Set(std::move(g));
    d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(glyphs[j].map));
    d->fill_rule = S::FillRule::NonZero;
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(float(glyphs[j].colour[0]), float(glyphs[j].colour[1]), float(glyphs[j].colour[2]), 1.0f);
    d->paint.Set(std::move(paint));
    d->opacity = glyphs[j].opacity;
    card->draws.push_back(std::move(d));
  }
  sc.snapshot().tier1->cards.push_back(std::move(card));
  if (lux > 0) {
    sc.snapshot().tier1->lamps.push_back(palladion::ir::still_sun({0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, lux));
  }
  if (edit) edit(sc);
  cf::Built b;
  sc.finish(b, "test:reinhard-w4", 4);
  b.resources.emplace(h, bytes);
  return b;
}

// A backend and the transparency variant of tier1.transparency the test renders with.
struct Param {
  rhi::Backend backend;
  std::string variant;
};

std::vector<Param> params() {
  std::vector<Param> out;
  for (rhi::Backend b : backends()) {
    out.push_back({b, std::string(palladion::render::tier1::kAbufPxCs)});
    if (b == rhi::Backend::Metal) out.push_back({b, std::string(palladion::render::tier1::kTile)});
  }
  return out;
}

class FrameGpuTest : public ::testing::TestWithParam<Param> {
 protected:
  rhi::Backend backend() const { return GetParam().backend; }
  void SetUp() override {
    g_transparency = GetParam().variant;
    // No device: a skip naming the backend, or under PALLADION_REQUIRE_GPU=1 (the gate's GPU jobs) a
    // failure, so a gate host cannot pass by skipping. Either way the body does not run (issue #2).
    dev_ = device(backend());
    if (!dev_) {
      const std::string why = std::string("no ") + rhi::backendName(backend()) + " device (rhi::createDevice: " +
                              (g_creation_errors.empty() ? std::string("none returned") : g_creation_errors) +
                              "; PLD_FRAME_GPU_BACKENDS names the backends to run)";
      if (require_gpu()) FAIL() << why << ", and PALLADION_REQUIRE_GPU=1";
      GTEST_SKIP() << why;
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
  const std::vector<cf::Result> results = cf::run([&](const cf::RenderInput& in) {
    SCOPED_TRACE(in.name);
    uint32_t seen = dev_->errorCount();
    cf::Rendered f = fr::testing::render(*dev_, in, {}, g_transparency);
    expect_no_new_errors(*dev_, seen, "render and read");
    return f;
  });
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
  frames.emplace_back("two steps, one run", two_steps(331, 197, false));
  frames.emplace_back("two steps, split runs", two_steps(331, 197, true));
  uint64_t partial = 0;
  for (const auto& [name, b] : frames) {
    SCOPED_TRACE(name);
    uint32_t seen = dev_->errorCount();
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    Y10Capture y10(*dev_);
    fr::FrameInput in = input(b);
    in.capture = y10.fn();
    const fr::FrameOutput out = r.render(in);
    expect_no_new_errors(*dev_, seen, "render (its Y10 captures recorded in it)");
    const fr::CpuFrame frame = r.read(out);
    expect_no_new_errors(*dev_, seen, "read");
    EXPECT_EQ(y10.calls(), out.stats.steps * out.stats.renders) << name << ": the capture is called per step and per render";
    const Recompute rc = recompute(*dev_, out, y10, frame, *flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data()));
    expect_no_new_errors(*dev_, seen, "recompute's reads (Y5, the captured Y10)");
    EXPECT_EQ(rc.beyond_one, 0u) << name << ": largest difference " << rc.max_code;
    partial += rc.unresolved_partial;
    if (name == "two steps, one run") {
      EXPECT_EQ(out.stats.steps_3d, 2u);
      EXPECT_EQ(out.overlay.steps, 1u) << "an overlay equal in both steps is one Y5 step (FD6)";
    }
    if (name == "two steps, split runs") {
      EXPECT_EQ(out.stats.steps_3d, 2u);
      EXPECT_EQ(out.overlay.steps, 2u);
      EXPECT_GT(rc.split_runs, 0u);
      EXPECT_GT(rc.merged_runs, 0u);
    }
    std::printf("[ recompute ] %s: max %d code(s), %llu unresolved pixel-steps, %llu under an overlay whose b_s differ, %llu split, %llu merged\n",
                name.c_str(), rc.max_code, (unsigned long long)rc.unresolved, (unsigned long long)rc.unresolved_partial,
                (unsigned long long)rc.split_runs, (unsigned long long)rc.merged_runs);
  }
  EXPECT_GT(partial, 0u) << "no pixel exercised the correlated resolve inside a pixel";
}

TEST_P(FrameGpuTest, DerivedSynchronisationIsBitIdenticalToOracleModeIncludingPassesWithNothingToDo) {
  std::unique_ptr<rhi::Device> oracle = device(backend(), rhi::SyncMode::Oracle);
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
  frames.emplace_back("slug card", slug_card("Sphinx of black quartz", 17.0, 5.0).built);
  for (const auto& [name, b] : frames) {
    SCOPED_TRACE(name);
    expect_same(render(*dev_, b), render(*oracle, b), name);
  }
  EXPECT_EQ(oracle->errorCount(), 0u);
}

TEST_P(FrameGpuTest, ThreeFramesInFlightAreBitIdenticalToOne) {
  // Frames of one preset (f12's: 1920 x 1080, one step) that differ, rendered with one slot, then
  // with three in flight: a slot comes round again only after its frame was finished.
  const std::vector<cf::Built> frames = {fixture("f12").build(), stress(1920, 1080), fixture("swap-pixel-a").build(),
                                         slug_card("Sphinx of black quartz", 17.0, 5.0).built};
  std::vector<fr::CpuFrame> one;
  {
    fr::FrameRenderer r(*dev_, resolve(frames[0].preset, dev_->caps()), options(1));
    uint32_t seen = dev_->errorCount();
    for (const cf::Built& b : frames) {
      SCOPED_TRACE("one slot, frame " + std::to_string(one.size()));
      const fr::FrameOutput out = r.render(input(b));
      expect_no_new_errors(*dev_, seen, "render");
      one.push_back(r.read(out));
      expect_no_new_errors(*dev_, seen, "read");
    }
  }
  fr::FrameRenderer r(*dev_, resolve(frames[0].preset, dev_->caps()), options(3));
  std::vector<std::pair<fr::Ticket, size_t>> queue;
  size_t finished = 0;
  uint32_t seen = dev_->errorCount();
  auto finish_front = [&] {
    SCOPED_TRACE("in flight, frame " + std::to_string(finished) + " (fixture " + std::to_string(queue.front().second) + ")");
    const fr::FrameOutput out = r.finish(queue.front().first);
    expect_no_new_errors(*dev_, seen, "render (submitted with up to two others in flight, finished)");
    const fr::CpuFrame f = r.read(out);
    expect_no_new_errors(*dev_, seen, "read");
    expect_same(f, one[queue.front().second], "in flight, frame " + std::to_string(finished++));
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
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
    try {
      r.render(input(b));
      ADD_FAILURE() << "a frame that cannot be exact was rendered";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("TIER1_POOL_EXHAUSTED")) << e.what();
    }
  }
}

// K6.e: a node allocation counter is 32 bits, and at any fragment count no node index is issued twice
// and a pass that ran out of nodes says so. Each counter (abuf_px_cs: one; tile: each of its
// kTileStripes stripes, all asked for the same) starts kMargin below 2^32 (Limits::test_counter_seed),
// as if 2^32 - kMargin nodes had been asked for already, and the frame asks it for more than kMargin,
// so every allocation finds its pool exhausted:
//  * the first recording issues no node: each counter ends where it started (an allocation that took
//    its increment and kept it would carry the counter past 2^32, where it issues node 0 and indices
//    from 1 again), and its refusals are the frame's whole demand;
//  * with the low word of each refusal count started where those refusals end it at 2^32
//    (Limits::test_refused_seed), the count carries into its high word and the recording still says
//    the pool ran out;
//  * through the frame entry point the frame is recorded again and is exact.
// The test's precondition: a counter rises above its start by the allocations in flight at once, up to
// the invocations the GPU holds resident, so the seed's headroom (kMargin) has to exceed those. A
// device with more resident invocations than kMargin carries the counter past 2^32 by the rollback's
// own in-flight increments, and the test fails there although the allocator is right. Production
// never meets this: its headroom is 2^32 minus the capacity (at most 2^29 abuf nodes, 2^32 words over
// 5 for a tile pool). Measured: on an NVIDIA L40S on driver 570.211.01 the threshold lies between
// 2^17 and 2^18 (a 2^17 margin failed 3 times in 3, 2^18 passed 3 in 3).
//  * abuf_px_cs: kMargin 2^20, under its counter's demand (about 2.1M nodes), so an allocator that
//    keeps its increment still wraps here.
//  * tile (Metal): kMargin 7/8 of a stripe's demand (200,704 of 229,376), which still leaves an
//    allocator that keeps its increment to wrap.
TEST_P(FrameGpuTest, ANodeCounterPastTwoToThe32IssuesNoNodeTwiceAndReportsTheOverflow) {
  namespace t1 = palladion::render::tier1;
  const bool tile = GetParam().variant == t1::kTile;
  constexpr uint32_t W = 1024, H = 512;
  // A tile stripe holds 1/64 of the pixels (16 x 16 screen tiles, W a multiple of 64 tiles: every
  // stripe the same share) and allocates every layer of a sample after its first: 8192 x 4 x 7.
  const uint32_t layers = tile ? 8 : 4, counters = tile ? 64 : 1;
  const uint32_t kMargin = tile ? uint32_t(W) * H * 4 * (layers - 1) / counters / 8 * 7 : 1u << 20;
  kit::Scene s(W, H, 1);
  for (uint32_t i = 0; i < layers; ++i)
    s.draw(s.quad_mesh({0, 0, double(W), double(H)}, 5.0 + i), i + 1, S::RadiometricDomain::DisplayReferred, true,
           {0.1 + 0.1 * i, 0.9 - 0.1 * i, 0.5}, 0.2, {0, 0, 0});
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  t1::Limits lim;
  lim.initial_nodes = tile ? uint64_t(64) << 18 : uint64_t(1) << 22;  // every node fits: one recording
  lim.binding_limit = 512ull << 20;  // the most a recording that asks for 2^32 nodes grows the pool to
  // The first recording of a pass made with `l`: what it asked of the pools.
  auto first_recording = [&](const t1::Limits& l) {
    t1::Tier1Pass pass(*dev_, W, H, 1, l, GetParam().variant);
    t1::PreparedPtr p = pass.prepare(*flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data()), 1, input(b).resources);
    pass.begin(0, *p);
    rhi::CommandEncoder* e = dev_->beginCommands();
    pass.record(*e, 0, *p, 0);
    dev_->wait(dev_->submit(e));
    return pass.check(0);
  };
  const t1::Usage clean = first_recording(lim);
  ASSERT_FALSE(clean.overflow);
  ASSERT_EQ(clean.refused, 0u);
  // The frame's demand: a tile sample takes every layer after its first; abuf_px_cs's one counter
  // also counts the fragments of the quads' diagonals, so it is read from the clean recording.
  const uint64_t demand = tile ? uint64_t(W) * H * 4 * (layers - 1) : clean.issued;
  if (tile) ASSERT_EQ(clean.issued * counters, demand) << "the stripes are not asked for the same";
  ASSERT_GT(demand / counters, kMargin) << "a counter is asked for too few nodes to wrap";

  lim.test_counter_seed = 0u - kMargin;
  const t1::Usage seeded = first_recording(lim);
  EXPECT_TRUE(seeded.overflow) << "the recording that ran out of nodes did not say so";
  // Nodes issued and fewer refusals than the demand are what a counter that wrapped past 2^32 leaves:
  // the allocator keeping its increment, or more allocations in flight at once than the seed's headroom
  // (the precondition). They are evidence of a wrap, not proof of one.
  const std::string wrapped = seeded.issued != 0 && seeded.refused < demand
      ? "; this is consistent with the counter wrapping past 2^32. Either an allocation kept its increment, "
        "or this device holds more than " + std::to_string(kMargin) + " allocations in flight at once, the "
        "seed's headroom (the test's precondition, not the allocator's). kMargin has to stay below a "
        "counter's demand, so a device that needs more headroom needs a larger frame here"
      : "";
  EXPECT_EQ(seeded.issued, 0u) << "a counter past its capacity issued nodes (it moved from where it started)" << wrapped;
  EXPECT_EQ(seeded.refused, demand) << "the refusals are not the frame's demand" << wrapped;

  lim.test_refused_seed = uint32_t(0u - uint32_t(demand / counters));  // the refusals end each low word at 2^32
  const t1::Usage carried = first_recording(lim);
  EXPECT_TRUE(carried.overflow) << "2^32 refusals read as none";
  EXPECT_EQ(carried.refused, uint64_t(counters) << 32) << "a refusal count did not carry into its high word";

  fr::FrameOptions o = options();
  o.limits.initial_nodes = lim.initial_nodes;
  fr::FrameStats base_stats;
  const fr::CpuFrame base = render(*dev_, b, o, &base_stats);
  ASSERT_EQ(base_stats.renders, 1u);
  o.limits.test_counter_seed = 0u - kMargin;
  fr::FrameStats stats;
  expect_same(render(*dev_, b, o, &stats), base, "counters started kMargin below 2^32");
  EXPECT_GT(stats.renders, 1u) << "the frame that ran out of nodes was not recorded again";
}

// A node binding that holds only the sentinel (node 0, never issued; for tile one per stripe) is
// kept at that, within the caller's binding limit, and a frame that needs a node is refused; one
// that holds not even the sentinel is refused before anything is recorded.
TEST_P(FrameGpuTest, ANodeBindingThatHoldsOnlyTheSentinelIsKeptWithinTheLimitAndRefused) {
  namespace t1 = palladion::render::tier1;
  const bool tile = GetParam().variant == t1::kTile;
  const uint64_t sentinel = tile ? 64 * 20 : 32;  // the smallest pool's bytes
  kit::Scene s(1, 1, 1);
  for (uint32_t i = 0; i < 2; ++i)  // two layers: one at a tile sample stays in tile memory
    s.draw(s.quad_mesh({0, 0, 1, 1}, 5.0 + i), i + 1, S::RadiometricDomain::DisplayReferred, true, {0.5, 0.5, 0.5}, 0.5, {0, 0, 0});
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  fr::FrameOptions o = options();
  o.limits.binding_limit = sentinel;
  {
    t1::Tier1Pass pass(*dev_, 1, 1, 1, o.limits, GetParam().variant);
    EXPECT_EQ(pass.node_capacity(), tile ? 64u : 1u);
  }
  try {
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
    r.render(input(b));
    ADD_FAILURE() << "a frame whose nodes do not fit was rendered";
  } catch (const fr::Refused& e) {
    EXPECT_TRUE(e.diagnostics.contains("TIER1_POOL_EXHAUSTED")) << e.what();
  }
  o.limits.binding_limit = sentinel - 1;
  EXPECT_THROW(t1::Tier1Pass(*dev_, 1, 1, 1, o.limits, GetParam().variant), t1::Refused);
  // At submit, where the pass is made, before anything is recorded: 1 x 1, where abuf_px_cs's list
  // heads fit, and 64 x 64, where they do not either.
  auto refused_at_submit = [&](const cf::Built& f, uint64_t limit, const std::string& what) {
    fr::FrameOptions lo = options();
    lo.limits.binding_limit = limit;
    fr::FrameRenderer r(*dev_, resolve(f.preset, dev_->caps()), lo);
    try {
      r.submit(input(f));
      ADD_FAILURE() << what << ": submitted";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("TIER1_POOL_EXHAUSTED")) << what << ": " << e.what();
    }
  };
  refused_at_submit(b, sentinel - 1, "1 x 1, a binding below the sentinel");
  kit::Scene big(64, 64, 1);
  for (uint32_t i = 0; i < 2; ++i)
    big.draw(big.quad_mesh({0, 0, 64, 64}, 5.0 + i), i + 1, S::RadiometricDomain::DisplayReferred, true, {0.5, 0.5, 0.5}, 0.5, {0, 0, 0});
  cf::Built bb;
  big.finish(bb, "test:reinhard-w4", 4);
  refused_at_submit(bb, sentinel - 1, "64 x 64, a binding below the sentinel and the list heads");
  // A binding that holds the sentinel and not abuf_px_cs's list heads (64 x 64 x 4 bytes): refused at
  // submit for abuf_px_cs; tile has no heads, and refuses the frame at finish (its nodes do not fit).
  if (!tile) {
    refused_at_submit(bb, 64 * 64 * 4 - 1, "64 x 64, a binding below the list heads");
  } else {
    fr::FrameOptions lo = options();
    lo.limits.binding_limit = sentinel;
    fr::FrameRenderer r(*dev_, resolve(bb.preset, dev_->caps()), lo);
    const fr::Ticket t = r.submit(input(bb));
    try {
      r.finish(t);
      ADD_FAILURE() << "a frame whose nodes do not fit was finished";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("TIER1_POOL_EXHAUSTED")) << e.what();
    }
  }
}

TEST_P(FrameGpuTest, EntityFieldsNeverReachColour) {
  for (const char* n : {"f12", "swap-pixel-a", "k6-partial-coverage"}) {
    SCOPED_TRACE(n);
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

// A frame without the entity buffer (FrameInput::entity = false, the default) declares no entity
// binding in any pass, at 1 and at 3 shutter steps, and its colour is the frame's with the buffer.
// Each frame renders on a device of its own, the one without the buffer on a device that has drawn
// nothing before: Metal keeps one compute argument table per device, so a binding set by an earlier
// pass would hide a pass that declares one nobody set. Without the buffer the frame records no more
// synchronisation of any kind than with it (no pass declares a write it does not make: the
// composite's variants, composite_common.slang); the deltas are printed for the record.
static rhi::SyncCounters operator-(const rhi::SyncCounters& a, const rhi::SyncCounters& b) {
  rhi::SyncCounters d;
  d.passes = a.passes - b.passes;
  d.barriers = a.barriers - b.barriers;
  d.fullBarriers = a.fullBarriers - b.fullBarriers;
  d.layoutBarriers = a.layoutBarriers - b.layoutBarriers;
  d.memoryDependencies = a.memoryDependencies - b.memoryDependencies;
  d.executionDependencies = a.executionDependencies - b.executionDependencies;
  d.layoutTransitions = a.layoutTransitions - b.layoutTransitions;
  d.hostBarriers = a.hostBarriers - b.hostBarriers;
  d.queueWaits = a.queueWaits - b.queueWaits;
  d.stagingChunks = a.stagingChunks - b.stagingChunks;
  return d;
}

static std::string counters_text(const rhi::SyncCounters& c) {
  return "passes " + std::to_string(c.passes) + " barriers " + std::to_string(c.barriers) + " full " + std::to_string(c.fullBarriers) +
         " layout-barriers " + std::to_string(c.layoutBarriers) + " memory " +
         std::to_string(c.memoryDependencies) + " execution " + std::to_string(c.executionDependencies) + " layout " +
         std::to_string(c.layoutTransitions) + " host " + std::to_string(c.hostBarriers);
}

static void expect_no_entity_binding(rhi::Backend backend, bool with_3d) {
  for (uint32_t n : {1u, 3u}) {
    const cf::Built b = shutter_frame(157, 93, n, with_3d);
    const std::string what = std::string(with_3d ? "with Tier-1 content" : "2D-only") + ", " + std::to_string(n) + " steps";
    fr::CpuFrame without, with;
    rhi::SyncCounters sync_without, sync_with;
    {
      auto dev = device(backend);
      ASSERT_TRUE(dev) << what;
      fr::FrameRenderer r(*dev, resolve(b.preset, dev->caps()), options());
      const rhi::SyncCounters before = dev->syncCounters();
      const fr::FrameOutput out = r.render(input(b, false));
      EXPECT_EQ(out.stats.tier1, with_3d) << what;
      EXPECT_EQ(out.stats.steps, n) << what;
      EXPECT_EQ(out.stats.overlay_steps, n) << what;
      EXPECT_EQ(out.entity, nullptr) << what;
      EXPECT_EQ(out.overlay.entity, nullptr) << what;
      without = r.read(out);
      sync_without = dev->syncCounters() - before;
      EXPECT_EQ(dev->errorCount(), 0u) << what;
    }
    {
      auto dev = device(backend);
      ASSERT_TRUE(dev) << what;
      fr::FrameRenderer r(*dev, resolve(b.preset, dev->caps()), options());
      const rhi::SyncCounters before = dev->syncCounters();
      with = r.read(r.render(input(b, true)));
      sync_with = dev->syncCounters() - before;
      EXPECT_EQ(dev->errorCount(), 0u) << what;
    }
    EXPECT_TRUE(without.entity.empty()) << what;
    EXPECT_FALSE(with.entity.empty()) << what;
    EXPECT_EQ(without.rgba8, with.rgba8) << what << ": colour differs with the entity buffer";
    EXPECT_LE(sync_without.passes, sync_with.passes) << what;
    EXPECT_LE(sync_without.barriers, sync_with.barriers) << what;
    EXPECT_LE(sync_without.fullBarriers, sync_with.fullBarriers) << what;
    EXPECT_LE(sync_without.layoutBarriers, sync_with.layoutBarriers) << what;
    EXPECT_LE(sync_without.memoryDependencies, sync_with.memoryDependencies) << what;
    EXPECT_LE(sync_without.executionDependencies, sync_with.executionDependencies) << what;
    EXPECT_LE(sync_without.layoutTransitions, sync_with.layoutTransitions) << what;
    EXPECT_LE(sync_without.hostBarriers, sync_with.hostBarriers) << what;
    EXPECT_LE(sync_without.queueWaits, sync_with.queueWaits) << what;
    std::printf("[ sync ] %s, %s: without the entity buffer %s; with it %s\n", g_transparency.c_str(), what.c_str(),
                counters_text(sync_without).c_str(), counters_text(sync_with).c_str());
  }
}

TEST_P(FrameGpuTest, ATwoDOnlyFrameWithoutTheEntityBufferDeclaresNoEntityBinding) {
  expect_no_entity_binding(GetParam().backend, false);
}

TEST_P(FrameGpuTest, AFrameWithTierOneContentWithoutTheEntityBufferDeclaresNoEntityBinding) {
  expect_no_entity_binding(GetParam().backend, true);
}

// FD10 and FD15: each OpenColorIO view of the table within one 8-bit code of OpenColorIO's CPU
// processor (K4.a's comparison) on K4's registered patch set, every patch an opaque emissive pixel
// rendered through the frame entry point (radiance as the 3D pass stores it, in half floats). No surface
// emits less than nothing, so a patch with a negative channel cannot be drawn and is left out.
TEST_P(FrameGpuTest, EachOpenColorIOViewIsWithinOneCodeOfItsCpuProcessorOnK4sPatchSet) {
  namespace oc = palladion::reference::ocio;
  // As K4's tone_map() names them (closedform.cpp); a view added to the table needs its line here.
  const std::map<std::string, oc::View> cpu = {
      {"AgX", {PLD_FRAME_COLOUR_DIR "/agx.ocio", "Linear Rec.709 (sRGB)", "sRGB - Display", "AgX"}},
      {"ACES 2.1",
       {"ocio://cg-config-v5.0.0_aces-v2.1_ocio-v2.6", "Linear Rec.709 (sRGB)", "sRGB - Display", "ACES 2.0 - SDR 100 nits (Rec.709)"}}};
  const std::vector<oc::Patch> patches = oc::patches();
  const uint32_t W = oc::kPatchWidth, H = uint32_t(patches.size()) / W;
  kit::Scene s(W, H, 1);
  for (uint32_t i = 0; i < patches.size(); ++i) {
    const double x = i % W, y = i / W;
    const cf::Rgb e{patches[i].rgb[0], patches[i].rgb[1], patches[i].rgb[2]};
    s.draw(s.quad_mesh({x, y, x + 1, y + 1}, 10), 0, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, e);
  }
  const auto drawn = [&](size_t i) { return std::ranges::all_of(patches[i].rgb, [](double c) { return c >= 0; }); };
  size_t seen = 0;
  for (const fr::ViewTransformEntry& v : fr::view_transforms()) {
    if (v.kind != fr::ViewTransformKind::OpenColorIO) {
      if (v.name.starts_with("test:") || v.name.ends_with(palladion::ir::kOnPq)) continue;  // the closed-form fixtures hold it, and pld_looks_gpu_test
      SCOPED_TRACE(std::string(v.name));
      cf::Built b;
      s.finish(b, std::string(v.name), 4);
      const fr::CpuFrame f = render(*dev_, b);
      const cf::ToneMap want = cf::tone_map(std::string(v.name), kit::Scene::unit_exposure_ev100());
      int worst = 0;
      size_t at = 0;
      for (size_t i = 0; i < patches.size(); ++i) {
        if (!drawn(i)) continue;
        const cf::Rgb w = want({patches[i].rgb[0], patches[i].rgb[1], patches[i].rgb[2]});
        for (size_t k = 0; k < 3; ++k)
          if (const int d = std::abs(int(f.rgba8[i * 4 + k]) - int(std::floor(255 * cf::srgb_encode(w[k]) + 0.5))); d > worst) worst = d, at = i;
      }
      EXPECT_LE(worst, 1) << "worst patch " << at << " (" << patches[at].group << ")";
      std::printf("[ view ] %s: %zu patches, largest difference %d codes\n", std::string(v.name).c_str(), patches.size(), worst);
      continue;
    }
    ++seen;
    const auto it = cpu.find(std::string(v.name));
    ASSERT_NE(it, cpu.end()) << v.name << " has no CPU view in this test";
    SCOPED_TRACE(std::string(v.name));
    cf::Built b;
    s.finish(b, std::string(v.name), 4);
    fr::CpuFrame f = render(*dev_, b);
    const auto expected = oc::expected_codes(it->second);
    for (size_t i = 0; i < patches.size(); ++i)
      if (!drawn(i)) std::copy_n(expected.codes.v.begin() + i * 3, 3, f.rgba8.begin() + i * 4);
    const oc::Comparison c = oc::compare(expected, palladion::reference::ImageU8{int(W), int(H), 4, f.rgba8});
    EXPECT_LE(c.max_abs_code, 1) << v.name << ": worst patch " << c.worst_patch << " ("
                                 << patches[size_t(c.worst_patch)].group << "), " << c.patches_beyond_1 << " beyond one code";
    EXPECT_EQ(c.patches_compared, patches.size());
    std::printf("[ view ] %s: %zu patches, largest difference %d codes\n", std::string(v.name).c_str(), c.patches_compared,
                c.max_abs_code);
  }
  EXPECT_EQ(seen, cpu.size());
}

TEST_P(FrameGpuTest, RefusesWhatTheFrameDoesNotDrawWithRegisteredDiagnostics) {
  auto refused = [&](const cf::Built& b, const std::string& code, const std::string& view = "") {
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&p);
    if (!view.empty()) p.settings->view_transform = view;
    try {
      fr::FrameRenderer r(*dev_, resolve(pack(p), dev_->caps()), options());
      r.render(input(b));
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains(code)) << code << ": " << e.what();
      return;
    }
    ADD_FAILURE() << "not refused: " << code;
  };
  // A view transform the table lacks: refused only where scene-referred content reads it. A frame
  // nothing scene-referred reaches renders the same under every name, in the table or not.
  refused(fixture("k6-grey-card").build(), "FRAME_VIEW_TRANSFORM_UNAVAILABLE", "no-such-view");
  for (const char* n : {"k6-half-white-over-background", "swap-pixel-a-display"})
    for (const char* view : {"AgX", "ACES 2.1", "no-such-view"}) {
      SCOPED_TRACE(std::string(n) + " under " + view);
      const cf::Built b = fixture(n).build();
      S::PresetT p;
      flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&p);
      p.settings->view_transform = view;
      uint32_t seen = dev_->errorCount();
      fr::FrameRenderer r(*dev_, resolve(pack(p), dev_->caps()), options());
      const fr::FrameOutput out = r.render(input(b));
      expect_no_new_errors(*dev_, seen, "render");
      const fr::CpuFrame f = r.read(out);
      expect_no_new_errors(*dev_, seen, "read");
      EXPECT_EQ(f.rgba8, render(*dev_, b).rgba8) << n << " under " << view;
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
    refused(b, "TIER1_RESOURCE_INVALID");  // its ExprGraph is not among the resources
  }
  {  // card draws Tier 1 cannot fill, and a path that is not finite
    const SlugCard c = slug_card("Ab", 12.0, 0.0);
    auto with = [&](const std::function<void(S::Draw2DT&)>& change) {
      cf::Built b = c.built;
      S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
      change(*t.tier1->cards[0]->draws[1]);
      b.snapshot = pack(t);
      return b;
    };
    refused(with([](S::Draw2DT& d) { d.stroke = std::make_unique<S::StrokeT>(); }), "TIER1_CARD_UNSUPPORTED");
    refused(with([](S::Draw2DT& d) { d.opacity = 1.5f; }), "TIER1_CARD_UNSUPPORTED");
    refused(with([](S::Draw2DT& d) { d.blend = S::BlendMode::Multiply; }), "TIER1_CARD_UNSUPPORTED");
    for (const S::DrawGroup& g : {S::DrawGroup(0, 2, 0, S::MaskKind::None, false, false, S::BlendMode::Normal, 0.5f),
                                  S::DrawGroup(0, 2, 0, S::MaskKind::None, true, false, S::BlendMode::Normal, 1.f),
                                  S::DrawGroup(0, 2, 1, S::MaskKind::Alpha, false, false, S::BlendMode::Normal, 1.f)}) {  // a fade, a clip, a mask
      cf::Built b = c.built;
      S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
      ASSERT_EQ(t.tier1->cards[0]->draws.size(), 2u);
      t.tier1->cards[0]->groups = {g};
      b.snapshot = pack(t);
      refused(b, "TIER1_CARD_UNSUPPORTED");
    }
    refused(with([](S::Draw2DT& d) {
              S::InlinePathT ip;
              ip.verbs = {0, 1, 1, 4};
              ip.points = {S::Vec2f(0, 0), S::Vec2f(1, 0), S::Vec2f(0, std::numeric_limits<float>::infinity())};
              d.geometry.Set(std::move(ip));
            }),
            "TIER1_RESOURCE_INVALID");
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
      fr::FrameRenderer r(*dev_, resolve(pack(p), dev_->caps()), options());
      ADD_FAILURE() << "an output transform other than sRGB was accepted";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE")) << e.what();
    }
  }
}

// Each frame's Y10 is its own: with two frames in flight and pools so small that finish renders
// each again, what the capture seam saw of each equals what it saw of the frame rendered alone.
TEST_P(FrameGpuTest, EachFrameInFlightCapturesItsOwnY10) {
  const cf::Built a = stress(256, 160, true, true, 1), b = stress(256, 160, true, true, 2);
  auto alone = [&](const cf::Built& x, Y10Capture& cap) {
    fr::FrameRenderer r(*dev_, resolve(x.preset, dev_->caps()), options());
    fr::FrameInput in = input(x);
    in.capture = cap.fn();
    return r.read(r.render(in));
  };
  Y10Capture ra(*dev_), rb(*dev_);
  const fr::CpuFrame fa = alone(a, ra), fb = alone(b, rb);
  fr::FrameOptions o = options(2);
  o.limits.initial_nodes = 1000;
  o.limits.initial_store = 64;
  fr::FrameRenderer r(*dev_, resolve(a.preset, dev_->caps()), o);
  Y10Capture ca(*dev_), cb(*dev_);
  fr::FrameInput ia = input(a), ib = input(b);
  ia.capture = ca.fn();
  ib.capture = cb.fn();
  const fr::Ticket ta = r.submit(ia), tb = r.submit(ib);
  const fr::FrameOutput oa = r.finish(ta);
  const fr::CpuFrame ga = r.read(oa);
  const fr::FrameOutput ob = r.finish(tb);
  const fr::CpuFrame gb = r.read(ob);
  EXPECT_GT(oa.stats.renders, 1u);
  EXPECT_GT(ca.calls(), 1u) << "the re-render called the capture again";
  expect_same(ga, fa, "frame A in flight");
  expect_same(gb, fb, "frame B in flight");
  auto same_y10 = [&](const Y10Capture& x, const Y10Capture& y, const char* what) {
    size_t differ = 0;
    for (size_t i = 0; i < size_t(256) * 160; ++i) {
      const Y10Capture::Pixel p = x.at(0, i), q = y.at(0, i);
      bool same = p.unresolved == q.unresolved;
      for (int j = 0; j < 4 && same; ++j) {
        same = p.W[j] == q.W[j];
        for (int c = 0; c < 3; ++c) same = same && p.O[j][c] == q.O[j][c] && p.S[j][c] == q.S[j][c];
      }
      differ += !same;
    }
    EXPECT_EQ(differ, 0u) << what << ": pixels whose Y10 differs from the frame rendered alone";
  };
  same_y10(ca, ra, "frame A");
  same_y10(cb, rb, "frame B");
}

// Coincident triangles in one draw count once, even across register pages or tile-list runs.
// Different draws at the same depth still count separately, later draw first.
TEST_P(FrameGpuTest, DeepTransparencyPreservesOrderAndDuplicateKeys) {
  auto stack = [](uint32_t layers, uint32_t copies, bool shuffle) {
    kit::Scene scene(32, 32, 1);
    scene.snapshot().view->background = std::make_unique<S::Vec3f>(0, 0, 0);
    cf::Built b;
    for (uint32_t i = 0; i < layers; ++i) {
      // In the shuffled case each pair ties in depth. Emit its farther member first.
      const uint32_t rank = shuffle ? ((i / 2 * 7) % (layers / 2)) * 2 + 1 - i % 2 : i;
      const double z = 5.0 + (shuffle ? rank / 2 : rank);
      S::MeshDataT m;
      m.positions = {0, 0, -z, 2, 0, -z, 0, 2, -z};
      for (uint32_t j = 0; j < copies; ++j) m.indices.insert(m.indices.end(), {0, 1, 2});
      cf::Bytes bytes = pack(m);
      const Hash h = palladion::ir::blake3(bytes);
      b.resources.emplace(h, std::move(bytes));
      scene.draw(h, 101 + rank, S::RadiometricDomain::DisplayReferred, true,
                 {double(rank % 3 == 0), double(rank % 3 == 1), double(rank % 3 == 2)}, 1.0 / 32, {0, 0, 0});
    }
    cf::Built tables;
    scene.finish(tables, "test:reinhard-w4", 4);
    b.snapshot = std::move(tables.snapshot);
    b.preset = std::move(tables.preset);
    return b;
  };
  // The reference traverses distinct depths. The second frame has the same ordered layers,
  // but interleaved with ties and enough copies to span several merges. Force a pool retry.
  const auto reference = render(*dev_, stack(34, 1, false));
  EXPECT_EQ(reference.entity[15 * 32 + 16], 101u);
  fr::FrameOptions o = options();
  o.limits.initial_nodes = 128;
  fr::FrameStats stats;
  const auto deep = render(*dev_, stack(34, 9, true), o, &stats);
  EXPECT_GT(stats.renders, 1u);
  EXPECT_EQ(stats.max_layers, 34u);
  expect_same(deep, reference, "306 fragments, 34 distinct layers");

  // All but one of the maximum legal number of entries have the same key as the first.
  expect_same(render(*dev_, stack(1, 4096, false)), render(*dev_, stack(1, 1, false)), "one layer at the walk limit");
}

// One draw, one depth, two normals. The triangle facing the light wins on packed colour,
// including when the losing triangles would otherwise fill subsequent pages by themselves.
TEST_P(FrameGpuTest, DeepTransparencyKeepsTheLargestCoincidentColourOnce) {
  auto triangle = [&](unsigned copies, unsigned first_bright, unsigned bright_count) {
    kit::Scene s(32, 32, 1);
    s.snapshot().tier1->lamps.push_back(palladion::ir::still_sun({0, 0, 1}, {1, 1, 1}, 2.0f));
    S::MeshDataT m;
    for (uint32_t i = 0; i < copies; ++i) {
      m.positions.insert(m.positions.end(), {0, 0, -5, 2, 0, -5, 0, 2, -5});
      const bool lit = first_bright <= i && i < first_bright + bright_count;
      for (int j = 0; j < 3; ++j) m.normals.insert(m.normals.end(), {float(!lit), 0, float(lit)});
      m.indices.insert(m.indices.end(), {3 * i, 3 * i + 1, 3 * i + 2});
    }
    cf::Bytes bytes = pack(m);
    const Hash h = palladion::ir::blake3(bytes);
    s.draw(h, 1, S::RadiometricDomain::SceneReferred, true, {0.5, 0.25, 0.75}, 0.5, {0, 0, 0});
    cf::Built b;
    s.finish(b, "test:reinhard-w4", 4);
    b.resources.emplace(h, std::move(bytes));
    fr::FrameStats stats;
    auto frame = render(*dev_, b, options(), &stats);
    EXPECT_EQ(stats.max_layers, 1u);
    return frame;
  };
  const auto bright = triangle(1, 0, 1);
  ASSERT_NE(bright.rgba8, triangle(1, 0, 0).rgba8);
  // Eight winners fill the first register page. Every fragment left behind has smaller
  // colour words but the same depth and draw, and must not start another layer.
  for (unsigned first : {0u, 16u, 41u}) expect_same(triangle(49, first, 8), bright, "unequal coincident colours");
}

// A pixel whose list is longer than the resolve walks (4096 fragments) refuses the frame, also when
// the node pool holds every fragment, rather than dropping layers.
TEST_P(FrameGpuTest, AListLongerThanTheResolveWalksIsRefusedNotCut) {
  kit::Scene s(32, 32, 1);
  const Hash quad = s.quad_mesh({14, 14, 18, 18}, 5.0);
  for (uint32_t i = 0; i < 4097; ++i) s.draw(quad, i + 1, S::RadiometricDomain::DisplayReferred, true, {0.5, 0.5, 0.5}, 0.01, {0, 0, 0});
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  fr::FrameOptions o = options();
  o.limits.initial_nodes = 1u << 17;  // 16 pixels x 4097 fragments fit
  fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
  try {
    r.render(input(b));
    ADD_FAILURE() << "a frame with a list cut short was rendered";
  } catch (const fr::Refused& e) {
    EXPECT_TRUE(e.diagnostics.contains("TIER1_LAYERS_EXCEEDED")) << e.what();
  }
  // The renderer goes on with its next frame (a list of 4096 is exact, but sorting it is too slow
  // for a test under shader validation).
  kit::Scene few(32, 32, 1);
  for (uint32_t i = 0; i < 16; ++i) few.draw(quad, i + 1, S::RadiometricDomain::DisplayReferred, true, {0.5, 0.5, 0.5}, 0.01, {0, 0, 0});
  cf::Built fb;
  few.finish(fb, "test:reinhard-w4", 4);
  EXPECT_NO_THROW(r.read(r.render(input(fb))));
}

// A Prepared pins its meshes: preparing other frames under a cache budget of 0 evicts every mesh no
// frame needs, and not the meshes of a frame still to be recorded, which records exactly.
TEST_P(FrameGpuTest, AFrameStillToBeRecordedKeepsItsMeshesThroughEviction) {
  namespace t1 = palladion::render::tier1;
  auto scene = [](double x0) {
    kit::Scene s(64, 64, 1);
    const Hash h = s.quad_mesh({x0, 8, x0 + 20, 40}, 5.0);
    s.draw(h, 1, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, {1, 0.5, 0.25});
    cf::Built b;
    s.finish(b, "test:reinhard-w4", 4);
    return std::make_pair(h, std::move(b));
  };
  const auto [ha, a] = scene(4);
  auto prep = [](t1::Tier1Pass& pass, const cf::Built& b) {
    return pass.prepare(*flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data()), 1, input(b).resources);
  };
  auto ow_of = [&](t1::Tier1Pass& pass, const t1::Prepared& p) {
    pass.begin(0, p);
    rhi::CommandEncoder* e = dev_->beginCommands();
    pass.record(*e, 0, p, 0);
    dev_->wait(dev_->submit(e));
    EXPECT_FALSE(pass.check(0).overflow);
    return read_texture(*dev_, pass.y10().ow, 8);
  };
  std::vector<uint8_t> want;
  {
    t1::Tier1Pass fresh(*dev_, 64, 64, 1);
    want = ow_of(fresh, *prep(fresh, a));
  }
  t1::Limits lim;
  lim.mesh_cache_bytes = 0;
  t1::Tier1Pass pass(*dev_, 64, 64, 1, lim);
  t1::PreparedPtr pa = prep(pass, a);
  std::vector<Hash> others;
  for (double x0 : {10.0, 16.0, 22.0}) {
    const auto [h, b] = scene(x0);
    others.push_back(h);
    prep(pass, b);  // prepared and dropped
  }
  EXPECT_TRUE(pass.caches_mesh(ha)) << "the mesh of a frame still to be recorded was evicted";
  EXPECT_FALSE(pass.caches_mesh(others[0])) << "a mesh no frame needs stayed past the budget";
  EXPECT_EQ(ow_of(pass, *pa), want);
  pa.reset();
  prep(pass, scene(28).second);
  EXPECT_FALSE(pass.caches_mesh(ha)) << "the mesh stayed after its frame let go";
}

// A translucent and an opaque surface at one depth: the later draw is in front (snapshot.fbs), in
// colour and entity, whichever of the two comes first.
TEST_P(FrameGpuTest, AtEqualDepthTheLaterOfAnOpaqueAndATranslucentDrawIsInFront) {
  auto frame = [&](int order) {  // 0: opaque then translucent; 1: translucent then opaque; 2: translucent nearer; 3: opaque alone
    kit::Scene s(64, 64, 1);
    const Hash q = s.quad_mesh({8, 8, 56, 56}, 5.0);
    const Hash near = s.quad_mesh({8, 8, 56, 56}, 4.0);
    auto opaque = [&] { s.draw(q, 1, S::RadiometricDomain::DisplayReferred, false, {0.8, 0.1, 0.1}, 1, {0, 0, 0}); };
    auto translucent = [&](const Hash& h) { s.draw(h, 2, S::RadiometricDomain::DisplayReferred, true, {0.1, 0.7, 0.2}, 0.5, {0, 0, 0}); };
    if (order == 1) translucent(q);
    opaque();
    if (order == 0) translucent(q);
    if (order == 2) translucent(near);
    cf::Built b;
    s.finish(b, "test:reinhard-w4", 4);
    return render(*dev_, b);
  };
  const fr::CpuFrame later_translucent = frame(0), later_opaque = frame(1), in_front = frame(2), alone = frame(3);
  expect_same(later_translucent, in_front, "the translucent draw comes later");
  expect_same(later_opaque, alone, "the opaque draw comes later");
  EXPECT_EQ(later_translucent.entity[32 * 64 + 32], 2u);
  EXPECT_EQ(later_opaque.entity[32 * 64 + 32], 1u);
}

// The cull mode follows each step's winding: a single-sided quad mirrored in step 1 (its front faces
// wind clockwise there) is drawn in both steps, as the same quad unmirrored is.
TEST_P(FrameGpuTest, TheCullModeFollowsTheWindingOfEachStep) {
  auto frame = [&](bool mirror_step1) {
    kit::Scene s(64, 64, 2);
    s.draw(s.quad_mesh({16, 16, 48, 48}, 5.0), 1, S::RadiometricDomain::DisplayReferred, false, {0.2, 0.6, 0.9}, 1, {0, 0, 0});
    cf::Built b;
    s.finish(b, "test:reinhard-w4", 4);
    if (mirror_step1) {
      S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
      auto& d = *t.tier1->draws[0];
      EXPECT_FALSE(d.double_sided);
      std::array<float, 16> m{};
      for (int i = 0; i < 16; ++i) m[size_t(i)] = d.model[0].m()->Get(i);
      for (int i = 0; i < 4; ++i) m[size_t(i)] = -m[size_t(i)];  // x -> -x in the quad's own frame: same pixels, reversed winding
      d.model.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m.data(), 16)));
      b.snapshot = pack(t);
    }
    fr::FrameStats st;
    const fr::CpuFrame f = render(*dev_, b, options(), &st);
    EXPECT_EQ(st.steps_3d, mirror_step1 ? 2u : 1u);
    return f;
  };
  expect_same(frame(true), frame(false), "mirrored in step 1");
}

// A submit refused by Tier 0's size limit leaves the slot rotation as it was and no encoder open;
// so does one refused for a slot whose frame is unfinished.
TEST_P(FrameGpuTest, ARefusedSubmitLeavesTheSlotRotationAsItWas) {
  const cf::Built ok = fixture("k6-grey-card").build();             // no overlay
  const cf::Built big = fixture("k6-half-white-over-background").build();  // an overlay
  fr::FrameOptions o = options(2);
  o.overlay_binding_limit = 4096;  // smaller than any overlay of 320 x 180
  fr::FrameRenderer r(*dev_, resolve(ok.preset, dev_->caps()), o);
  const fr::CpuFrame want = render(*dev_, ok);
  const fr::Ticket t0 = r.submit(input(ok));
  EXPECT_EQ(t0.slot, 0u);
  try {
    r.submit(input(big));
    ADD_FAILURE() << "an overlay larger than its binding was accepted";
  } catch (const fr::Refused& e) {
    EXPECT_TRUE(e.diagnostics.contains("FRAME_OVERLAY_TOO_LARGE")) << e.what();
  }
  const fr::Ticket t1 = r.submit(input(ok));
  EXPECT_EQ(t1.slot, 1u) << "the refused frame took a slot";
  EXPECT_THROW(r.submit(input(ok)), std::logic_error);  // slot 0's frame is unfinished
  expect_same(r.read(r.finish(t0)), want, "slot 0");
  const fr::Ticket t2 = r.submit(input(ok));
  EXPECT_EQ(t2.slot, 0u);
  expect_same(r.read(r.finish(t1)), want, "slot 1");
  expect_same(r.read(r.finish(t2)), want, "slot 0 again");
}

// A capture must not throw; one that does loses its frame (frame.h): the pass it left open is ended,
// the frame's encoder submitted, no backend error (TearDown), the slot consumed; at finish the ticket
// ends. What reaches the caller is FrameLost with the capture's exception nested, never a Refused,
// also when the capture threw a Refused. The renderer goes on with the next slot.
// C1 K2.g: failures are injected (rhi/testing.h, by serial), never real GPU faults. A device whose errors
// the test collects, for the injected failures it expects.
namespace {
struct CollectingDevice {
  std::mutex m;
  std::vector<std::string> errors;
  std::unique_ptr<rhi::Device> dev;
  explicit CollectingDevice(rhi::Backend b) {
    rhi::DeviceOptions o;
    o.validation = true;
    o.onError = [this](const char* msg) {
      std::lock_guard lock(m);
      errors.emplace_back(msg);
    };
    dev = rhi::createDevice(b, o);
  }
  // Every error names an injected failure (the failure itself, or a read it refused).
  void expect_only_injected() {
    std::lock_guard lock(m);
    for (const std::string& e : errors)
      EXPECT_NE(e.find("injected failure"), std::string::npos) << "an error other than the injected failures: " << e;
  }
};

// Whether a FrameFailed carries FRAME_SUBMISSION_FAILED, and whether the device's SubmissionFailed is nested.
std::pair<bool, bool> frame_failed(const std::function<void()>& call) {
  try {
    call();
  } catch (const fr::FrameFailed& e) {
    bool nested = false;
    try {
      std::rethrow_if_nested(e);
    } catch (const rhi::SubmissionFailed&) {
      nested = true;
    }
    EXPECT_TRUE(e.diagnostics.contains("FRAME_SUBMISSION_FAILED")) << e.what();
    return {true, nested};
  }
  return {false, false};
}
}  // namespace

// A failed submission spends its renderer from its serial on (frame.h, Device failures): with three
// frames in flight and the failure on each in turn, the frames before it are byte-identical to a device
// that never failed, the failed one throws FrameFailed with the device's error nested and its capture's
// readbacks refused, and every later one throws too; read() then refuses an earlier output. A new
// renderer on the same device renders every frame as the device that never failed does.
TEST_P(FrameGpuTest, AFailedSubmissionSpendsItsRendererFromItsSerialOn) {
  CollectingDevice cd(backend());
  rhi::Device& dev = *cd.dev;
  const std::vector<cf::Built> frames = {fixture("f12").build(), stress(1920, 1080), fixture("swap-pixel-a").build()};
  std::vector<fr::CpuFrame> want;  // the test's own device, which never fails
  {
    fr::FrameRenderer r(*dev_, resolve(frames[0].preset, dev_->caps()), options(3));
    for (const cf::Built& b : frames) want.push_back(r.read(r.render(input(b))));
  }
  for (size_t failing = 0; failing < frames.size(); ++failing) {
    fr::FrameRenderer r(dev, resolve(frames[0].preset, dev.caps()), options(3));
    const fr::FrameOutput before = r.render(input(frames[0]));
    std::vector<fr::Ticket> tickets;
    std::vector<std::unique_ptr<Y10Capture>> captures;
    for (size_t i = 0; i < frames.size(); ++i) {
      if (i == failing) palladion::rhi::testing::failSubmission(dev, dev.lastSubmitted() + 1);  // the frame's one submission
      captures.push_back(std::make_unique<Y10Capture>(dev));
      fr::FrameInput in = input(frames[i]);
      in.capture = captures.back()->fn();
      tickets.push_back(r.submit(in));
    }
    for (size_t i = 0; i < frames.size(); ++i) {
      const std::string what = "frame " + std::to_string(i) + " with the failure at " + std::to_string(failing);
      if (i < failing) {
        expect_same(r.read(r.finish(tickets[i])), want[i], what);
        continue;
      }
      const auto [failed, nested] = frame_failed([&] { r.finish(tickets[i]); });
      EXPECT_TRUE(failed) << what << ": finish returned the frame";
      EXPECT_EQ(nested, i == failing) << what << ": the device's error is nested in the failed frame's alone";
      if (i == failing && captures[i]->steps()) EXPECT_EQ(captures[i]->readable(), 0u) << what << ": its capture was readable";
      EXPECT_THROW(r.finish(tickets[i]), std::logic_error) << what << ": the ticket ended";
    }
    // `before` is slot 0's; slot 0 then took the round's last frame, at or after every failure here: stale, refused.
    EXPECT_TRUE(frame_failed([&] { r.read(before); }).first) << "read() of a stale output of a slot whose frame failed";
    fr::FrameRenderer fresh(dev, resolve(frames[0].preset, dev.caps()), options(3));
    for (size_t i = 0; i < frames.size(); ++i)
      expect_same(fresh.read(fresh.render(input(frames[i]))), want[i],
                  "frame " + std::to_string(i) + " on a new renderer after a failure at " + std::to_string(failing));
  }
  cd.expect_only_injected();
}

// The window holds every submission on the device, whoever made it: a failure on read()'s copy, on
// finish's re-render after a pool overflow, on the re-render's encoder abandoned when its capture threw,
// or on another renderer's frame spends the renderer.
TEST_P(FrameGpuTest, AFailureAnywhereOnTheDeviceSinceTheRendererWasMadeSpendsIt) {
  CollectingDevice cd(backend());
  rhi::Device& dev = *cd.dev;
  namespace hook = palladion::rhi::testing;
  const cf::Built a = fixture("f12").build(), st = stress(331, 197);
  {  // read()'s copy
    fr::FrameRenderer r(dev, resolve(a.preset, dev.caps()), options(2));
    const fr::FrameOutput out = r.render(input(a));
    hook::failSubmission(dev, dev.lastSubmitted() + 1);
    const auto [failed, nested] = frame_failed([&] { r.read(out); });
    EXPECT_TRUE(failed && nested) << "read() returned bytes its failed copy wrote";
    EXPECT_TRUE(frame_failed([&] { r.render(input(a)); }).first) << "the frame after a failed read()";
  }
  {  // A failure on another slot after this frame does not invalidate its IDs.
    fr::FrameRenderer r(dev, resolve(a.preset, dev.caps()), options(2));
    const auto earlier = r.render(input(a));
    const uint64_t points[] = {0, 1, 0};
    const auto before = r.read_entities(earlier, points);
    hook::failSubmission(dev, dev.lastSubmitted() + 1);
    ASSERT_TRUE(frame_failed([&] { r.render(input(a)); }).first);
    EXPECT_EQ(r.read_entities(earlier, points), before);
  }
  {  // A pick must not return IDs from a failed transfer.
    fr::FrameRenderer r(dev, resolve(a.preset, dev.caps()), options(1));
    const fr::FrameOutput out = r.render(input(a));
    hook::failSubmission(dev, dev.lastSubmitted() + 1);
    const uint64_t points[] = {0};
    const auto [failed, nested] = frame_failed([&] { r.read_entities(out, points); });
    EXPECT_TRUE(failed && nested);
  }
  {  // finish's re-render after a pool overflow, a submission later than the frame's own
    fr::FrameOptions o = options(1);
    o.limits.initial_nodes = 1000;
    o.limits.initial_store = 64;
    fr::FrameRenderer r(dev, resolve(st.preset, dev.caps()), o);
    hook::failSubmission(dev, dev.lastSubmitted() + 2);  // the frame's submission, then its re-render
    EXPECT_TRUE(frame_failed([&] { r.render(input(st)); }).first) << "the frame whose re-render failed";
    EXPECT_TRUE(frame_failed([&] { r.render(input(st)); }).first) << "the frame after it";
  }
  // An encoder abandoned when its capture throws, at submit (the frame's own) or in finish's re-render after a pool
  // overflow: submitted unfinished and settled, never waited on. It may have written the slot's target, so a read()
  // of the slot's earlier output and the next frame's finish refuse.
  for (const uint32_t throw_at : {1u, 2u}) {
    SCOPED_TRACE(throw_at == 1 ? "abandoned at submit" : "abandoned in the re-render");
    const cf::Built c = stress(256, 160, true, true, 1), flat = stress(256, 160, false, true, 1);
    fr::FrameOptions o = options(1);
    o.limits.initial_nodes = 1000;
    o.limits.initial_store = 64;
    fr::FrameRenderer r(dev, resolve(c.preset, dev.caps()), o);
    const fr::FrameOutput earlier = r.render(input(flat));  // no Tier-1 content: no overflow, the pools stay small
    struct CaptureFailed : std::runtime_error {
      CaptureFailed() : std::runtime_error("capture failed") {}
    };
    auto calls = std::make_shared<uint32_t>(0);
    fr::FrameInput in = input(c);
    in.capture = [calls, throw_at](rhi::CommandEncoder&, const fr::StepCapture&) {
      if (++*calls == throw_at) throw CaptureFailed();  // call 1 is the frame's own recording
    };
    if (throw_at == 1) {
      hook::failSubmission(dev, dev.lastSubmitted() + 1);  // the frame's own encoder, abandoned
      EXPECT_THROW(r.submit(in), fr::FrameLost) << "the capture's exception";
    } else {
      const fr::Ticket t = r.submit(in);
      hook::failSubmission(dev, dev.lastSubmitted() + 1);  // the abandoned re-render's encoder
      EXPECT_THROW(r.finish(t), fr::FrameLost) << "the capture's exception";
      ASSERT_EQ(*calls, 2u) << "the frame did not overflow into a re-render";
    }
    EXPECT_TRUE(frame_failed([&] { r.read(earlier); }).first) << "read() copied a target the failed encoder wrote";
    EXPECT_TRUE(frame_failed([&] { r.render(input(c)); }).first) << "the frame after a failed abandoned encoder";
  }
  {  // another renderer's frame on the same device
    fr::FrameRenderer r1(dev, resolve(a.preset, dev.caps()), options(1)), r2(dev, resolve(a.preset, dev.caps()), options(1));
    const fr::CpuFrame good = r2.read(r2.render(input(a)));
    hook::failSubmission(dev, dev.lastSubmitted() + 1);
    EXPECT_TRUE(frame_failed([&] { r1.render(input(a)); }).first);
    EXPECT_TRUE(frame_failed([&] { r2.render(input(a)); }).first) << "the other renderer's failure did not spend it";
    fr::FrameRenderer r3(dev, resolve(a.preset, dev.caps()), options(1));
    expect_same(r3.read(r3.render(input(a))), good, "a new renderer after another's failure");
  }
  cd.expect_only_injected();
}

// C1 K2.i: an upload refused for want of staging memory fails the submission it would have ridden
// (rhi.h, writeBuffer), so a cached upload that never landed spends its renderer (frame.h, Device
// failures) with no check of the cache's own. Here the Tier 1 mesh, refused in the frame that first
// draws it, is not uploaded again by the next frame (the cache holds it), and that frame throws too.
// A new renderer on the same device renders the frame as a device that never refused.
TEST_P(FrameGpuTest, ARefusedMeshUploadSpendsItsRendererThoughTheCacheHoldsIt) {
  CollectingDevice cd(backend());
  rhi::Device& dev = *cd.dev;
  namespace hook = palladion::rhi::testing;
  const cf::Built b = stress(256, 160);
  const fr::CpuFrame want = render(*dev_, b);
  auto naming = [&](const char* fragment) {
    std::lock_guard lock(cd.m);
    size_t n = 0;
    for (const std::string& e : cd.errors) n += e.find(fragment) != std::string::npos;
    return n;
  };
  // One staging chunk, full: every later upload needs a new chunk, and each allocation fails.
  constexpr uint64_t kChunk = uint64_t(4) << 20, kFill = kChunk - 64 - 16;  // 16 bytes stay free
  rhi::Texture* staged = dev.createTexture({rhi::Format::RGBA8Unorm, 4, 4, 1, rhi::kTexCopyDst, "test.staged"});
  rhi::Buffer* fill = dev.createBuffer({kFill, rhi::kBufCopyDst, "test.fill"});
  ASSERT_TRUE(staged && fill);
  const std::vector<uint8_t> bytes(kFill, 0);
  dev.writeTexture(staged, bytes.data(), 16);  // staged on both backends: a 4 MiB chunk, and an upload queued
  dev.writeBuffer(fill, 0, bytes.data(), kFill);  // staged behind it, into the rest of that chunk
  hook::failStagingAllocations(dev, 1u << 20);
  {
    fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), options(1));
    EXPECT_TRUE(frame_failed([&] { r.render(input(b)); }).first) << "the frame whose uploads were refused";
    hook::failStagingAllocations(dev, 0);
    const size_t meshes = naming("'tier1.mesh.vertices': the upload");  // the scene's meshes, each refused
    ASSERT_GE(meshes, 1u) << "no mesh upload was refused";
    EXPECT_TRUE(frame_failed([&] { r.render(input(b)); }).first) << "the next frame, which reads the cached meshes";
    EXPECT_EQ(naming("'tier1.mesh.vertices': the upload"), meshes) << "a mesh was uploaded again: not the cached case";
  }
  fr::FrameRenderer fresh(dev, resolve(b.preset, dev.caps()), options(1));
  expect_same(fresh.read(fresh.render(input(b))), want, "a new renderer after the refusal");
  {
    std::lock_guard lock(cd.m);
    for (const std::string& e : cd.errors)
      EXPECT_TRUE(e.find("is refused") != std::string::npos || e.find("runs nothing") != std::string::npos)
          << "an error other than a refusal and the failure it caused: " << e;
  }
  dev.destroy(fill);
  dev.destroy(staged);
}

TEST_P(FrameGpuTest, ACaptureThatThrowsLosesItsFrameAndLeavesNothingOpen) {
  struct CaptureFailed : std::runtime_error {
    CaptureFailed() : std::runtime_error("capture failed") {}
  };
  const cf::Built a = stress(256, 160, true, true, 1);
  const fr::CpuFrame want = render(*dev_, a);
  // Throws with a compute pass of its own open, after recording a copy.
  rhi::Buffer* scratch = dev_->createBuffer({256, rhi::kBufStorage | rhi::kBufCopyDst | rhi::kBufCopySrc, "test.scratch"});
  auto throwing = [&](uint32_t at_call, bool refused) {
    auto calls = std::make_shared<uint32_t>(0);
    return fr::CaptureFn([=](rhi::CommandEncoder& e, const fr::StepCapture&) {
      if (++*calls < at_call) return;
      e.clearBuffer(scratch, 0, 256);
      rhi::ComputePass* c = e.beginComputePass({{}, "test.capture"});
      ASSERT_NE(c, nullptr);
      if (refused) {
        palladion::ir::Diagnostics d;
        d.add(palladion::ir::code("FRAME_OVERLAY_INVALID"), "a capture's own refusal");
        throw fr::Refused(std::move(d));
      }
      throw CaptureFailed();
    });
  };
  // What the caller sees: FrameLost (not a Refused) with the capture's exception as its cause.
  auto lost = [](auto&& call, bool refused) {
    try {
      call();
      ADD_FAILURE() << "the capture's exception did not reach the caller";
    } catch (const fr::Refused&) {
      ADD_FAILURE() << "a lost frame surfaced as a refusal";
    } catch (const fr::FrameLost& e) {
      bool cause = false;
      try {
        std::rethrow_if_nested(e);
      } catch (const fr::Refused&) {
        cause = refused;
      } catch (const CaptureFailed&) {
        cause = !refused;
      }
      EXPECT_TRUE(cause) << "FrameLost does not carry the capture's exception";
    }
  };
  for (const bool refused : {false, true}) {
    SCOPED_TRACE(refused ? "the capture throws a Refused" : "the capture throws its own error");
    {  // at submit
      fr::FrameRenderer r(*dev_, resolve(a.preset, dev_->caps()), options(2));
      const fr::Ticket t0 = r.submit(input(a));
      expect_same(r.read(r.finish(t0)), want, "before");
      fr::FrameInput in = input(a);
      in.capture = throwing(1, refused);
      lost([&] { r.submit(in); }, refused);  // took slot 1
      const fr::Ticket t2 = r.submit(input(a));
      EXPECT_EQ(t2.slot, 0u) << "the lost frame's slot was not consumed";
      const fr::Ticket t3 = r.submit(input(a));
      EXPECT_EQ(t3.slot, 1u);
      expect_same(r.read(r.finish(t2)), want, "slot 0 after");
      expect_same(r.read(r.finish(t3)), want, "slot 1 after");
    }
    {  // at finish, in the re-render after an overflow
      fr::FrameOptions o = options(1);
      o.limits.initial_nodes = 1000;
      o.limits.initial_store = 64;
      fr::FrameRenderer r(*dev_, resolve(a.preset, dev_->caps()), o);
      fr::FrameInput in = input(a);
      in.capture = throwing(2, refused);
      const fr::Ticket t = r.submit(in);
      lost([&] { r.finish(t); }, refused);
      EXPECT_THROW(r.finish(t), std::logic_error);  // the ticket ended
      expect_same(r.read(r.render(input(a))), want, "after");
    }
  }
  dev_->destroy(scratch);
}

// FD5's entity buffer: at 3D sample 0 the frontmost layer whose alpha there is non-zero, a translucent
// layer of alpha 0 not counting (S3 let an empty Slug glyph box claim its pixels); else the opaque
// draw; Tier 0's entity wins where it is non-zero.
TEST_P(FrameGpuTest, TheEntityBufferSkipsLayersOfZeroAlphaAndTakesTheOverlayFirst) {
  kit::Scene s(64, 64, 1);
  const Hash back = s.quad_mesh({0, 0, 64, 64}, 6.0), clear = s.quad_mesh({0, 0, 64, 64}, 5.0), glass = s.quad_mesh({0, 0, 32, 64}, 4.0);
  s.draw(back, 7, S::RadiometricDomain::SceneReferred, false, {0.2, 0.2, 0.2}, 1, {1, 1, 1});
  s.draw(clear, 8, S::RadiometricDomain::DisplayReferred, true, {1, 1, 1}, 0.0, {0, 0, 0});
  s.draw(glass, 9, S::RadiometricDomain::DisplayReferred, true, {0.1, 0.5, 0.9}, 0.5, {0, 0, 0});
  s.overlay_rect(0, {0, 48, 64, 64}, {1, 1, 1}, 0.5, 11);
  cf::Built b;
  s.finish(b, "test:reinhard-w4", 4);
  const fr::CpuFrame f = render(*dev_, b);
  EXPECT_EQ(f.entity[20 * 64 + 16], 9u) << "the translucent layer in front";
  EXPECT_EQ(f.entity[20 * 64 + 48], 7u) << "a layer of alpha 0 claims nothing: the opaque draw behind it";
  EXPECT_EQ(f.entity[56 * 64 + 16], 11u) << "the overlay first";
  EXPECT_EQ(f.entity[56 * 64 + 48], 11u) << "the overlay first";
}

// K6.b: a KernelGeometry draw from K8's pre-pass (Y7), its two streams drawn as given, under both
// evaluators, within FD15's row for frames with Tier-1 content (at least 99.99% of pixels within one
// code, none beyond 8) of the same surface drawn as a mesh from the CPU evaluator; nothing drawn
// where its position is not finite. The surface: a lit sheet z = -(30 + 5 sin(u/20) cos(v/15) +
// 0.001 sqrt(u + 40)), not finite for u < -40 (the left quarter of the frame).
TEST_P(FrameGpuTest, AKernelGeometryDrawMatchesTheCpuSurfaceAsAMeshUnderBothEvaluators) {
  namespace pe = palladion::eval;
  const uint32_t W = 192, H = 128, GU = 64, GV = 41;
  const float u0 = -80, u1 = 80, v0 = -50, v1 = 50;
  pe::Builder gb;
  const auto u = gb.param(0), v = gb.param(1);
  const auto z = -1.0 * (30.0 + 5.0 * pe::sin(u / 20.0) * pe::cos(v / 15.0) + 0.001 * pe::sqrt(u + 40.0));
  const pe::Graph graph = gb.graph;
  const std::vector<uint32_t> outs = {u.id, v.id, z.id};
  const std::vector<uint8_t> graph_bytes = pe::serialize(graph);
  const Hash kernel = palladion::ir::blake3(graph_bytes);

  // The CPU evaluator's surface as a mesh: abi.h's grid and triangles, P and normalize(dP/du x dP/dv)
  // per sample, every triangle touching a non-finite position left out.
  std::string err;
  auto prog = pe::Program::compile(graph, outs, 2, err);
  ASSERT_TRUE(prog) << err;
  S::MeshDataT mesh;
  std::vector<bool> finite(size_t(GU) * GV);
  for (uint32_t y = 0; y < GV; ++y)
    for (uint32_t x = 0; x < GU; ++x) {
      const double par[2] = {u0 + (u1 - u0) * (double(x) / (GU - 1)), v0 + (v1 - v0) * (double(y) / (GV - 1))};
      std::array<pe::Dual, 3> o;
      prog->evaluate(pe::Point{0, par}, o);
      const double du[3] = {o[0].d[0], o[1].d[0], o[2].d[0]}, dv[3] = {o[0].d[1], o[1].d[1], o[2].d[1]};
      double n[3] = {du[1] * dv[2] - du[2] * dv[1], du[2] * dv[0] - du[0] * dv[2], du[0] * dv[1] - du[1] * dv[0]};
      const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      const bool ok = std::isfinite(o[0].v) && std::isfinite(o[1].v) && std::isfinite(o[2].v);
      finite[size_t(y) * GU + x] = ok;
      for (int c = 0; c < 3; ++c) {
        mesh.positions.push_back(ok ? float(o[size_t(c)].v) : 0.0f);
        mesh.normals.push_back(ok && len > 0 && std::isfinite(len) ? float(n[c] / len) : 0.0f);
      }
    }
  for (uint32_t y = 0; y + 1 < GV; ++y)
    for (uint32_t x = 0; x + 1 < GU; ++x) {
      const uint32_t i00 = y * GU + x, i10 = i00 + 1, i01 = i00 + GU, i11 = i01 + 1;
      for (auto t : {std::array<uint32_t, 3>{i00, i10, i11}, std::array<uint32_t, 3>{i00, i11, i01}})
        if (finite[t[0]] && finite[t[1]] && finite[t[2]]) mesh.indices.insert(mesh.indices.end(), t.begin(), t.end());
    }

  auto built = [&](bool as_kernel, S::ExprEvaluator ev) {
    kit::Scene sc(W, H, 1);
    const Hash dummy = sc.quad_mesh({0, 0, 1, 1}, 5.0);
    sc.draw(dummy, 3, S::RadiometricDomain::SceneReferred, false, {0.6, 0.5, 0.4}, 1, {0, 0, 0});
    sc.snapshot().tier1->lamps.push_back(palladion::ir::still_sun({0.48f, 0.36f, 0.8f}, {1.0f, 1.0f, 1.0f}, 3.0f));
    sc.snapshot().tier1->sky = palladion::ir::even_sky({0.05f, 0.05f, 0.05f});
    cf::Built b;
    sc.finish(b, "test:reinhard-w4", 4);
    S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
    if (as_kernel) {
      S::KernelGeometryT k;
      k.kernel = std::make_unique<S::Hash256>(flatbuffers::span<const uint8_t, 32>(kernel.bytes.data(), 32));
      k.outputs = outs;
      k.leaf_count = 0;
      k.u_samples = GU;
      k.v_samples = GV;
      k.domain = std::make_unique<S::Vec4f>(u0, u1, v0, v1);
      t.tier1->draws[0]->geometry.Set(std::move(k));
      b.resources[kernel] = graph_bytes;
    } else {
      const cf::Bytes mb = pack(mesh);
      const Hash mh = palladion::ir::blake3(mb);
      S::MeshGeometryT g;
      g.mesh = std::make_unique<S::Hash256>(flatbuffers::span<const uint8_t, 32>(mh.bytes.data(), 32));
      t.tier1->draws[0]->geometry.Set(std::move(g));
      b.resources[mh] = mb;
    }
    b.snapshot = pack(t);
    S::PresetT pr;
    flatbuffers::GetRoot<S::Preset>(b.preset.data())->UnPackTo(&pr);
    pr.settings->expr_evaluator = ev;
    b.preset = pack(pr);
    return b;
  };
  auto frame = [&](bool as_kernel, S::ExprEvaluator ev, fr::FrameStats* st = nullptr) {
    return render(*dev_, built(as_kernel, ev), options(), st);
  };
  // The pre-pass writes buffers only, so a kernel draw changes no image's layout that the same
  // surface as a mesh does not (Vulkan counts each change as a full barrier on its queue, K2.d):
  // counted over a second frame of one renderer, past what the first frame creates.
  auto layout_changes = [&](const cf::Built& b) {
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    r.read(r.render(input(b)));
    const uint64_t before = dev_->syncCounters().layoutTransitions;
    r.read(r.render(input(b)));
    return dev_->syncCounters().layoutTransitions - before;
  };
  const uint64_t mesh_changes = layout_changes(built(false, S::ExprEvaluator::Tape));
  EXPECT_EQ(layout_changes(built(true, S::ExprEvaluator::Kernel)), mesh_changes);
  std::printf("[ kernel geometry ] image layout changes in a frame of one step: %llu, as a mesh and as a kernel\n",
              (unsigned long long)mesh_changes);
  fr::FrameStats mesh_stats;
  const fr::CpuFrame want = frame(false, S::ExprEvaluator::Tape, &mesh_stats);
  EXPECT_EQ(mesh_stats.prepass_tape + mesh_stats.prepass_kernel, 0u) << "a mesh frame ran the pre-pass";
  size_t lit = 0;
  for (size_t i = 0; i < want.rgba8.size(); i += 4) lit += want.rgba8[i] != 0;
  ASSERT_GT(lit, size_t(W) * H / 3) << "the reference surface covers 120 x 100 pixels";
  for (S::ExprEvaluator ev : {S::ExprEvaluator::Tape, S::ExprEvaluator::Kernel}) {
    const std::string name = ev == S::ExprEvaluator::Kernel ? "kernel" : "tape";
    fr::FrameStats st;
    const fr::CpuFrame got = frame(true, ev, &st);
    // The two evaluators' frames agree, so the frame's count of evaluations is what tells them apart
    // (FrameStats::prepass_tape, prepass_kernel: K9's fixture asserts the kernel ran by it).
    if (ev == S::ExprEvaluator::Kernel) {
      EXPECT_GT(st.prepass_kernel, 0u);
      EXPECT_EQ(st.prepass_tape, 0u);
    } else {
      EXPECT_GT(st.prepass_tape, 0u);
      EXPECT_EQ(st.prepass_kernel, 0u);
    }
    ASSERT_EQ(got.rgba8.size(), want.rgba8.size());
    size_t within = 0, beyond8 = 0, drawn_left = 0;
    int most = 0;
    for (size_t p = 0; p < size_t(W) * H; ++p) {
      int d = 0;
      for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(int(got.rgba8[p * 4 + c]) - int(want.rgba8[p * 4 + c])));
      most = std::max(most, d);
      within += d <= 1;
      beyond8 += d > 8;
      const size_t x = p % W;
      if (x + 1 < W / 2 - 40 && (got.rgba8[p * 4] | got.rgba8[p * 4 + 1] | got.rgba8[p * 4 + 2]) != 0) ++drawn_left;
    }
    EXPECT_GE(double(within) / double(size_t(W) * H), 0.9999) << name << ": largest difference " << most;
    EXPECT_EQ(beyond8, 0u) << name;
    EXPECT_EQ(drawn_left, 0u) << name << ": something was drawn where the position is not finite";
    EXPECT_EQ(got.entity, want.entity) << name;
    std::printf("[ kernel geometry ] %s: largest difference %d code(s), %zu of %zu pixels within one\n", name.c_str(), most, within,
                size_t(W) * H);
  }
}

// K6.b: an in-world card of typeset outlines (Y6: cubic segments, non-zero) drawn with Slug, within
// FD15 of its CPU oracle: the mean absolute coverage error over the pixels either one inks is at most
// 0.01. Coverage is read from Y10 (O3, half floats, the four samples averaged), where a display-
// referred white card over black holds its alpha; the oracle is the exact area of the outlines as
// delivered, so the conversion of cubics to quadratics is inside the bar. Sizes from small text to
// large (K6.b's Slug took grids of 4, 3, 2 and 1 sub-pixels a side at them), two of them turned in
// the card's plane; a glyph's entity is its draw's, else the card's.
TEST_P(FrameGpuTest, ASlugCardOfTypesetOutlinesIsWithinFD15OfItsExactAreaCoverage) {
  const std::string text = "Sphinx of black quartz, judge my vow: 2026 & Palladion!";
  size_t inside = 0;
  for (const auto& [size, degrees] : {std::pair{8.0, 0.0}, std::pair{20.0, 30.0}, std::pair{41.0, 7.0}, std::pair{128.0, 0.0}}) {
    SCOPED_TRACE("size " + std::to_string(size) + ", " + std::to_string(degrees) + " degrees");
    const SlugCard c = slug_card(text, size, degrees);
    uint32_t seen = dev_->errorCount();
    Y10Capture y10(*dev_);
    fr::FrameRenderer r(*dev_, resolve(c.built.preset, dev_->caps()), options());
    fr::FrameInput in = input(c.built);
    in.capture = y10.fn();
    const fr::FrameOutput out = r.render(in);
    expect_no_new_errors(*dev_, seen, "render (its Y10 capture recorded in it)");
    const fr::CpuFrame f = r.read(out);
    expect_no_new_errors(*dev_, seen, "read");
    ASSERT_EQ(y10.steps(), 1u);
    const auto& O = c.oracle;
    double sum = 0, most = 0;
    size_t n = 0, full = 0, entity_wrong = 0;
    for (size_t i = 0; i < O.coverage.size(); ++i) {
      const Y10Capture::Pixel p = y10.at(0, i);
      const double gpu = (p.O[0][0] + p.O[1][0] + p.O[2][0] + p.O[3][0]) / 4;
      const double want = O.coverage[i];
      if (gpu > 0 || want > 0) {
        sum += std::abs(gpu - want);
        most = std::max(most, std::abs(gpu - want));
        ++n;
      }
      // Wholly inside one glyph: the entity is that glyph's.
      if (want > 0.999 && O.owner[i] < c.entity.size()) {
        ++full;
        entity_wrong += f.entity[i] != c.entity[O.owner[i]];
      }
    }
    ASSERT_GT(n, 0u);
    const double mean = sum / double(n);
    EXPECT_LE(mean, 0.01) << size << " px/em";
    EXPECT_EQ(entity_wrong, 0u) << size << " px/em: of " << full << " pixels inside a glyph";
    inside += full;
    std::printf("[ slug ] %s: %.0f px/em turned %.0f deg, %ux%u: mean |error| %.5f over %zu pixels, largest %.4f\n",
                rhi::backendName(backend()), size, degrees, f.width, f.height, mean, n, most);
  }
  EXPECT_GT(inside, 1000u) << "pixels wholly inside one glyph, where the entity is checked";

  // The card's inputs are buffers: a frame of the card changes no image's layout more often than the
  // same frame with a translucent quad in its place (on Vulkan each change is a full barrier, K2.d).
  const SlugCard c = slug_card("Sphinx", 20.0, 0.0);
  S::FrameSnapshotT t = unpack_snapshot(c.built.snapshot);
  kit::Scene q(uint32_t(t.view->frame_size->x()), uint32_t(t.view->frame_size->y()), 1);
  q.draw(q.quad_mesh({4, 4, 40, 20}, 10.0), 5, S::RadiometricDomain::DisplayReferred, true, {1, 1, 1}, 0.5, {0, 0, 0});
  cf::Built quad;
  q.finish(quad, "test:reinhard-w4", 4);
  auto layout_changes = [&](const cf::Built& b) {
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    r.read(r.render(input(b)));
    const uint64_t before = dev_->syncCounters().layoutTransitions;
    r.read(r.render(input(b)));
    return dev_->syncCounters().layoutTransitions - before;
  };
  const uint64_t quad_changes = layout_changes(quad);
  EXPECT_EQ(layout_changes(c.built), quad_changes);
  std::printf("[ slug ] image layout changes in a frame of one step: %llu, as a card and as a translucent quad\n",
              (unsigned long long)quad_changes);
}

// K6.h: a card's glyph coverage is a function of where the glyph lies in the pixel, so it moves as the
// glyph moves and never jumps. A card of typeset text whose edges, bars' free ends, corners and bowls
// cross the pixels is turned in its plane by a tenth of a degree a step (an edge moves at most about a
// tenth of a pixel); at every step each pixel's coverage, read from Y10 as the test above reads it, is
// within kMost of the exact area of the outlines in that pixel, so between steps it can change only as
// the area does, within twice that. The two-ray coverage this replaced (K6.b's) missed the area by up to
// a quarter of a pixel at the ends of bars and at curves' extrema at every size (0.33 at 112 px/em),
// and switched between those values as a pixel's centre crossed a feature's end: a pop of every such
// pixel at once, the same on both backends, which a comparison across backends cannot see. kMost: the
// outlines' cubics as quadratics (within 1/8192 of a path's extent), the halves Y10 holds, and the
// oracle's flattening (0.001 px). Only pixels the oracle finds one glyph touching are held to it: two
// glyphs in one pixel composite as layers, a + b - ab against the a + b of the area they cover
// (tier1.h, Cards), which this test does not measure; their count is printed.
TEST_P(FrameGpuTest, ACardGlyphsCoverageIsTheExactAreaOfItsPixelAsTheCardTurns) {
  constexpr double kMost = 0.02;
  const std::string text = "Ee = -7 + 3o x 4";
  for (const double size : {7.0, 14.0, 112.0}) {
    double worst = 0;
    size_t n = 0, shared = 0;
    for (int k = 0; k < 12; ++k) {
      const double degrees = 2.0 + 0.1 * k;
      SCOPED_TRACE(std::to_string(size) + " px/em, turned " + std::to_string(degrees) + " degrees");
      const SlugCard c = slug_card(text, size, degrees);
      uint32_t seen = dev_->errorCount();
      Y10Capture y10(*dev_);
      fr::FrameRenderer r(*dev_, resolve(c.built.preset, dev_->caps()), options());
      fr::FrameInput in = input(c.built);
      in.capture = y10.fn();
      const fr::FrameOutput out = r.render(in);
      r.read(out);
      expect_no_new_errors(*dev_, seen, "render");
      ASSERT_EQ(y10.steps(), 1u);
      const auto& O = c.oracle;
      double most = 0;
      size_t at = 0;
      for (size_t i = 0; i < O.coverage.size(); ++i) {
        if (O.owner[i] == palladion::reference::CoverageResult::kSeveral) {
          ++shared;
          continue;
        }
        const Y10Capture::Pixel p = y10.at(0, i);
        const double gpu = (p.O[0][0] + p.O[1][0] + p.O[2][0] + p.O[3][0]) / 4;
        const double e = std::abs(gpu - O.coverage[i]);
        if (e > most) most = e, at = i;
        n += gpu > 0 || O.coverage[i] > 0;
      }
      EXPECT_LE(most, kMost) << "pixel " << at % size_t(O.width) << ", " << at / size_t(O.width) << " (rows down): exact "
                             << O.coverage[at];
      worst = std::max(worst, most);
    }
    std::printf("[ card ] %s: %.0f px/em over 12 steps of a tenth of a degree: largest |coverage - exact area| %.4f over %zu pixels"
                " (%zu where two glyphs meet, not held)\n",
                rhi::backendName(backend()), size, worst, n, shared);
  }
}

// K6.h: a glyph claims no pixel it does not reach where its edges lie exactly on the pixel grid, as a
// card facing the camera can put them (labels, fraction bars). A front-facing card (1 plane unit a pixel)
// carries 8 x 8 pixel squares, each edge on a pixel boundary, at distances along x and along y from 0 to
// across the frame; around each, the one pixel ring outside it must hold no layer (every sample's colour
// 0) and the background's entity, and the square's own edge pixels its entity. The card's origin is at
// the frame's lower-left corner (its anchor there), then off the frame below and left of it (its anchor
// clamped to that corner, the squares' maps far from their card's origin). The figure printed is the
// largest distance from the frame's lower-left corner at which a ring holds nothing, and the rings that
// do not.
TEST_P(FrameGpuTest, AGlyphOnThePixelGridClaimsNoPixelOutsideItAtAnyDistance) {
  for (const auto& [W, H, ox, oy] : {std::tuple<uint32_t, uint32_t, int, int>{640, 360, 0, 0}, {640, 360, -1500, -900},
                                       {3840, 2160, 0, 0}, {3840, 2160, -2500, -1700}}) {
    SCOPED_TRACE(std::to_string(W) + "x" + std::to_string(H) + ", the card's origin at (" + std::to_string(ox) + ", " + std::to_string(oy) + ")");
    std::vector<SquareGlyph> g;
    std::vector<std::array<int, 2>> at;  // each square's lower-left corner, pixels from the frame's lower-left
    const auto next = [](int d) { return d < 16 ? 16 : std::max(d * 3 / 2, d + 12); };  // squares and rings apart
    for (int d = 0; d + 12 < int(W); d = next(d)) at.push_back({4 + d, 4});
    for (int d = 16; d + 12 < int(H); d = next(d)) at.push_back({4, 4 + d});
    for (int d = 16; d + 12 < int(H); d = next(d)) at.push_back({4 + d * int(W) / int(H), 4 + d});
    for (const auto& a : at) g.push_back({{8, 0, 0, 8, float(a[0] - ox), float(a[1] - oy)}, {1, 1, 1}});
    const cf::Built b = square_card(W, H, {{1.0, double(ox), double(oy)}}, S::RadiometricDomain::DisplayReferred, g);
    uint32_t seen = dev_->errorCount();
    Y10Capture y10(*dev_);
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    fr::FrameInput in = input(b);
    in.capture = y10.fn();
    const fr::FrameOutput out = r.render(in);
    const fr::CpuFrame f = r.read(out);
    expect_no_new_errors(*dev_, seen, "render");
    ASSERT_EQ(y10.steps(), 1u);
    const uint32_t background = f.entity[size_t(H - 1) * W + (W - 1)];  // the frame's top-right corner: empty
    double clean_to = -1;
    size_t dirty_rings = 0, wrong_inside = 0;
    for (size_t j = 0; j < at.size(); ++j) {
      const int x0 = at[j][0], y0 = at[j][1];
      bool clean = true;
      for (int y = y0 - 1; y <= y0 + 8; ++y)
        for (int x = x0 - 1; x <= x0 + 8; ++x) {
          const size_t i = size_t(int(H) - 1 - y) * W + size_t(x);  // rows down
          const bool ring = x == x0 - 1 || x == x0 + 8 || y == y0 - 1 || y == y0 + 8;
          if (ring) {
            const Y10Capture::Pixel p = y10.at(0, i);
            bool empty = f.entity[i] == background;
            for (int k = 0; k < 4; ++k) empty = empty && p.O[k][0] == 0 && p.O[k][1] == 0 && p.O[k][2] == 0;
            if (!empty) {
              clean = false;
              ADD_FAILURE() << "square " << j << " at (" << x0 << ", " << y0 << "): pixel (" << x << ", " << y << ") outside it holds entity "
                            << f.entity[i] << ", sample 0 colour " << p.O[0][0];
            }
          } else if (x == x0 || x == x0 + 7 || y == y0 || y == y0 + 7) {
            wrong_inside += f.entity[i] != 100 + j;
          }
        }
      const double dist = std::hypot(double(x0), double(y0));
      if (clean) clean_to = std::max(clean_to, dist);
      dirty_rings += !clean;
    }
    EXPECT_EQ(wrong_inside, 0u) << "edge pixels inside a square not holding its entity";
    std::printf("[ card grid ] %s %ux%u, origin (%d, %d): %zu squares, rings holding something %zu, clean out to %.0f pixels\n",
                rhi::backendName(backend()), W, H, ox, oy, at.size(), dirty_rings, clean_to);
  }
}

// K6.h: a curve that touches a corner of the pixel's footprint from outside adds nothing. On a card
// facing the camera (1 plane unit a pixel) two right triangles have hypotenuses on lines x + y = c
// through pixel corners, one filling below its line and one above, each long (an edge long against the
// pixel is where the edge integrals would cancel badly); every pixel that touches a hypotenuse only at
// one corner, from the side the triangle does not fill, holds no layer and the background's entity.
TEST_P(FrameGpuTest, ACurveTouchingAPixelsCornerFromOutsideAddsNothing) {
  for (const auto& [W, H] : {std::pair<uint32_t, uint32_t>{640, 360}, std::pair<uint32_t, uint32_t>{3840, 2160}}) {
    SCOPED_TRACE(std::to_string(W) + "x" + std::to_string(H));
    const int L = int(H) / 2 - 8;
    kit::Scene sc(W, H, 1);
    sc.snapshot().view->background = std::make_unique<S::Vec3f>(0.0f, 0.0f, 0.0f);
    auto card = std::make_unique<S::InWorldCardT>();
    card->entity = 5;
    card->domain = S::RadiometricDomain::DisplayReferred;
    {
      const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -float(W) / 2, -float(H) / 2, -10, 1};
      card->plane.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m)));
    }
    std::map<Hash, cf::Bytes> paths;
    // Triangle 0 fills x + y <= c0 (corner at (4, 4)); triangle 1 fills x + y >= c1 (corner at (W - 4, H - 4)).
    const int x0 = 4, y0 = 4, x1 = int(W) - 4, y1 = int(H) - 4;
    const std::vector<std::vector<double>> tris = {{double(x0), double(y0), double(x0 + L), double(y0), double(x0), double(y0 + L)},
                                                   {double(x1), double(y1), double(x1 - L), double(y1), double(x1), double(y1 - L)}};
    for (size_t j = 0; j < tris.size(); ++j) {
      S::PathDataT pd;
      pd.verbs = {uint8_t(S::PathVerb::MoveTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::Close)};
      pd.points = tris[j];
      const cf::Bytes bytes = pack(pd);
      const Hash h = palladion::ir::blake3(bytes);
      paths.emplace(h, bytes);
      auto d = std::make_unique<S::Draw2DT>();
      d->entity = uint32_t(100 + j);
      S::PathGeometryT g;
      g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
      d->geometry.Set(std::move(g));
      const float id[6] = {1, 0, 0, 1, 0, 0};
      d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(id));
      d->fill_rule = S::FillRule::NonZero;
      S::SolidPaintT paint;
      paint.color = std::make_unique<S::Vec4f>(1.0f, 1.0f, 1.0f, 1.0f);
      d->paint.Set(std::move(paint));
      d->opacity = 1.0f;
      card->draws.push_back(std::move(d));
    }
    sc.snapshot().tier1->cards.push_back(std::move(card));
    cf::Built b;
    sc.finish(b, "test:reinhard-w4", 4);
    for (auto& [h, bytes] : paths) b.resources.emplace(h, std::move(bytes));
    uint32_t seen = dev_->errorCount();
    Y10Capture y10(*dev_);
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    fr::FrameInput in = input(b);
    in.capture = y10.fn();
    const fr::FrameOutput out = r.render(in);
    const fr::CpuFrame f = r.read(out);
    expect_no_new_errors(*dev_, seen, "render");
    ASSERT_EQ(y10.steps(), 1u);
    const uint32_t background = f.entity[size_t(H / 2) * W + W / 2];  // between the triangles: empty
    size_t checked = 0, held = 0, missing = 0;
    for (int k = 1; k < L - 1; ++k) {
      // Across the same corner, the pixel inside each triangle (its corner on the hypotenuse): wholly
      // covered, so it holds that triangle's entity and its colour.
      const std::pair<int, int> inside[2] = {{x0 + k - 1, y0 + L - k - 1}, {x1 - k, y1 - L + k}};
      for (size_t j = 0; j < 2; ++j) {
        const size_t i = size_t(int(H) - 1 - inside[j].second) * W + size_t(inside[j].first);
        const double v = y10.at(0, i).O[0][0];  // white paint, wholly covered: in (0, 1], finite (a half NaN decodes large)
        const bool bad = f.entity[i] != 100 + j || !(v > 0 && v <= 1.0);
        if (bad && missing++ < 5)
          ADD_FAILURE() << "pixel (" << inside[j].first << ", " << inside[j].second << ") inside triangle " << j << " holds entity "
                        << f.entity[i];
      }
      // Triangle 0: the pixel whose lower-left corner is (x0 + k, y0 + L - k). Triangle 1: the pixel whose
      // upper-right corner is (x1 - k, y1 - L + k).
      for (const auto& [px, py] : {std::pair<int, int>{x0 + k, y0 + L - k}, std::pair<int, int>{x1 - k - 1, y1 - L + k - 1}}) {
        const size_t i = size_t(int(H) - 1 - py) * W + size_t(px);
        const Y10Capture::Pixel p = y10.at(0, i);
        bool empty = f.entity[i] == background;
        for (int s = 0; s < 4; ++s) empty = empty && p.O[s][0] == 0;
        ++checked;
        if (!empty && held++ < 5)
          ADD_FAILURE() << "pixel (" << px << ", " << py << ") touches a hypotenuse at a corner only, yet holds entity " << f.entity[i]
                        << ", sample 0 colour " << p.O[0][0];
      }
    }
    EXPECT_EQ(held, 0u) << "of " << checked << " pixels touching a hypotenuse at one corner";
    EXPECT_EQ(missing, 0u) << "pixels inside a triangle across a hypotenuse not holding it";
    std::printf("[ card corner ] %s %ux%u: %zu pixels touching a hypotenuse at one corner, %zu holding something\n",
                rhi::backendName(backend()), W, H, checked, held);
  }
}

// Card glyphs of alpha about and below a half's least: 2^-22 to 2^-24, kept, then 2^-26 to 2^-30,
// whose stored alpha rounds to 0 whatever the coverage (2^-25, the tie, is left out: an interior
// pixel's coverage is 1 or a rounding below it), lit hard over a lit wall, so that their premultiplied
// radiance is far above their alpha.
cf::Built tiny_alpha_card(int glyphs) {
  std::vector<SquareGlyph> g;
  for (int j = 0; j < glyphs; ++j)
    g.push_back({{8, 0, 0, 8, float(2 + 9 * j), 4}, {1, 0.8, 0.6}, float(std::ldexp(1.0, j < 3 ? -22 - j : -23 - j))});
  return square_card(80, 16, {{1, 0.37, 0.21}}, S::RadiometricDomain::SceneReferred, g, 1e6f, true);
}

// A card fragment whose alpha rounds to zero as its layer stores it (a half) still adds its
// premultiplied radiance (tier1_card.slang, cardLayerKept), and is no entity (FD5: by alpha alone). A
// white scene-referred card of opacity 2^-26 lit to pre-exposed radiance 2^26 (premultiplied 1) over
// an opaque black scene-referred surface: the pixel reads TM(1), 0.53125 display-linear under
// reinhard-w4, within one code, and is the surface's entity.
TEST_P(FrameGpuTest, ACardLayerWhoseStoredAlphaIsZeroKeepsItsRadiance) {
  const uint32_t N = 32;
  const auto black_surface = [&](kit::Scene& sc) {
    const float e = float(std::ldexp(1.0, 26));  // the environment: lit paper's radiance, exposure 1 (kit)
    sc.snapshot().tier1->sky = palladion::ir::even_sky({e, e, e});
    sc.draw(sc.quad_mesh({0, 0, double(N), double(N)}, 20.0), 1, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, {0, 0, 0});
    sc.snapshot().tier1->draws.back()->material->metalness = 1;  // f0 = its base, black: it reflects nothing
  };
  const cf::Built b = square_card(N, N, {{1, 0, 0}}, S::RadiometricDomain::SceneReferred,
                                  {{{24, 0, 0, 24, 4, 4}, {1, 1, 1}, float(std::ldexp(1.0, -26))}}, 0, false, black_surface);
  const fr::CpuFrame f = render(*dev_, b);
  const int want = int(std::floor(255.0 * cf::srgb_encode(fr::reinhard_w4(1.0)) + 0.5));
  ASSERT_EQ(fr::reinhard_w4(1.0), 0.53125);
  size_t wrong = 0, not_surface = 0, shown = 0;
  for (uint32_t row = 6; row < 26; ++row)  // wholly inside the square
    for (uint32_t x = 6; x < 26; ++x) {
      const size_t i = size_t(row) * N + x;
      for (int c = 0; c < 3; ++c) {
        const int got = f.rgba8[i * 4 + size_t(c)];
        if (std::abs(got - want) > 1) {
          ++wrong;
          if (shown++ < 4) ADD_FAILURE() << "pixel " << x << "," << row << " channel " << c << ": " << got << ", want " << want;
        }
      }
      not_surface += f.entity[i] != 1u;
    }
  EXPECT_EQ(wrong, 0u) << "the card's radiance over the black surface";
  EXPECT_EQ(not_surface, 0u) << "a layer of stored alpha 0 is no entity";
  // Under a card of opacity 0, the surface is black.
  const fr::CpuFrame bare =
      render(*dev_, square_card(N, N, {{1, 0, 0}}, S::RadiometricDomain::SceneReferred, {{{24, 0, 0, 24, 4, 4}, {1, 1, 1}, 0.0f}}, 0, false, black_surface));
  EXPECT_EQ(bare.rgba8[(size_t(16) * N + 16) * 4], 0);
}

// A glyph whose path-to-card map mirrors (negative determinant) is lit as the card's front: its quad
// winds the other way, which the rasteriser's facing would otherwise report as the card's back.
TEST_P(FrameGpuTest, ACardGlyphMirroredByItsMapIsLitAsTheCardsFront) {
  const float s = 20;
  const cf::Built b = square_card(64, 32, {{1, 0.37, 0.21}}, S::RadiometricDomain::SceneReferred,
                                  {{{s, 0, 0, s, 6, 6}, {0.8, 0.6, 0.4}}, {{-s, 0, 0, s, 38 + s, 6}, {0.8, 0.6, 0.4}}}, 2.0f);
  const fr::CpuFrame f = render(*dev_, b);
  // Pixels wholly inside each square: x 7..25 and 39..57, rows (from the top) 32 - 26 .. 32 - 7.
  size_t differ = 0, lit = 0;
  for (uint32_t row = 7; row < 25; ++row)
    for (uint32_t x = 7; x < 25; ++x) {
      const size_t a = (size_t(row) * 64 + x) * 4, m = (size_t(row) * 64 + x + 32) * 4;
      for (int c = 0; c < 3; ++c) differ += f.rgba8[a + c] != f.rgba8[m + c];
      lit += f.rgba8[a] > 100;
    }
  EXPECT_GT(lit, 300u) << "the unmirrored square is lit from the front";
  EXPECT_EQ(differ, 0u) << "the mirrored square is lit as the unmirrored one";
}

// A glyph's quad covers its coverage at every shutter step: its margin is the one the step where it
// is smallest on screen needs (in path units, the largest), not the one of the step where it is
// largest. Two steps, the square 40 pixels a side in one (left) and 4 in the other (right): every
// pixel of the small square within FD15's mean of its exact area coverage. The large step is rendered
// as it is when every step needs only its margin (a glyph's coverage reads its curves, never its
// padded quad): the left half, which sees only the large square, is
// byte-identical to that of the same card whose other step shows the square at the large scale too,
// out of the left half (a quad of the single large step's margin; a single-step frame would differ
// by the shutter average's rounding).
TEST_P(FrameGpuTest, ACardQuadCoversItsGlyphAtTheStepWhereItIsSmallest) {
  const uint32_t W = 128, H = 64;
  const double big[3] = {40, 6.37, 10.21}, small[3] = {4, 100.37, 20.21};
  const cf::Built b = square_card(W, H, {{big[0], big[1], big[2]}, {small[0], small[1], small[2]}}, S::RadiometricDomain::DisplayReferred,
                                  {{{1, 0, 0, 1, 0, 0}, {1, 1, 1}}});
  const fr::CpuFrame f = render(*dev_, b);
  // The right half sees only the small square: the frame there is half its coverage.
  double sum = 0, most = 0;
  size_t n = 0;
  for (uint32_t row = 0; row < H; ++row)
    for (uint32_t x = 64; x < W; ++x) {
      const double y0 = H - row - 1.0;
      const double ix = std::max(0.0, std::min(x + 1.0, small[1] + small[0]) - std::max(double(x), small[1]));
      const double iy = std::max(0.0, std::min(y0 + 1.0, small[2] + small[0]) - std::max(y0, small[2]));
      const double want = ix * iy;
      const double got = 2 * cf::srgb_decode(f.rgba8[(size_t(row) * W + x) * 4] / 255.0);
      if (want > 0 || got > 0) {
        sum += std::abs(got - want);
        most = std::max(most, std::abs(got - want));
        ++n;
      }
    }
  ASSERT_GT(n, 16u);
  EXPECT_LE(sum / double(n), 0.01) << "largest " << most;
  const fr::CpuFrame same = render(*dev_, square_card(W, H, {{big[0], big[1], big[2]}, {big[0], small[1], small[2]}},
                                                      S::RadiometricDomain::DisplayReferred, {{{1, 0, 0, 1, 0, 0}, {1, 1, 1}}}));
  size_t differ = 0;
  for (uint32_t row = 0; row < H; ++row)
    for (uint32_t x = 0; x < 64; ++x)
      for (int c = 0; c < 4; ++c) differ += f.rgba8[(size_t(row) * W + x) * 4 + size_t(c)] != same.rgba8[(size_t(row) * W + x) * 4 + size_t(c)];
  EXPECT_EQ(differ, 0u) << "the large step's pixels against a quad of its own margin";
}

// A card's coverage has no constant in path units (its tests are relative to the footprint, and the
// glyph's inverse map scales with its map), so a path and the same path in other units (its points
// scaled by k, its map by 1 / k: here powers of two, so every product is exact) render the same; at
// 2^-80 a pixel's derivatives in path units are about 2^-84, whose squares are below float's range.
TEST_P(FrameGpuTest, APathAndItsInverselyScaledEquivalentRenderTheSame) {
  const fr::CpuFrame base = render(*dev_, slug_card("Sphinx QS@", 21.0, 0.0).built);
  for (const double k : {std::ldexp(1.0, -24), std::ldexp(1.0, 16), std::ldexp(1.0, -80)}) {
    SCOPED_TRACE("path scale " + std::to_string(k));
    const fr::CpuFrame f = render(*dev_, slug_card("Sphinx QS@", 21.0, 0.0, k).built);
    ASSERT_EQ(f.rgba8.size(), base.rgba8.size());
    int most = 0;
    for (size_t i = 0; i < f.rgba8.size(); ++i) most = std::max(most, std::abs(int(f.rgba8[i]) - int(base.rgba8[i])));
    EXPECT_LE(most, 1) << "path units x " << k;
  }
}

// A tilted card under a perspective camera (K6.g): a red backing (Draw2D 0, opacity 0.85) and a
// white square on it (Draw2D 1, opacity 1), display-referred over black, the card tilted `turn`
// degrees more about X. `backing` false: the backing at opacity 0, which adds no layer. `corners`:
// the square's projected corners in pixels, when given.
cf::Built tilted_card(double turn, bool backing, std::array<std::array<double, 2>, 4>* corners = nullptr) {
  const uint32_t W = 160, H = 96;
  const double fov = 0.6;
  const auto edit = [&](kit::Scene& sc) {
    S::CameraStepT& cam = *sc.snapshot().view->steps[0];
    cam.projection = S::Projection::Perspective;
    cam.vertical_fov = float(fov);
    cam.ortho_height = 0;
    cam.near = 0.5f;
    cam.far = 100.0f;
    // The plane: plane units are metres, turned 50 + turn degrees about X and 25 about Y, 8 m away.
    const double ax = -(50.0 + turn) * std::numbers::pi / 180, ay = 25.0 * std::numbers::pi / 180;
    const double cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay);
    // R = Ry Rx; columns: R e_x, R e_y, R e_z.
    const double r[3][3] = {{cy, sy * sx, sy * cx}, {0, cx, -sx}, {-sy, cy * sx, cy * cx}};  // r[col][row]
    const float m[16] = {float(r[0][0]), float(r[0][1]), float(r[0][2]), 0, float(r[1][0]), float(r[1][1]), float(r[1][2]), 0,
                         float(r[2][0]), float(r[2][1]), float(r[2][2]), 0, 0.2f, 0.1f, -8.0f, 1};
    auto& card = *sc.snapshot().tier1->cards[0];
    card.plane.clear();
    card.plane.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m)));
    if (corners) {
      const double f = 1.0 / std::tan(fov / 2), aspect = double(W) / H;
      const double sq[4][2] = {{-1.5, -0.8}, {1.5, -0.8}, {1.5, 0.8}, {-1.5, 0.8}};
      for (int k = 0; k < 4; ++k) {
        double v[3];
        for (int j = 0; j < 3; ++j) v[j] = m[j] * sq[k][0] + m[4 + j] * sq[k][1] + m[12 + j];
        const double ndx = f / aspect * v[0] / -v[2], ndy = f * v[1] / -v[2];
        (*corners)[k] = {(ndx * 0.5 + 0.5) * W, (0.5 - ndy * 0.5) * H};
      }
    }
  };
  return square_card(W, H, {{1, 0, 0}}, S::RadiometricDomain::DisplayReferred,
                     {{{5, 0, 0, 3, -2.5, -1.5}, {1, 0, 0}, backing ? 0.85f : 0.0f}, {{3, 0, 0, 1.6f, -1.5, -0.8f}, {1, 1, 1}, 1.0f}}, 0,
                     false, edit);
}

// K6.h: a pass that has seen no card makes no card pipeline (tier1.h, make_card_pipelines). One pass
// prepares and records three frames without a card, then three of a card on a plane that moves per
// shutter step (four steps), then a cardless frame again: the card pipelines are made at the first card
// snapshot, once, and every recording completes.
TEST_P(FrameGpuTest, APassMakesItsCardPipelinesAtItsFirstCardAndOnlyThen) {
  namespace t1 = palladion::render::tier1;
  constexpr uint32_t W = 160, H = 90;
  kit::Scene s(W, H, 1);
  s.draw(s.quad_mesh({10, 10, 80, 60}, 5.0), 1, S::RadiometricDomain::DisplayReferred, true, {0.2, 0.6, 0.4}, 0.5, {0, 0, 0});
  cf::Built plain;
  s.finish(plain, "test:reinhard-w4", 4);
  const cf::Built card = square_card(W, H, {{1.0, 0.0, 0.0}, {1.0, 3.0, 1.0}, {1.0, 6.0, 2.0}, {1.0, 9.0, 3.0}},
                                     S::RadiometricDomain::DisplayReferred, {{{8, 0, 0, 8, 20, 20}, {1, 1, 1}}});
  uint32_t seen = dev_->errorCount();
  t1::Tier1Pass pass(*dev_, W, H, 1, {}, GetParam().variant);
  EXPECT_EQ(pass.card_pipelines_made(), 0u) << "the constructor made a card pipeline";
  auto frame = [&](const cf::Built& b, uint32_t made, uint32_t steps) {
    t1::PreparedPtr p = pass.prepare(*flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data()), 4, input(b).resources);
    EXPECT_EQ(pass.card_pipelines_made(), made) << "after prepare";  // made by prepare, before any slot is used
    EXPECT_EQ(t1::Tier1Pass::steps_3d(*p), steps);
    pass.begin(0, *p);
    rhi::CommandEncoder* e = dev_->beginCommands();
    for (uint32_t k = 0; k < t1::Tier1Pass::steps_3d(*p); ++k) pass.record(*e, 0, *p, k);
    dev_->wait(dev_->submit(e));
    const t1::Usage u = pass.check(0);
    EXPECT_FALSE(u.overflow);
  };
  for (int f = 0; f < 3; ++f) frame(plain, 0, 1);
  EXPECT_EQ(pass.card_pipelines_made(), 0u) << "cardless frames made a card pipeline";
  for (int f = 0; f < 3; ++f) {
    frame(card, 1, 4);
    EXPECT_EQ(pass.card_pipelines_made(), 1u) << "after card frame " << f;
  }
  frame(plain, 1, 1);
  pass.make_card_pipelines();
  EXPECT_EQ(pass.card_pipelines_made(), 1u) << "make_card_pipelines is not idempotent";
  expect_no_new_errors(*dev_, seen, "render");
}

// The layers of one card lie in its plane, so they tie in depth and their order on the card decides
// which is in front, at every sample, on every backend (K6.g; tier1.h, ties at equal depth): a tilted
// card under a perspective camera, at 21 angles a quarter of a degree apart. Inside the white square
// (every pixel at least 2.5 pixels inside its projected edges) the frame is white and the square's
// entity: a sample where the backing sorted in front of it would tint the pixel red. Wherever the
// square is the front layer at sample 0 without the backing, it is with the backing too.
TEST_P(FrameGpuTest, TheLayersOfATiltedCardTieByTheirOrderOnTheCard) {
  const uint32_t W = 160;
  size_t inside = 0, tinted = 0, behind = 0, shown = 0;
  for (int k = 0; k <= 20; ++k) {
    const double turn = 0.25 * k;
    std::array<std::array<double, 2>, 4> q{};
    const fr::CpuFrame f = render(*dev_, tilted_card(turn, true, &q));
    const fr::CpuFrame alone = render(*dev_, tilted_card(turn, false));
    ASSERT_EQ(f.entity.size(), f.rgba8.size() / 4);
    ASSERT_EQ(alone.entity.size(), f.entity.size());
    // Signed distance to each edge of the (convex) projected square, positive inside.
    double orient = 0;
    for (int e = 0; e < 4; ++e) orient += q[e][0] * q[(e + 1) % 4][1] - q[(e + 1) % 4][0] * q[e][1];
    for (size_t i = 0; i < f.entity.size(); ++i) {
      const double px = double(i % W) + 0.5, py = double(i / W) + 0.5;
      double inset = 1e9;
      for (int e = 0; e < 4; ++e) {
        const double ex = q[(e + 1) % 4][0] - q[e][0], ey = q[(e + 1) % 4][1] - q[e][1];
        const double d = ((px - q[e][0]) * ey - (py - q[e][1]) * ex) / std::hypot(ex, ey) * (orient > 0 ? -1 : 1);
        inset = std::min(inset, d);
      }
      const uint8_t* c = &f.rgba8[i * 4];
      if (inset >= 2.5) {
        ++inside;
        if (c[0] != c[1] || c[0] != c[2] || f.entity[i] != 101u) {
          ++tinted;
          if (shown++ < 6)
            ADD_FAILURE() << "turn " << turn << ", pixel " << i % W << "," << i / W << ": rgb " << int(c[0]) << "," << int(c[1]) << ","
                          << int(c[2]) << ", entity " << f.entity[i];
        }
      }
      behind += alone.entity[i] == 101u && f.entity[i] != 101u;
    }
  }
  EXPECT_GT(inside, 21u * 400u) << "the square's inside is too small to test";
  EXPECT_EQ(tinted, 0u) << "pixels inside the square where the backing is in front at some sample";
  EXPECT_EQ(behind, 0u) << "pixels where the square is in front at sample 0 alone and behind the backing with it";
}

// A card whose path is a resource, in a frame given no resource callback: refused with its code.
TEST_P(FrameGpuTest, ACardPathWithoutAResourceCallbackIsRefused) {
  const cf::Built b = square_card(32, 32, {{1, 0, 0}}, S::RadiometricDomain::DisplayReferred, {{{8, 0, 0, 8, 4, 4}, {1, 1, 1}}});
  fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
  fr::FrameInput in = input(b);
  in.resources = nullptr;
  try {
    r.submit(in);
    ADD_FAILURE() << "not refused";
  } catch (const fr::Refused& e) {
    EXPECT_TRUE(e.diagnostics.contains("TIER1_RESOURCE_INVALID")) << e.what();
  }
  expect_same(r.read(r.render(input(b))), render(*dev_, b), "after the refusal");
}

// A 64 x 64 frame of one KernelGeometry draw a grid (a plane of the parameters, 20 m away) and
// `rects` overlay rectangles: one large, or one a pixel.
cf::Built kernel_frame(const std::vector<std::pair<uint32_t, uint32_t>>& grids, uint32_t rects) {
  namespace pe = palladion::eval;
  pe::Builder gb;
  const auto u = gb.param(0), v = gb.param(1);
  const auto z = -1.0 * (20.0 + 0.001 * u);
  const std::vector<uint32_t> outs = {u.id, v.id, z.id};
  const std::vector<uint8_t> graph_bytes = pe::serialize(gb.graph);
  const Hash kernel = palladion::ir::blake3(graph_bytes);
  kit::Scene sc(64, 64, 1);
  for (size_t j = 0; j < grids.size(); ++j)
    sc.draw(sc.quad_mesh({0, 0, 1, 1}, 5.0 + double(j)), 3, S::RadiometricDomain::DisplayReferred, false, {0.6, 0.5, 0.4}, 1, {0, 0, 0});
  if (rects == 1) sc.overlay_rect(0, {4, 4, 30, 30}, {0.9, 0.2, 0.1}, 0.7, 11);
  for (uint32_t i = 0; rects > 1 && i < rects; ++i) {
    const double x = i % 64, y = (i / 64) % 64;
    sc.overlay_rect(0, {x + 0.25, y + 0.25, x + 0.75, y + 0.75}, {0.1, 0.2, 0.9}, 0.5, 12 + i);
  }
  cf::Built b;
  sc.finish(b, "test:reinhard-w4", 4);
  S::FrameSnapshotT t = unpack_snapshot(b.snapshot);
  for (size_t j = 0; j < grids.size(); ++j) {
    S::KernelGeometryT k;
    k.kernel = std::make_unique<S::Hash256>(flatbuffers::span<const uint8_t, 32>(kernel.bytes.data(), 32));
    k.outputs = outs;
    k.leaf_count = 0;
    k.u_samples = grids[j].first;
    k.v_samples = grids[j].second;
    k.domain = std::make_unique<S::Vec4f>(-20.0f, 20.0f, -20.0f, 20.0f);
    t.tier1->draws[j]->geometry.Set(std::move(k));
  }
  b.resources[kernel] = graph_bytes;
  b.snapshot = pack(t);
  return b;
}

// A device that forwards everything to a real one, except that it fails to create the buffers whose
// label is `fail` (a device failure the renderer cannot check ahead), reports `caps` (the real
// device's, unless a test changes them), reads timestamps through `read_timestamps` when it is set,
// and records the serials waited on.
class FailingDevice final : public rhi::Device {
 public:
  explicit FailingDevice(rhi::Device& d) : caps_(d.caps()), d_(d) {}
  std::string fail;
  rhi::Caps caps_;
  std::function<bool(rhi::Device&, rhi::SubmitSerial, std::span<uint64_t>)> read_timestamps;
  std::vector<rhi::SubmitSerial> waits;

  const rhi::Caps& caps() const override { return caps_; }
  rhi::Texture* createTexture(const rhi::TextureDesc& x) override { return d_.createTexture(x); }
  rhi::Texture* createTextureView(rhi::Texture* t, const rhi::TextureViewDesc& x) override { return d_.createTextureView(t, x); }
  rhi::Texture* importTexture(const rhi::TextureDesc& x, const rhi::ExternalImage& e) override { return d_.importTexture(x, e); }
  rhi::Buffer* createBuffer(const rhi::BufferDesc& x) override { return fail == x.label ? nullptr : d_.createBuffer(x); }
  rhi::ExportedMemory exportMemory(rhi::Buffer* b) override { return d_.exportMemory(b); }
  int exportTimeline() override { return d_.exportTimeline(); }
  rhi::Sampler* createSampler(const rhi::SamplerDesc& x) override { return d_.createSampler(x); }
  rhi::BindGroupLayout* createBindGroupLayout(const rhi::BindGroupLayoutDesc& x) override { return d_.createBindGroupLayout(x); }
  rhi::BindGroup* createBindGroup(const rhi::BindGroupDesc& x) override { return d_.createBindGroup(x); }
  rhi::ShaderModule* createShaderModule(const rhi::ShaderModuleDesc& x) override { return d_.createShaderModule(x); }
  rhi::RenderPipeline* createRenderPipeline(const rhi::RenderPipelineDesc& x) override { return d_.createRenderPipeline(x); }
  rhi::ComputePipeline* createComputePipeline(const rhi::ComputePipelineDesc& x) override { return d_.createComputePipeline(x); }
  void destroy(rhi::Texture* x) override { d_.destroy(x); }
  void destroy(rhi::Buffer* x) override { d_.destroy(x); }
  void destroy(rhi::Sampler* x) override { d_.destroy(x); }
  void destroy(rhi::BindGroupLayout* x) override { d_.destroy(x); }
  void destroy(rhi::BindGroup* x) override { d_.destroy(x); }
  void destroy(rhi::ShaderModule* x) override { d_.destroy(x); }
  void destroy(rhi::RenderPipeline* x) override { d_.destroy(x); }
  void destroy(rhi::ComputePipeline* x) override { d_.destroy(x); }
  void writeBuffer(rhi::Buffer* b, uint64_t offset, const void* data, uint64_t size) override { d_.writeBuffer(b, offset, data, size); }
  void writeTexture(rhi::Texture* t, const void* data, uint32_t bytesPerRow) override { d_.writeTexture(t, data, bytesPerRow); }
  rhi::CommandEncoder* beginCommands(rhi::Queue q) override { return d_.beginCommands(q); }
  rhi::SubmitSerial submit(rhi::CommandEncoder* e) override { return d_.submit(e); }
  bool completed(rhi::SubmitSerial s) override { return d_.completed(s); }
  void wait(rhi::SubmitSerial s) override {
    waits.push_back(s);
    d_.wait(s);
  }
  void settle(rhi::SubmitSerial s) override { d_.settle(s); }
  bool failedBetween(rhi::SubmitSerial a, rhi::SubmitSerial b) override { return d_.failedBetween(a, b); }
  rhi::SubmitSerial lastSubmitted() const override { return d_.lastSubmitted(); }
  void notifyCompleted(rhi::SubmitSerial s, std::function<void(rhi::SubmitOutcome)> fn) override { d_.notifyCompleted(s, std::move(fn)); }
  std::vector<uint64_t> mapped_sizes;
  const void* mapRead(rhi::Buffer* b) override {
    mapped_sizes.push_back(b->desc.size);
    return d_.mapRead(b);
  }
  bool readTimestamps(rhi::SubmitSerial s, std::span<uint64_t> ns) override {
    return read_timestamps ? read_timestamps(d_, s, ns) : d_.readTimestamps(s, ns);
  }
  uint32_t errorCount() override { return d_.errorCount(); }
  rhi::SyncCounters syncCounters() const override { return d_.syncCounters(); }
  rhi::PipelineCacheStats pipelineCacheStats() const override { return d_.pipelineCacheStats(); }

 private:
  rhi::Device& d_;
};

TEST_P(FrameGpuTest, PickReadbackIsBoundedAndPreservesOrder) {
  // A native tile pass needs the actual Metal device. Keep the forwarding map probe 2D-only.
  const cf::Built scene = stress(331, 197, false);
  FailingDevice dev(*dev_);
  fr::FrameRenderer r(dev, resolve(scene.preset, dev.caps()), options());
  const auto out = r.render(input(scene));
  const uint64_t count = uint64_t(out.width) * out.height;
  const uint64_t points[] = {count - 1, 0, count / 2, 0};
  dev.mapped_sizes.clear();
  const auto picks = r.read_entities(out, points);
  ASSERT_EQ(dev.mapped_sizes.size(), 1u);
  EXPECT_LE(dev.mapped_sizes.front(), 1024u);
  const auto all = r.read(out);
  ASSERT_EQ(picks.size(), std::size(points));
  for (size_t i = 0; i < picks.size(); ++i) EXPECT_EQ(picks[i], all.entity.at(points[i]));
  dev.mapped_sizes.clear();
  std::vector<uint64_t> sweep;
  for (uint64_t i = 0; i < count; i += 17) sweep.push_back(count - 1 - i);
  const auto many = r.read_entities(out, sweep);
  EXPECT_EQ(dev.mapped_sizes.size(), 1u);
  ASSERT_EQ(many.size(), sweep.size());
  for (size_t i = 0; i < many.size(); ++i) ASSERT_EQ(many[i], all.entity.at(sweep[i]));
  EXPECT_EQ(r.read_entities(out, points), picks);
  const auto before = dev.lastSubmitted();
  EXPECT_TRUE(r.read_entities(out, {}).empty());
  EXPECT_THROW(r.read_entities(out, std::span(&count, 1)), std::out_of_range);
  EXPECT_EQ(dev.lastSubmitted(), before);
  const auto colour_only = r.render(input(scene, false));
  EXPECT_THROW(r.read_entities(colour_only, points), std::invalid_argument);
}

// A refused frame records nothing (every limit is checked before the first command): the device's
// passes and the slot's Y5 (the overlay's records, in the slot's buffers) stay as the last frame left
// them, whichever limit refuses it: a KernelGeometry job the pre-pass will not run, a valid job then an
// overlay over Tier 0's binding, or a valid job then an oversized one.
TEST_P(FrameGpuTest, ARefusedFrameRecordsNothingAndLeavesTheSlotsOverlayAsItWas) {
  const auto built = kernel_frame;
  const std::pair<uint32_t, uint32_t> fine{8, 8}, oversized{2049, 2048};  // the latter over abi.h's samples a step
  const cf::Built a = built({fine}, 1);
  fr::FrameOptions o = options(1);
  o.overlay_binding_limit = uint64_t(64) * 64 * 16;  // a's Y5 fits; 4096 rectangles' paints do not
  fr::FrameRenderer r(*dev_, resolve(a.preset, dev_->caps()), o);
  const fr::FrameOutput out = r.render(input(a));
  ASSERT_NE(out.overlay.overlay, nullptr);
  const uint64_t bytes = uint64_t(64) * 64 * 16;
  const std::vector<uint32_t> before = read_buffer(*dev_, out.overlay.overlay, bytes);
  const struct {
    const char* name;
    cf::Built frame;
    const char* code;
  } refused[] = {{"an oversized job", built({oversized}, 1), "TIER1_KERNEL_GEOMETRY_INVALID"},
                 {"a job, then an oversized overlay", built({fine}, 4096), "FRAME_OVERLAY_TOO_LARGE"},
                 {"a job, then an oversized one", built({fine, oversized}, 1), "TIER1_KERNEL_GEOMETRY_INVALID"}};
  for (const auto& c : refused) {
    const uint64_t passes = dev_->syncCounters().passes;
    try {
      r.submit(input(c.frame));
      ADD_FAILURE() << c.name << ": not refused";
    } catch (const fr::Refused& e) {
      EXPECT_TRUE(e.diagnostics.contains(c.code)) << c.name << ": " << e.what();
    }
    EXPECT_EQ(dev_->syncCounters().passes, passes) << c.name << ": the refused frame recorded passes";
    EXPECT_EQ(read_buffer(*dev_, out.overlay.overlay, bytes), before) << c.name << ": the slot's Y5 changed under a refused frame";
  }
}

// A pre-pass job the device fails to record (prepare checked it, so not a refusal) is a device
// failure (frame.h): submit throws std::runtime_error carrying the pre-pass's reason, never a Refused,
// and the frame's slot is consumed with its encoder submitted; the renderer goes on with the next
// slot. Run on abuf_px_cs only: the tile pass reaches the Metal device behind the Device interface,
// which the forwarding device does not have.
TEST_P(FrameGpuTest, APrePassJobTheDeviceFailsIsADeviceFailureThatConsumesTheSlot) {
  if (GetParam().variant != palladion::render::tier1::kAbufPxCs) GTEST_SKIP() << "the forwarding device has no native passes";
  const cf::Built b = kernel_frame({{8, 8}}, 1);
  FailingDevice dev(*dev_);
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), options(2));
  dev.fail = "expr out";
  try {
    r.submit(input(b));
    ADD_FAILURE() << "the device's failure was not reported";
  } catch (const fr::Refused& e) {
    ADD_FAILURE() << "a device failure became a refusal: " << e.what();
  } catch (const std::runtime_error& e) {
    EXPECT_NE(std::string(e.what()).find("the device failed the pre-pass"), std::string::npos) << e.what();
    EXPECT_NE(std::string(e.what()).find("the device refused a pre-pass buffer"), std::string::npos) << e.what();
  }
  dev.fail.clear();
  const fr::Ticket t = r.submit(input(b));
  EXPECT_EQ(t.slot, 1u) << "the failed frame did not consume its slot";
  expect_same(r.read(r.finish(t)), render(*dev_, b), "the next frame");
}

// C1 K2.g, the expression pre-pass's share (cpp/render/expr): its kernels record into the frame's
// submission, so a failed one fails the frame, and a new renderer's frame equals a fresh device's.
TEST_P(FrameGpuTest, AKernelFrameWhoseSubmissionFailedIsADeviceFailure) {
  const cf::Built b = kernel_frame({{8, 8}}, 1);
  CollectingDevice cd(backend());
  rhi::Device& dev = *cd.dev;
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), options(2));
  palladion::rhi::testing::failSubmission(dev, dev.lastSubmitted() + 1);
  EXPECT_TRUE(frame_failed([&] { r.render(input(b)); }).first) << "finish returned the failed frame";
  fr::FrameRenderer fresh(dev, resolve(b.preset, dev.caps()), options(2));
  expect_same(fresh.read(fresh.render(input(b))), render(*dev_, b), "a new renderer's frame");
  cd.expect_only_injected();
}

// Profiling (FrameStats::gpu_ns) is opt-in. Off, nothing is read, so a frame finished after more
// submissions than the device keeps timestamps for raises nothing; on, gpu_ns spans the recording
// by its own timestamps' indices, past those a capture writes.
TEST_P(FrameGpuTest, ProfilingIsOptInAndReadsTheRecordingsOwnTimestamps) {
  const cf::Built b = fixture("f12").build();
  {
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), options());
    const fr::Ticket t = r.submit(input(b));
    // Each submission writes a timestamp where the device has them, so the history (which keeps the last
    // 256 submissions that wrote any) has expired the frame's: a renderer that read it without
    // FrameOptions::profile would report a device error. Each is waited for: Metal's counter heaps, one
    // a submission in flight, are a system-wide resource that 300 at once can exhaust.
    for (int i = 0; i < 300; ++i) {
      rhi::CommandEncoder* e = dev_->beginCommands();
      if (dev_->caps().timestamps) e->writeTimestamp();
      dev_->wait(dev_->submit(e));
    }
    const uint32_t errors = dev_->errorCount();
    const fr::FrameOutput out = r.finish(t);
    EXPECT_EQ(dev_->errorCount(), errors);
    EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Off);
    EXPECT_EQ(out.stats.gpu_ns, 0u);
    for (const fr::PassTime& p : out.stats.passes) EXPECT_EQ(p.measured + p.missing, 0u);
    EXPECT_GT(out.stats.cpu_submit_ns, 0u);
  }
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  fr::FrameOptions o = options();
  o.profile = true;
  fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
  fr::FrameInput in = input(b);
  in.capture = [](rhi::CommandEncoder& e, const fr::StepCapture&) {
    for (int i = 0; i < 3; ++i) e.writeTimestamp();
  };
  const fr::FrameOutput out = r.render(in);
  EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Measured);
  EXPECT_GT(out.stats.gpu_ns, 0u);
  for (const fr::PassTime& p : out.stats.passes) EXPECT_EQ(p.measured + p.missing, 0u) << "no pass was asked for";
}

// K6.d: FrameOptions::passes brackets every instance of each pass it names, on both backends (Metal's
// timestamps bracket work since K2's timestamp branch), each read into FrameStats::passes; every
// bracket lies inside the recording, so no pass, and no sum of passes that do not contain each other,
// exceeds the frame's own GPU time.
TEST_P(FrameGpuTest, EveryPassAskedForIsBracketedAndInsideTheFrame) {
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  for (const auto& [name, b] : {std::pair<std::string, cf::Built>{"two steps, split runs", two_steps(331, 197, true)},
                                {"f12", fixture("f12").build()}}) {
    SCOPED_TRACE(name);
    fr::FrameOptions o = options();
    o.profile = true;
    o.passes = fr::kAllPasses;
    uint32_t seen = dev_->errorCount();
    fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
    // Frame 0 is not the one measured: a fresh renderer's pools start small (tier1::Limits: one
    // A-buffer node a pixel), so its first frame of these fixtures overflows and is rendered again,
    // and a re-rendered frame's times are its last recording's, which has no Tier 0 (frame.h,
    // FrameStats::passes). The second frame starts at the grown sizes and is recorded once.
    r.render(input(b));
    const fr::FrameOutput out = r.render(input(b));
    expect_no_new_errors(*dev_, seen, "render");
    const fr::FrameStats& st = out.stats;
    ASSERT_EQ(st.renders, 1u);
    ASSERT_EQ(st.gpu_time, fr::GpuTime::Measured);
    ASSERT_TRUE(st.tier1);
    auto at = [&](fr::Pass p) { return st.passes[size_t(p)]; };
    const bool tile = GetParam().variant == palladion::render::tier1::kTile;
    const uint32_t bands = st.bands;
    const struct {
      fr::Pass pass;
      uint32_t count;
    } want[] = {{fr::Pass::Prepass, 1},
                {fr::Pass::Tier0, 1},
                {fr::Pass::Step3D, st.steps_3d},
                {fr::Pass::Opaque, tile ? 0 : st.steps_3d},
                {fr::Pass::Build, tile ? 0 : st.steps_3d * bands},
                {fr::Pass::Resolve, tile ? 0 : st.steps_3d * bands},
                {fr::Pass::Tile, tile ? st.steps_3d * bands : 0},
                {fr::Pass::TileDepth, tile ? st.steps_3d * bands : 0},
                {fr::Pass::Composite, st.steps}};
    uint64_t inner = 0;
    for (const auto& w : want) {
      const fr::PassTime t = at(w.pass);
      EXPECT_EQ(t.measured, w.count) << fr::pass_name(w.pass);
      EXPECT_EQ(t.missing, 0u) << fr::pass_name(w.pass);
      EXPECT_LE(t.ns, st.gpu_ns) << fr::pass_name(w.pass);
      if (w.count && w.pass != fr::Pass::Prepass && w.pass != fr::Pass::Tier0) EXPECT_GT(t.ns, 0u) << fr::pass_name(w.pass);
      if (w.pass != fr::Pass::Step3D) inner += t.ns;
    }
    // The passes besides Step3D, which contains the 3D ones, do not overlap.
    EXPECT_LE(inner, st.gpu_ns);
    EXPECT_LE(at(fr::Pass::Step3D).ns + at(fr::Pass::Composite).ns + at(fr::Pass::Tier0).ns + at(fr::Pass::Prepass).ns, st.gpu_ns);
    // Bracketing changes no pixel.
    expect_same(r.read(out), render(*dev_, b), "the frame with and without brackets");
  }
}

// The brackets a frame writes stay within its share of the device's timestamps (FrameOptions::passes):
// past it a bracket is not written and counts missing, the frame's own pair is kept, and the device
// reports nothing. On abuf_px_cs only: the tile pass reaches the Metal device behind the Device
// interface, which the forwarding device does not have.
TEST_P(FrameGpuTest, BracketsPastTheTimestampBudgetAreMissingNotErrors) {
  if (GetParam().variant != palladion::render::tier1::kAbufPxCs) GTEST_SKIP() << "the forwarding device has no native passes";
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  const cf::Built b = two_steps(331, 197, true);
  FailingDevice dev(*dev_);
  dev.caps_.maxTimestampsPerSubmission = 7;  // the frame's pair and two brackets, with one to spare
  fr::FrameOptions o = options();
  o.profile = true;
  o.passes = fr::pass_bit(fr::Pass::Composite);
  const uint32_t seen = dev_->errorCount();
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), o);
  const fr::FrameOutput out = r.render(input(b));
  EXPECT_EQ(dev_->errorCount(), seen);
  EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Measured);
  const fr::PassTime c = out.stats.passes[size_t(fr::Pass::Composite)];
  ASSERT_EQ(out.stats.steps, 2u);
  EXPECT_EQ(c.measured + c.missing, 2u);
  // 1 (the frame's first) + 2 + 2 + 1 (its last) = 6 <= 7: both composites fit.
  EXPECT_EQ(c.missing, 0u);
  dev.caps_.maxTimestampsPerSubmission = 5;  // one bracket and the frame's pair
  fr::FrameRenderer r2(dev, resolve(b.preset, dev.caps()), o);
  const fr::FrameOutput out2 = r2.render(input(b));
  EXPECT_EQ(dev_->errorCount(), seen);
  EXPECT_EQ(out2.stats.gpu_time, fr::GpuTime::Measured);
  const fr::PassTime c2 = out2.stats.passes[size_t(fr::Pass::Composite)];
  EXPECT_EQ(c2.measured, 1u);
  EXPECT_EQ(c2.missing, 1u);
  // Nested: a 3D step's own pass opens inside Step3D, so its bracket also leaves room for Step3D's
  // close. With 5: the frame's first (1), step 0's Step3D (2), its Opaque would need 2 more, Step3D's
  // close and the frame's last (6 > 5): missing; Step3D closes (3); step 1's Step3D would need
  // 3 + 2 + the last = 6: missing, and its Opaque too; the frame's last (4).
  o.passes = fr::pass_bit(fr::Pass::Step3D) | fr::pass_bit(fr::Pass::Opaque);
  fr::FrameRenderer r3(dev, resolve(b.preset, dev.caps()), o);
  r3.render(input(b));  // the pools grow on a first frame; the second is recorded once
  const fr::FrameOutput out3 = r3.render(input(b));
  EXPECT_EQ(dev_->errorCount(), seen);
  ASSERT_EQ(out3.stats.renders, 1u);
  EXPECT_EQ(out3.stats.gpu_time, fr::GpuTime::Measured);
  const fr::PassTime step = out3.stats.passes[size_t(fr::Pass::Step3D)], opaque = out3.stats.passes[size_t(fr::Pass::Opaque)];
  EXPECT_EQ(step.measured, 1u);
  EXPECT_EQ(step.missing, 1u);
  EXPECT_EQ(opaque.measured, 0u);
  EXPECT_EQ(opaque.missing, 2u);
}

// K6.d review: a capture's timestamps count against the frame's share and never take the ones the
// frame has reserved. With 5: the frame's first (1), step 0's composite bracket (3: 1 + 2 + the last
// <= 5), step 0's capture one timestamp (4: 3 + 1 + the last <= 5), then none; step 1's composite
// bracket would need 4 + 2 + 1 = 7: missing; the capture none; the frame's last (5). So the frame's
// time is measured and the capture's later timestamps are refused (~0u), with no device error.
TEST_P(FrameGpuTest, ACapturesTimestampsLeaveTheFramesReservedOnesFree) {
  if (GetParam().variant != palladion::render::tier1::kAbufPxCs) GTEST_SKIP() << "the forwarding device has no native passes";
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  const cf::Built b = two_steps(331, 197, true);
  FailingDevice dev(*dev_);
  dev.caps_.maxTimestampsPerSubmission = 5;
  fr::FrameOptions o = options();
  o.profile = true;
  o.passes = fr::pass_bit(fr::Pass::Composite);
  const uint32_t seen = dev_->errorCount();
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), o);
  r.render(input(b));  // the pools grow on a first frame; the second is recorded once
  uint32_t accepted = 0, refused = 0;
  fr::FrameInput in = input(b);
  in.capture = [&](rhi::CommandEncoder& e, const fr::StepCapture&) {
    for (int k = 0; k < 8; ++k) (e.writeTimestamp() == ~0u ? refused : accepted)++;
  };
  const fr::FrameOutput out = r.render(in);
  EXPECT_EQ(dev_->errorCount(), seen);
  ASSERT_EQ(out.stats.renders, 1u);
  EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Measured);
  EXPECT_EQ(accepted, 1u);
  EXPECT_EQ(refused, 15u);
  const fr::PassTime c = out.stats.passes[size_t(fr::Pass::Composite)];
  EXPECT_EQ(c.measured, 1u);
  EXPECT_EQ(c.missing, 1u);
}

// K6.d review: a capture's timestamps alone ask for no read. With a share of 1 and no frame pair, the
// composite brackets are never written; the capture's one timestamp fits, and finish reads nothing.
TEST_P(FrameGpuTest, ACapturesTimestampsAloneAreNotRead) {
  if (GetParam().variant != palladion::render::tier1::kAbufPxCs) GTEST_SKIP() << "the forwarding device has no native passes";
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  const cf::Built b = two_steps(331, 197, true);
  FailingDevice dev(*dev_);
  dev.caps_.maxTimestampsPerSubmission = 1;
  int reads = 0;
  dev.read_timestamps = [&](rhi::Device& d, rhi::SubmitSerial s, std::span<uint64_t> ns) {
    ++reads;
    return d.readTimestamps(s, ns);
  };
  fr::FrameOptions o = options();
  o.passes = fr::pass_bit(fr::Pass::Composite);
  const uint32_t seen = dev_->errorCount();
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), o);
  r.render(input(b));  // the pools grow on a first frame; the second is recorded once
  reads = 0;
  uint32_t accepted = 0;
  fr::FrameInput in = input(b);
  in.capture = [&](rhi::CommandEncoder& e, const fr::StepCapture&) { accepted += e.writeTimestamp() != ~0u; };
  const fr::FrameOutput out = r.render(in);
  EXPECT_EQ(dev_->errorCount(), seen);
  ASSERT_EQ(out.stats.renders, 1u);
  EXPECT_EQ(accepted, 1u);
  EXPECT_EQ(reads, 0);
  EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Off);
  const fr::PassTime c = out.stats.passes[size_t(fr::Pass::Composite)];
  EXPECT_EQ(c.measured, 0u);
  EXPECT_EQ(c.missing, out.stats.steps);
}

// K6.d, FrameStats::gpu_ns from more than one read: an entry the device has not checked yet
// (rhi Device::kTimestampNotYet, which Metal reports for a recording past 2 s) is never taken for a
// time; finish waits for the device's last submission, after which the device vouches for every
// entry, and reads again. An entry refused for good (0) is Missing, never a time. The device's
// answers are scripted (a forwarding device), since a real one gives them only past 2 s of GPU work.
TEST_P(FrameGpuTest, ATimeNotYetCheckedIsReadAgainAndARefusedOneIsMissing) {
  if (GetParam().variant != palladion::render::tier1::kAbufPxCs) GTEST_SKIP() << "the forwarding device has no native passes";
  if (!dev_->caps().timestamps) GTEST_SKIP() << "the device's timestamps do not bracket work";
  const cf::Built b = fixture("f12").build();
  FailingDevice dev(*dev_);
  fr::FrameOptions o = options(2);
  o.profile = true;
  o.passes = fr::pass_bit(fr::Pass::Composite);
  fr::FrameRenderer r(dev, resolve(b.preset, dev.caps()), o);
  // Not yet: the first read of the frame's timestamps reports every entry not yet checked, the second
  // forwards. A later frame is in flight when the first is finished, so the wait is for it.
  int reads = 0;
  size_t waits_at_first_read = 0;
  dev.read_timestamps = [&](rhi::Device& d, rhi::SubmitSerial s, std::span<uint64_t> ns) {
    if (++reads == 1) {
      waits_at_first_read = dev.waits.size();
      std::fill(ns.begin(), ns.end(), rhi::Device::kTimestampNotYet);
      return false;
    }
    return d.readTimestamps(s, ns);
  };
  const fr::Ticket first = r.submit(input(b));
  const fr::Ticket second = r.submit(input(b));
  const fr::FrameOutput out = r.finish(first);
  EXPECT_EQ(reads, 2) << "the frame's timestamps were not read again";
  ASSERT_GT(dev.waits.size(), waits_at_first_read);
  EXPECT_EQ(dev.waits.back(), dev.lastSubmitted()) << "read again before the device's last submission completed";
  EXPECT_EQ(out.stats.gpu_time, fr::GpuTime::Measured);
  EXPECT_GT(out.stats.gpu_ns, 0u);
  EXPECT_EQ(out.stats.passes[size_t(fr::Pass::Composite)].measured, 1u);
  // Refused: every read of the next frame's timestamps reports the frame's last one refused (0) and the
  // first not yet checked, the rest forwarded; the read again finds them the same.
  reads = 0;
  dev.read_timestamps = [&](rhi::Device& d, rhi::SubmitSerial s, std::span<uint64_t> ns) {
    ++reads;
    d.readTimestamps(s, ns);
    ns.front() = rhi::Device::kTimestampNotYet;
    ns.back() = 0;
    return false;
  };
  const fr::FrameOutput out2 = r.finish(second);
  EXPECT_EQ(reads, 2);
  EXPECT_EQ(out2.stats.gpu_time, fr::GpuTime::Missing);
  EXPECT_EQ(out2.stats.gpu_ns, 0u);
  const fr::PassTime c = out2.stats.passes[size_t(fr::Pass::Composite)];
  EXPECT_EQ(c.measured, 1u) << "a bracket of entries read whole is a time";
  EXPECT_EQ(c.missing, 0u);
}

// FD15, variants of one pass on one device: every pixel within one code, bit identity reported; and
// the entity buffers identical (K6.b). Run under the tile parameter, against abuf_px_cs.
TEST_P(FrameGpuTest, TheTileVariantIsWithinOneCodeOfAbufPxCsWithTheSameEntityBuffer) {
  if (GetParam().variant != palladion::render::tier1::kTile) GTEST_SKIP() << "compares tile with abuf_px_cs";
  std::vector<std::pair<std::string, cf::Built>> frames;
  for (const char* n : {"f12", "tm-mean", "swap-steps-a", "swap-pixel-a", "swap-pixel-b", "k6-partial-coverage",
                        "k6-half-white-over-surface", "k6-grey-card"})
    frames.emplace_back(n, fixture(n).build());
  frames.emplace_back("stress", stress(331, 197));
  frames.emplace_back("two steps, split runs", two_steps(331, 197, true));
  frames.emplace_back("slug card", slug_card("Sphinx of black quartz, judge my vow", 23.0, 4.0).built);
  frames.emplace_back("card of tiny alpha, high radiance", tiny_alpha_card(8));
  for (const auto& [name, b] : frames) {
    SCOPED_TRACE(name);
    const fr::CpuFrame tile = render(*dev_, b);
    g_transparency = std::string(palladion::render::tier1::kAbufPxCs);
    const fr::CpuFrame abuf = render(*dev_, b);
    g_transparency = std::string(palladion::render::tier1::kTile);
    ASSERT_EQ(tile.rgba8.size(), abuf.rgba8.size());
    int most = 0;
    size_t differ = 0, shown = 0;
    for (size_t i = 0; i < tile.rgba8.size(); ++i) {
      const int d = std::abs(int(tile.rgba8[i]) - int(abuf.rgba8[i]));
      most = std::max(most, d);
      differ += d != 0;
      if (d > 1 && shown++ < 8)
        ADD_FAILURE() << name << ": pixel " << (i / 4) % tile.width << "," << (i / 4) / tile.width << " channel " << i % 4 << ": tile "
                      << int(tile.rgba8[i]) << ", abuf_px_cs " << int(abuf.rgba8[i]) << "; entity " << tile.entity[i / 4] << " / "
                      << abuf.entity[i / 4];
    }
    EXPECT_LE(most, 1) << name;
    size_t entity_differ = 0;
    for (size_t i = 0; i < tile.entity.size(); ++i) entity_differ += tile.entity[i] != abuf.entity[i];
    EXPECT_EQ(entity_differ, 0u) << name << ": entity buffers differ";
    std::printf("[ variants ] %s: max %d code(s), %zu bytes differ%s\n", name.c_str(), most, differ, differ ? "" : " (bit-identical)");
  }
}

// K6.f: the shading compiled for 0, 1 and 2 lights (tier1_geometry.slang, kLightsSpecialised) stores
// exactly what the loop over the step's count stores, so the form a frame takes enters no key. Lit
// triangles at odd angles with normals of their own per vertex, opaque and translucent, of metalness
// 0 and above, under lights from the front, the side and behind (a light a surface faces away from
// is skipped), each frame rendered both ways and compared on its target, entity buffer and every
// value of Y10.
TEST_P(FrameGpuTest, LightFormsAreBitIdentical) {
  const uint32_t W = 211, H = 149;
  auto lit = [&](uint32_t lights) {
    kit::Scene s(W, H, 1);
    cf::Built b;
    std::mt19937 rng(20261210);
    std::uniform_real_distribution<double> ux(0, W), uy(0, H), uc(0, 1), un(-1, 1);
    std::vector<Hash> meshes;
    for (int i = 0; i < 20; ++i) {
      S::MeshDataT m;
      double p[3][2];
      for (auto& q : p) q[0] = ux(rng) - W / 2.0, q[1] = H / 2.0 - uy(rng);
      const double cross = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
      if (cross < 0) std::swap(p[1], p[2]);
      for (auto& q : p) {
        m.positions.insert(m.positions.end(), {float(q[0]), float(q[1]), float(-(2.0 + 30.0 * uc(rng)))});
        double n[3] = {un(rng), un(rng), 0.4 + uc(rng)};
        const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        m.normals.insert(m.normals.end(), {float(n[0] / len), float(n[1] / len), float(n[2] / len)});
      }
      m.indices = {0, 1, 2};
      cf::Bytes bytes = pack(m);
      const Hash h = palladion::ir::blake3(bytes);
      b.resources.emplace(h, std::move(bytes));
      const bool translucent = i % 3 != 0;
      s.draw(h, uint32_t(i + 1), S::RadiometricDomain::SceneReferred, translucent, {uc(rng), uc(rng), uc(rng)},
             translucent ? 0.3 + 0.5 * uc(rng) : 1.0, {0.1 * uc(rng), 0, 0});
    }
    S::FrameSnapshotT& t = s.snapshot();
    for (size_t i = 0; i < t.tier1->draws.size(); ++i) {
      t.tier1->draws[i]->material->metalness = i % 4 == 1 ? float(0.2 + 0.8 * uc(rng)) : 0.0f;
      t.tier1->draws[i]->material->roughness = float(0.05 + 0.9 * uc(rng));
    }
    const float dirs[3][3] = {{0.48f, 0.36f, 0.8f}, {-0.8f, 0.6f, 0.0f}, {0.0f, -0.6f, -0.8f}};
    for (uint32_t l = 0; l < lights; ++l) {
      t.tier1->lamps.push_back(palladion::ir::still_sun({dirs[l][0], dirs[l][1], dirs[l][2]}, {1.0f, 0.9f - 0.2f * l, 0.8f}, 2.0f + l));
    }
    t.tier1->sky = palladion::ir::even_sky({0.05f, 0.04f, 0.06f});
    cf::Built k;
    s.finish(k, "test:reinhard-w4", 4);
    for (auto& [h, v] : b.resources) k.resources.emplace(h, std::move(v));
    return k;
  };
  for (uint32_t lights = 0; lights <= 2; ++lights) {
    SCOPED_TRACE("lights " + std::to_string(lights));
    const cf::Built b = lit(lights);
    Y10Capture ca(*dev_), cb(*dev_);
    auto frame = [&](Y10Capture& cap, bool dynamic) {
      fr::FrameOptions o = options();
      o.limits.test_dynamic_lights = dynamic;
      uint32_t seen = dev_->errorCount();
      fr::FrameRenderer r(*dev_, resolve(b.preset, dev_->caps()), o);
      fr::FrameInput in = input(b);
      in.capture = cap.fn();
      const fr::FrameOutput out = r.render(in);
      fr::CpuFrame f = r.read(out);
      expect_no_new_errors(*dev_, seen, dynamic ? "the loop's render" : "the specialised render");
      return f;
    };
    const fr::CpuFrame a = frame(ca, false), d = frame(cb, true);
    expect_same(a, d, "the form compiled for the count against the loop");
    ASSERT_EQ(ca.steps(), 1u);
    ASSERT_EQ(cb.steps(), 1u);
    size_t differ = 0, unresolved = 0;
    for (size_t i = 0; i < size_t(W) * H; ++i) {
      const Y10Capture::Pixel p = ca.at(0, i), q = cb.at(0, i);
      bool same = p.unresolved == q.unresolved;
      unresolved += p.unresolved;
      for (int j = 0; j < 4 && same; ++j) {
        same = std::bit_cast<uint64_t>(p.W[j]) == std::bit_cast<uint64_t>(q.W[j]);
        for (int c = 0; c < 3; ++c)
          same = same && std::bit_cast<uint64_t>(p.O[j][c]) == std::bit_cast<uint64_t>(q.O[j][c]) &&
                 std::bit_cast<uint64_t>(p.S[j][c]) == std::bit_cast<uint64_t>(q.S[j][c]);
      }
      differ += !same;
    }
    EXPECT_EQ(differ, 0u) << "pixels whose Y10 differs between the two forms";
    EXPECT_GT(unresolved, 0u) << "the frame has no pixel whose samples differ: the store went unchecked";
  }
}

// ---- the device's half conversions (C1 FD10, Rounding) ----------------------------------------

// A half's value as a float, exactly (the integer decode the passes used before K6.f).
static float exact_half(uint16_t h) {
  const uint32_t sign = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
  uint32_t bits;
  if (e == 0) {
    const float v = float(m) * 5.9604644775390625e-8f;  // m x 2^-24, exact
    std::memcpy(&bits, &v, 4);
    bits |= sign;
  } else if (e == 31) {
    bits = sign | 0x7F800000u | (m << 13);
  } else {
    bits = sign | ((e + 112u) << 23) | (m << 13);
  }
  return std::bit_cast<float>(bits);
}

// Every pass reads a stored half through the device's conversion (half16.slang's unpackHalf2: on
// SPIR-V GLSL.std.450 UnpackHalf2x16, on Metal as_type<half>). That is the integer decode's value
// for each of the 65,536 halves in both positions of a word, subnormals and signed zeros included,
// on this device; a NaN half reads as some NaN. A driver that starts flushing half subnormals fails
// here, on the gate's GPU hosts.
TEST_P(FrameGpuTest, HalfDecodeIsTheExactValueOfEveryHalf) {
  namespace t1s = palladion::render::tier1::shaders;
  rhi::Device& d = *dev_;
  rhi::ShaderModule* m = rhi::createShaderModule(d, t1s::tier1_half_check());
  ASSERT_TRUE(m);
  rhi::BindGroupLayout* layout = rhi::createBindGroupLayout(d, t1s::tier1_half_check(), 0);
  ASSERT_TRUE(layout);
  rhi::BindGroupLayout* layouts[] = {layout};
  rhi::ComputePipelineDesc pd;
  pd.compute = {m, "csHalfDecode"};
  pd.bindGroupLayouts = layouts;
  pd.label = "test.half_decode";
  rhi::ComputePipeline* pipe = d.createComputePipeline(pd);
  ASSERT_TRUE(pipe);
  const uint64_t bytes = 65536ull * 2 * 4;
  rhi::Buffer* out = d.createBuffer({bytes, rhi::kBufStorage | rhi::kBufCopySrc, "test.half_decode.out"});
  const rhi::BindGroupEntry entry{0, out};
  rhi::BindGroup* group = d.createBindGroup({layout, std::span(&entry, 1), "test.half_decode"});
  ASSERT_TRUE(out && group);
  rhi::CommandEncoder* e = d.beginCommands();
  rhi::BindGroup* groups[] = {group};
  rhi::ComputePass* c = e->beginComputePass({groups, "test.half_decode"});
  c->setPipeline(pipe);
  c->setBindGroup(0, group);
  c->dispatch(65536 / 64);
  c->end();
  d.wait(d.submit(e));
  const std::vector<uint32_t> got = read_buffer(d, out, bytes);
  size_t wrong = 0;
  std::string first;
  for (uint32_t t = 0; t < 65536; ++t)
    for (int k = 0; k < 2; ++k) {
      const uint16_t h = uint16_t(k == 0 ? t : (t ^ 0xFFFFu));
      const float want = exact_half(h), have = std::bit_cast<float>(got[2 * t + k]);
      const bool ok = std::isnan(want) ? std::isnan(have) : std::bit_cast<uint32_t>(want) == got[2 * t + k];
      if (ok) continue;
      if (++wrong <= 8) {
        char line[96];
        std::snprintf(line, sizeof line, " half %04x: want %08x got %08x;", h, std::bit_cast<uint32_t>(want), got[2 * t + k]);
        first += line;
      }
    }
  EXPECT_EQ(wrong, 0u) << "halves the device decodes otherwise:" << first;
  d.destroy(group);
  d.destroy(out);
  d.destroy(pipe);
  d.destroy(layout);
  d.destroy(m);
}

INSTANTIATE_TEST_SUITE_P(Backends, FrameGpuTest, ::testing::ValuesIn(params()),
                         [](const auto& info) { return std::string(rhi::backendName(info.param.backend)) + "_" + info.param.variant; });
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(FrameGpuTest);
