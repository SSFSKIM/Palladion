// The frame entry point (frame.h): Tier 0, Tier 1 and the composite of one snapshot, through the RHI.
#include "palladion/render/frame/frame.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/ir/snapshot.h"
#include "palladion/render/frame/view_transform.h"
#include "ocio_views.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/shader.h"
#include "palladion/rhi/spike_ko.h"
#include "palladion/shaders/pld_frame_shaders.h"

namespace palladion::render::frame {

namespace S = palladion::schema;
using namespace palladion::rhi;

namespace {

constexpr uint64_t kUniformStride = 256;
constexpr uint32_t kFlagRuns = 1, kFlagOverlayEntity = 4;

// The composite's variants, one per kind of step (composite_common.slang's COMPOSITE_STEP and
// COMPOSITE_ENTITY), so that each pipeline declares exactly what its step writes.
enum StepKind : uint32_t { kOne, kOneEntity, kRun, kRunEntity, kLast, kStepKinds };
using SourceFn = const ShaderSource& (*)();
constexpr SourceFn kCompositeSources[2][kStepKinds] = {
    {shaders::composite_2d_one, shaders::composite_2d_one_entity, shaders::composite_2d_run, shaders::composite_2d_run_entity,
     shaders::composite_2d_last},
    {shaders::composite_3d_one, shaders::composite_3d_one_entity, shaders::composite_3d_run, shaders::composite_3d_run_entity,
     shaders::composite_3d_last}};

struct CompositeUniforms {  // composite_common.slang
  uint32_t size[4];
  uint32_t overlay[4];
  float background[4];
  uint32_t view[4];
};
static_assert(sizeof(CompositeUniforms) == 64);

[[noreturn]] void refuse(const ir::DiagnosticCode& code, std::string message) {
  ir::Diagnostics d;
  d.add(code, std::move(message));
  throw Refused(std::move(d));
}

// A frame refused for a failed submission (frame.h, Device failures).
[[noreturn]] void frame_failed(const std::string& message) {
  ir::Diagnostics d;
  d.add(ir::code("FRAME_SUBMISSION_FAILED"), message);
  throw FrameFailed(std::move(d));
}
// The same from inside the catch of the device's SubmissionFailed, which it nests.
[[noreturn]] void submission_failed(const std::string& what, const rhi::SubmissionFailed& e) {
  ir::Diagnostics d;
  d.add(ir::code("FRAME_SUBMISSION_FAILED"), what + ": " + e.what());
  std::throw_with_nested(FrameFailed(std::move(d)));
}

// The formula entry, then the build's OpenColorIO views (ocio_views.h) in shader-id order.
const std::vector<ViewTransformEntry>& views() {
  static const std::vector<ViewTransformEntry> v = [] {
    std::vector<ViewTransformEntry> e{
        {"test:reinhard-w4", ViewTransformKind::Formula, 1,
         "per channel clamp(x (1 + x/16) / (1 + x), 0, 1) of pre-exposed radiance x: TM(4) = 1, TM(2) = 0.75"}};
    for (size_t k = 0; k < detail::kOcio.count; ++k) {
      const detail::OcioViewRecord& r = detail::kOcio.views[k];
      e.push_back({r.name, ViewTransformKind::OpenColorIO, r.shader_id, r.source});
    }
    return e;
  }();
  return v;
}

// The encoder a capture records into: the frame's, through proxies of the interface passes the
// capture begins, so that when the capture throws, a pass it left open is ended before the frame's
// encoder is submitted (frame.h). Native passes are the backend's own objects (their native headers
// take them as given) and pass through untracked.
class CaptureEncoder final : public CommandEncoder {
 public:
  // `written`: the recording's count of its encoder's timestamps (FrameRenderer::Impl::Stamps), which a
  // capture's own timestamps advance, so the frame's brackets after it stay within the budget.
  // `room`: whether one more timestamp leaves the recording's reserved ones (the closes of open
  // brackets, the frame's last) within the budget; a capture's timestamp past it is refused (~0u).
  CaptureEncoder(CommandEncoder& e, uint32_t& written, std::function<bool()> room) : e_(e), written_(written), room_(std::move(room)) {}

  RenderPass* beginRenderPass(const RenderPassDesc& d) override {
    render_.in = e_.beginRenderPass(d);
    return render_.in ? &render_ : nullptr;
  }
  ComputePass* beginComputePass(const ComputePassDesc& d) override {
    compute_.in = e_.beginComputePass(d);
    return compute_.in ? &compute_ : nullptr;
  }
  void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t off, uint32_t row) override { e_.copyTextureToBuffer(src, dst, off, row); }
  void copyBufferToBuffer(Buffer* src, uint64_t so, Buffer* dst, uint64_t dof, uint64_t n) override { e_.copyBufferToBuffer(src, so, dst, dof, n); }
  void clearBuffer(Buffer* b, uint64_t off, uint64_t n) override { e_.clearBuffer(b, off, n); }
  uint32_t writeTimestamp() override {
    if (!room_()) return ~0u;
    const uint32_t i = e_.writeTimestamp();
    if (i != ~0u) written_ = std::max(written_, i + 1);
    return i;
  }
  NativePass* beginNativePass(const NativePassDesc& d) override { return e_.beginNativePass(d); }
  void handOff(Texture* t) override { e_.handOff(t); }
  void handOff(Buffer* b) override { e_.handOff(b); }
  void takeBack(Texture* t) override { e_.takeBack(t); }
  void takeBack(Buffer* b) override { e_.takeBack(b); }

  // Ends the interface pass the capture left open, if any.
  void end_open() {
    if (render_.in) render_.end();
    if (compute_.in) compute_.end();
  }

 private:
  struct Render final : RenderPass {
    RenderPass* in = nullptr;
    void setPipeline(RenderPipeline* p) override { in->setPipeline(p); }
    void setBindGroup(uint32_t i, BindGroup* g) override { in->setBindGroup(i, g); }
    void setVertexBuffer(uint32_t slot, Buffer* b, uint64_t off) override { in->setVertexBuffer(slot, b, off); }
    void setIndexBuffer(Buffer* b, IndexType t, uint64_t off) override { in->setIndexBuffer(b, t, off); }
    void setViewport(float x, float y, float w, float h, float mn, float mx) override { in->setViewport(x, y, w, h, mn, mx); }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override { in->setScissor(x, y, w, h); }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) override { in->draw(vc, ic, fv, fi); }
    void drawIndexed(uint32_t xc, uint32_t ic, uint32_t fx, int32_t vo, uint32_t fi) override { in->drawIndexed(xc, ic, fx, vo, fi); }
    void end() override {
      in->end();
      in = nullptr;
    }
  };
  struct Compute final : ComputePass {
    ComputePass* in = nullptr;
    void setPipeline(ComputePipeline* p) override { in->setPipeline(p); }
    void setBindGroup(uint32_t i, BindGroup* g) override { in->setBindGroup(i, g); }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { in->dispatch(x, y, z); }
    void end() override {
      in->end();
      in = nullptr;
    }
  };
  CommandEncoder& e_;
  uint32_t& written_;
  std::function<bool()> room_;
  Render render_;
  Compute compute_;
};

tier0::Mode tier0_mode(S::Tier0Mode m) {
  switch (m) {
    case S::Tier0Mode::Mask64: return tier0::Mode::Mask64;
    case S::Tier0Mode::Analytic: return tier0::Mode::Analytic;
    default: return tier0::Mode::Hybrid64;
  }
}

Pass pass_of(tier1::Phase p) {
  switch (p) {
    case tier1::Phase::Opaque: return Pass::Opaque;
    case tier1::Phase::Build: return Pass::Build;
    case tier1::Phase::Resolve: return Pass::Resolve;
    case tier1::Phase::Tile: return Pass::Tile;
    case tier1::Phase::TileDepth: return Pass::TileDepth;
  }
  return Pass::Step3D;
}

constexpr size_t kNoBracket = ~size_t(0);

}  // namespace

std::string_view pass_name(Pass p) {
  static constexpr std::string_view kNames[kPassCount] = {"prepass", "tier0", "step3d", "opaque", "build",
                                                          "resolve", "tile", "tile_depth", "composite"};
  return size_t(p) < kPassCount ? kNames[size_t(p)] : std::string_view("?");
}

std::span<const ViewTransformEntry> view_transforms() { return views(); }

const ViewTransformEntry* find_view_transform(std::string_view name) {
  for (const ViewTransformEntry& e : views())
    if (e.name == name) return &e;
  return nullptr;
}

ir::Hash colour_configuration_hash() {
  static const ir::Hash h = *ir::Hash::from_hex(detail::kOcio.config_hash);
  return h;
}

double reinhard_w4(double x) { return std::clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }

struct FrameRenderer::Impl {
  Device& dev;
  // The device's last serial when the renderer was made: a failed submission after it spends the renderer
  // (frame.h, Device failures). First, so the uploads the construction queues fall inside the window.
  SubmitSerial made;
  S::PresetSettingsT settings;
  std::string variant;
  uint32_t width, height, steps;
  FrameOptions opt;
  bool profile = false;    // FrameOptions::profile on a device whose timestamps bracket work
  uint32_t passes = 0;     // FrameOptions::passes on such a device, else 0
  uint32_t ts_budget = 0;  // the timestamps one recording may write (FrameOptions::passes)

  // A recording's timestamps (FrameOptions::profile and ::passes), by the indices its own writes returned.
  struct Stamps {
    struct Bracket {
      Pass pass;
      uint32_t before = ~0u, after = ~0u;  // ~0u: not written (past the budget, or refused by the encoder)
    };
    uint32_t first = ~0u, last = ~0u;  // around the recording (profile)
    uint32_t written = 0;              // the encoder's timestamps so far, by the last index one returned (a capture's included)
    uint32_t open = 0;                 // brackets written and not yet closed (Step3D around a 3D step's own)
    std::vector<Bracket> brackets;     // one per pass instance asked for
    void clear() {
      first = last = ~0u;
      written = open = 0;
      brackets.clear();
    }
  };

  tier0::ThreadPool pool;
  tier0::StripBuilder builder;
  tier0::GpuResolve overlay;
  std::unique_ptr<tier1::Tier1Pass> tier1;  // made by the first frame with Tier-1 content
  FrameSlots frame_slots;

  // The composite's variants, [with Tier-1 content][StepKind], each made by the first step that uses it.
  struct Composite {
    ShaderModule* module = nullptr;
    BindGroupLayout* layouts[2] = {};  // group 0; group 1 (Y10) with Tier-1 content
    ComputePipeline* pipeline = nullptr;
  };
  Composite composites[2][kStepKinds];
  Buffer* dummy_ro = nullptr;  // Y5's buffers when Tier 0 drew nothing (read only)
  Buffer* view_tables = nullptr;  // the OpenColorIO views' tables, written once
  Buffer *run_ow = nullptr, *run_s = nullptr, *frame_out = nullptr;  // shutter steps > 1
  Buffer *read_rgba = nullptr, *read_entity = nullptr;

  std::vector<tier0::StripBuffer> strips;
  tier0::OverlayLists lists;

  struct Slot {
    Texture* target = nullptr;
    Buffer* entity = nullptr;
    Buffer* uniforms = nullptr;
    std::vector<BindGroup*> groups;
    // Pins the frame's meshes until finish. Shared (spike B): a replayed frame's slots share its source's.
    std::shared_ptr<tier1::Prepared> prepared;
    CaptureFn capture;            // kept until finish
    tier0::GpuOutput y5;
    bool entity_requested = false;
    bool finished = true;
    uint64_t frame = 0;
    SubmitSerial serial = 0;
    FrameStats stats;
    std::array<float, 3> background{};
    uint32_t view_id = 0;
    Stamps stamps;  // the last recording's timestamps
  };
  std::vector<Slot> slot;
  uint32_t next_slot = 0;  // the slot FrameSlots::acquire hands out next (its rotation, frames.h)
  // Spike B's replay knock-out (palladion/rhi/spike_ko.h): what the last submit's recording used,
  // which FrameRenderer::replay records again (with `strips`, which only submit rewrites).
  struct ReplaySource {
    bool valid = false;
    std::shared_ptr<tier1::Prepared> prepared;
    FrameStats stats;
    std::array<float, 3> background{};
    uint32_t view_id = 0;
  } replay_src;
  uint64_t frames = 0;

  static uint32_t slots_of(const ResolvedPreset& p, const FrameOptions& o) {
    if (o.slots) return o.slots;
    return std::max<uint32_t>(1, p.table.tuning ? p.table.tuning->frames_in_flight : 1);
  }
  static int threads_of(const ResolvedPreset& p, const FrameOptions& o) {
    if (o.worker_threads >= 0) return o.worker_threads;
    return p.table.tuning ? int(p.table.tuning->worker_threads) : 0;
  }

  Impl(Device& d, const ResolvedPreset& p, const FrameOptions& o)
      : dev(d),
        made(d.lastSubmitted()),
        opt(o),
        pool(threads_of(p, o)),
        builder(pool),
        overlay(d, slots_of(p, o), o.overlay_binding_limit),
        frame_slots(d, slots_of(p, o)) {
    if (!p.table.settings) throw std::invalid_argument("FrameRenderer: the resolved preset has no settings");
    settings = *p.table.settings;
    profile = o.profile && d.caps().timestamps;
    passes = d.caps().timestamps ? o.passes & kAllPasses : 0;
    variant = std::string(p.variant(tier1::kTransparencyPass));
    width = settings.output_width;
    height = settings.output_height;
    steps = settings.shutter_steps;
    if (!width || !height || !steps) throw std::invalid_argument("FrameRenderer: zero output size or shutter steps");
    if (settings.output_transform != "sRGB")
      refuse(ir::code("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE"),
             "output transform '" + settings.output_transform + "': K6.a writes sRGB-encoded 8-bit frames only");
    if (settings.samples_3d != 4)
      refuse(ir::code("FRAME_SAMPLES_UNSUPPORTED"), "samples_3d " + std::to_string(settings.samples_3d) + ": the frame pipeline renders 4x");
    slot.resize(slots_of(p, o));
    ts_budget = std::min(d.caps().maxTimestampsPerSubmission, d.caps().maxTimestampsInFlight / uint32_t(slot.size()));
    try {
      dummy_ro = buffer(16, kBufStorage, "frame.dummy");
      view_tables = buffer(detail::kOcio.table_floats * 4, kBufStorage | kBufCopyDst, "frame.view_tables");
      if (detail::kOcio.table_floats) dev.writeBuffer(view_tables, 0, detail::kOcio.table, detail::kOcio.table_floats * 4);
      if (steps > 1) {
        const uint64_t bytes = uint64_t(width) * height * 16;
        run_ow = buffer(bytes, kBufStorage, "frame.run.ow");
        run_s = buffer(bytes, kBufStorage, "frame.run.s");
        frame_out = buffer(bytes, kBufStorage, "frame.out");
      }
      for (Slot& s : slot) {
        TextureDesc td;
        td.format = Format::RGBA8Unorm;
        td.width = width;
        td.height = height;
        td.usage = kTexStorage | kTexSampled | kTexCopySrc;
        td.label = "frame.target";
        if (!(s.target = dev.createTexture(td))) throw std::runtime_error("FrameRenderer: target");
        s.uniforms = buffer(steps * kUniformStride, kBufUniform | kBufCopyDst, "frame.uniforms");
      }
    } catch (...) {
      destroy_all();
      throw;
    }
  }
  ~Impl() {
    frame_slots.drain();
    destroy_all();
  }

  Buffer* buffer(uint64_t size, uint32_t usage, const char* label) {
    Buffer* b = dev.createBuffer({std::max<uint64_t>(size, 16), usage, label});
    if (!b) throw std::runtime_error(std::string("FrameRenderer: buffer ") + label);
    return b;
  }

  void destroy_all() {
    for (Slot& s : slot) {
      for (BindGroup* g : s.groups) dev.destroy(g);
      if (s.target) dev.destroy(s.target);
      if (s.entity) dev.destroy(s.entity);
      if (s.uniforms) dev.destroy(s.uniforms);
    }
    for (Buffer* b : {dummy_ro, view_tables, run_ow, run_s, frame_out, read_rgba, read_entity})
      if (b) dev.destroy(b);
    for (auto& row : composites)
      for (Composite& c : row) {
        if (c.pipeline) dev.destroy(c.pipeline);
        for (BindGroupLayout* l : c.layouts)
          if (l) dev.destroy(l);
        if (c.module) dev.destroy(c.module);
      }
  }

  uint32_t stamp(CommandEncoder& enc, Stamps& st) {
    const uint32_t i = enc.writeTimestamp();
    if (i != ~0u) st.written = std::max(st.written, i + 1);
    return i;
  }
  // Whether the recording writes the frame's pair (FrameOptions::profile): a budget of two at least.
  bool profiled() const { return profile && ts_budget >= 2; }
  // Whether a capture may write one more timestamp: always when the recording writes none of its own,
  // else only while the closes of the brackets still open and the recording's last timestamp fit after it.
  bool capture_room(const Stamps& st) const {
    if (!profiled() && !passes) return true;
    return st.written + 1 + st.open + (profiled() ? 1u : 0u) <= ts_budget;
  }
  // Opens a bracket around the next instance of pass `p` when FrameOptions::passes names it: its index
  // in st.brackets, or kNoBracket. Written only while the pair, the closes of the brackets still open
  // around it and the recording's last timestamp fit the budget; otherwise kept unwritten, to be
  // counted missing.
  size_t open(CommandEncoder& enc, Stamps& st, Pass p) {
    if (!(passes & pass_bit(p))) return kNoBracket;
    Stamps::Bracket b{p};
    if (st.written + 2 + st.open + (profiled() ? 1u : 0u) <= ts_budget) {
      b.before = stamp(enc, st);
      if (b.before != ~0u) ++st.open;
    }
    st.brackets.push_back(b);
    return st.brackets.size() - 1;
  }
  void close(CommandEncoder& enc, Stamps& st, size_t i) {
    if (i == kNoBracket || st.brackets[i].before == ~0u) return;
    --st.open;
    st.brackets[i].after = stamp(enc, st);
  }
  // Tier 1's passes inside a 3D step (tier1::PassTimer), bracketed as FrameOptions::passes asks.
  struct Tier1Timer final : tier1::PassTimer {
    Impl& I;
    Stamps& st;
    size_t open_ = kNoBracket;
    Tier1Timer(Impl& i, Stamps& s) : I(i), st(s) {}
    void begin(CommandEncoder& e, tier1::Phase p) override { open_ = I.open(e, st, pass_of(p)); }
    void end(CommandEncoder& e, tier1::Phase) override {
      I.close(e, st, open_);
      open_ = kNoBracket;
    }
  };

  // The expression pre-pass of the frame's KernelGeometry draws, counted into the frame's evaluations.
  void prepass(CommandEncoder& enc, Slot& s, tier1::Prepared& p, FrameStats& stats) {
    const expr::PrepassStats before = tier1->prepass_stats();
    const size_t b = open(enc, s.stamps, Pass::Prepass);
    tier1->prepass(enc, p);
    close(enc, s.stamps, b);
    const expr::PrepassStats after = tier1->prepass_stats();
    stats.prepass_tape += after.tape_dispatches - before.tape_dispatches;
    stats.prepass_kernel += after.kernel_dispatches - before.kernel_dispatches;
  }

  // The last recording's GPU times into s.stats (FrameOptions::profile, ::passes), once its submission
  // has completed and not failed.
  void read_times(Slot& s) {
    Stamps& st = s.stamps;
    FrameStats& fs = s.stats;
    fs.gpu_time = profile ? GpuTime::Missing : GpuTime::Off;
    fs.gpu_ns = 0;
    fs.passes = {};
    if (!profile && st.brackets.empty()) return;
    // The entries read: up to the last of the recording's own pairs with both ends written (a capture's
    // timestamps are its own, and alone ask for no read).
    uint32_t n = 0;
    auto pair = [&](uint32_t a, uint32_t b) {
      if (a != ~0u && b != ~0u) n = std::max({n, a + 1, b + 1});
    };
    pair(st.first, st.last);
    for (const Stamps::Bracket& b : st.brackets) pair(b.before, b.after);
    std::vector<uint64_t> ns(n, 0);
    if (!ns.empty() && !dev.readTimestamps(s.serial, ns) &&
        std::find(ns.begin(), ns.end(), Device::kTimestampNotYet) != ns.end()) {
      // An entry the device has not checked yet (on Metal, a recording past 2 s): every entry is checked once the
      // device's last submission has completed (rhi.h, readTimestamps). A later submission's failure is its own frame's.
      const SubmitSerial last = dev.lastSubmitted();
      try {
        dev.wait(last);
      } catch (const rhi::SubmissionFailed&) {
        dev.settle(last);  // a failure is known before the failed submission has run out (rhi.h, wait)
      }
      dev.readTimestamps(s.serial, ns);
    }
    auto interval = [&](uint32_t a, uint32_t b, uint64_t& out) {
      if (a >= ns.size() || b >= ns.size()) return false;
      const uint64_t x = ns[a], y = ns[b];
      if (!x || !y || x == Device::kTimestampNotYet || y == Device::kTimestampNotYet || y < x) return false;
      out = y - x;
      return true;
    };
    if (profile && interval(st.first, st.last, fs.gpu_ns)) fs.gpu_time = GpuTime::Measured;
    for (const Stamps::Bracket& b : st.brackets) {
      PassTime& t = fs.passes[size_t(b.pass)];
      uint64_t d = 0;
      if (interval(b.before, b.after, d)) {
        t.ns += d;
        ++t.measured;
      } else {
        ++t.missing;
      }
    }
  }

  StepKind step_kind(uint32_t k, bool entity) const {
    if (steps == 1) return entity ? kOneEntity : kOne;
    if (k + 1 == steps) return kLast;
    return k == 0 && entity ? kRunEntity : kRun;
  }

  Composite& composite_of(bool three_d, StepKind kind) {
    Composite& c = composites[three_d][kind];
    if (c.pipeline) return c;
    const ShaderSource& src = kCompositeSources[three_d][kind]();
    if (!c.module && !(c.module = createShaderModule(dev, src))) throw std::runtime_error("FrameRenderer: the device refused a composite module");
    const uint32_t groups = three_d ? 2 : 1;
    for (uint32_t g = 0; g < groups; ++g)
      if (!c.layouts[g] && !(c.layouts[g] = createBindGroupLayout(dev, src, g))) throw std::runtime_error("FrameRenderer: composite layout");
    ComputePipelineDesc d;
    d.bindGroupLayouts = std::span<BindGroupLayout* const>(c.layouts, groups);
    d.compute = {c.module, three_d ? "csComposite3D" : "csComposite2D"};
    d.label = src.name;
    if (!(c.pipeline = dev.createComputePipeline(d))) throw std::runtime_error("FrameRenderer: composite pipeline");
    return c;
  }

  // The composite of shutter step k into the slot's target (and, at step 0, its entity buffer).
  void composite(CommandEncoder& enc, Slot& s, uint32_t k) {
    const bool three_d = s.stats.tier1;
    const tier0::GpuOutput& y5 = s.y5;
    const StepKind kind = step_kind(k, s.entity_requested);
    Composite& comp = composite_of(three_d, kind);
    // CompositeParams' fields in order: those a variant lacks are not bound (composite_common.slang).
    BindGroupEntry e0[9];
    uint32_t n = 0;
    auto add = [&](BindGroupEntry e) {
      e.binding = n;
      e0[n++] = e;
    };
    add({0, s.uniforms, uint64_t(k) * kUniformStride, sizeof(CompositeUniforms)});
    add({0, y5.overlay ? y5.overlay : dummy_ro, 0, y5.overlay ? uint64_t(y5.steps) * width * height * 16 : 0});
    if (three_d) add({0, view_tables});
    if (kind != kRun && kind != kRunEntity) add({0, nullptr, 0, 0, s.target});
    if (kind == kRun || kind == kRunEntity || kind == kLast) {
      add({0, run_ow});
      add({0, run_s});
      add({0, frame_out});
    }
    const bool entity = kind == kOneEntity || kind == kRunEntity;
    if (entity) {
      add({0, y5.entity ? y5.entity : dummy_ro, 0, y5.entity ? uint64_t(width) * height * 4 : 0});
      add({0, s.entity});
    }
    BindGroup* g0 = dev.createBindGroup({comp.layouts[0], std::span<const BindGroupEntry>(e0, n), "frame.composite"});
    if (!g0) throw std::runtime_error("FrameRenderer: composite bind group");
    s.groups.push_back(g0);
    BindGroup* g1 = nullptr;
    if (three_d) {
      const tier1::Resolved3D& y10 = tier1->y10();
      // BackdropParams' fields in order, the entity texture in an entity variant only (composite_3d.slang).
      const BindGroupEntry e1[5] = {{0, nullptr, 0, 0, y10.ow}, {1, nullptr, 0, 0, y10.s}, {2, nullptr, 0, 0, y10.edge},
                                    {3, y10.store}, {4, nullptr, 0, 0, y10.entity}};
      g1 = dev.createBindGroup({comp.layouts[1], std::span<const BindGroupEntry>(e1, entity ? 5 : 4), "frame.backdrop"});
      if (!g1) throw std::runtime_error("FrameRenderer: backdrop bind group");
      s.groups.push_back(g1);
    }
    BindGroup* both[] = {g0, g1};
    const size_t bracket = open(enc, s.stamps, Pass::Composite);
    ComputePass* c = enc.beginComputePass({std::span<BindGroup* const>(both, three_d ? 2 : 1), "frame.composite"});
    if (!c) throw std::runtime_error("FrameRenderer: the composite pass was refused");
    c->setPipeline(comp.pipeline);
    c->setBindGroup(0, g0);
    if (three_d) c->setBindGroup(1, g1);
    c->dispatch((width + 7) / 8, (height + 7) / 8, 1);
    c->end();
    close(enc, s.stamps, bracket);
  }

  void write_uniforms(Slot& s) {
    std::vector<uint8_t> bytes(steps * kUniformStride, 0);
    const uint32_t ov = s.y5.steps;
    for (uint32_t k = 0; k < steps; ++k) {
      CompositeUniforms u{};
      u.size[0] = width;
      u.size[1] = height;
      u.size[2] = k;
      u.size[3] = steps;
      u.overlay[0] = ov;
      u.overlay[1] = ov == steps ? k : 0;
      u.overlay[2] = ov == steps && k > 0 ? k - 1 : 0;
      u.overlay[3] = (ov == steps && steps > 1 ? kFlagRuns : 0u) | (s.y5.entity ? kFlagOverlayEntity : 0u);
      for (int c = 0; c < 3; ++c) u.background[c] = s.background[size_t(c)];
      u.view[0] = s.view_id;
      std::memcpy(&bytes[k * kUniformStride], &u, sizeof u);
    }
    dev.writeBuffer(s.uniforms, 0, bytes.data(), bytes.size());
  }

  // Records the frame's 3D steps and composites (everything after Tier 0) into `enc`.
  void record_frame(CommandEncoder& enc, uint32_t index, Slot& s) {
    for (BindGroup* g : s.groups) dev.destroy(g);
    s.groups.clear();
    if (s.stats.tier1) tier1->begin(index, *s.prepared);
    Tier1Timer timer(*this, s.stamps);
    for (uint32_t k = 0; k < steps; ++k) {
      if (s.stats.tier1 && k < s.stats.steps_3d) {
        const size_t step = open(enc, s.stamps, Pass::Step3D);
        tier1->record(enc, index, *s.prepared, k, passes ? &timer : nullptr);
        close(enc, s.stamps, step);
      }
      composite(enc, s, k);
      if (s.capture) {
        CaptureEncoder ce(enc, s.stamps.written, [&] { return capture_room(s.stamps); });
        try {
          s.capture(ce, StepCapture{k, s.stats.tier1 ? &tier1->y10() : nullptr, &s.y5});
        } catch (...) {
          ce.end_open();
          std::throw_with_nested(FrameLost("FrameRenderer: the capture of shutter step " + std::to_string(k) + " threw; the frame is lost"));
        }
      }
    }
    if (s.stats.tier1) s.stats.bands = tier1->bands();
  }

  // The frame takes its slot (once the frame that last held it has completed, so Tier 0 may upload
  // into its buffers), is recorded and submitted (FrameRenderer::submit's second half, and replay's).
  // From here any exception, a device failure or a capture that throws, consumes the slot, with the
  // frame's encoder submitted.
  Ticket record_submit(uint32_t index, std::vector<const tier0::StripBuffer*> strip_ptrs,
                       std::shared_ptr<tier1::Prepared> prepared, bool entity, CaptureFn capture,
                       const std::array<float, 3>& background, uint32_t view_id, FrameStats stats,
                       std::chrono::steady_clock::time_point started) {
    Slot& s = slot[index];
    {
      spike::StageTimer acquire(spike::kAcquire);
      if (frame_slots.acquire() != index) throw std::logic_error("FrameRenderer: the slot rotation went out of step");
    }
    next_slot = (index + 1) % uint32_t(slot.size());
    spike::StageTimer recording(spike::kRecord);
    CommandEncoder* enc = dev.beginCommands();
    s.stamps.clear();
    try {
      if (profiled()) s.stamps.first = stamp(*enc, s.stamps);
      if (prepared) prepass(*enc, s, *prepared, stats);
      const size_t tier0_bracket = open(*enc, s.stamps, Pass::Tier0);
      const tier0::GpuOutput y5 = overlay.record(*enc, index, strip_ptrs, entity);
      close(*enc, s.stamps, tier0_bracket);
      for (BindGroup* g : s.groups) dev.destroy(g);
      s.groups.clear();
      if (entity && !s.entity) s.entity = buffer(uint64_t(width) * height * 4, kBufStorage | kBufCopySrc, "frame.entity");
      s.entity_requested = entity;
      s.prepared = std::move(prepared);
      s.capture = std::move(capture);
      s.background = background;
      s.view_id = view_id;
      s.y5 = y5;
      stats.overlay_steps = y5.steps;
      s.stats = stats;
      write_uniforms(s);
      record_frame(*enc, index, s);
    } catch (...) {
      // What was recorded may have written the slot's target: its serial is the slot's last (read's window).
      s.serial = dev.submit(enc);
      frame_slots.release(index, s.serial);
      s.prepared.reset();
      s.capture = nullptr;
      throw;
    }
    if (profiled()) s.stamps.last = stamp(*enc, s.stamps);
    recording.stop();
    {
      spike::StageTimer submitting(spike::kSubmit);
      s.serial = dev.submit(enc);
    }
    s.stats.cpu_submit_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
    frame_slots.release(index, s.serial);
    s.finished = false;
    s.frame = ++frames;
    return {index, s.frame};
  }
};

FrameRenderer::FrameRenderer(Device& device, const ResolvedPreset& preset, FrameOptions options)
    : impl_(std::make_unique<Impl>(device, preset, options)) {}
FrameRenderer::~FrameRenderer() = default;

uint32_t FrameRenderer::slots() const { return uint32_t(impl_->slot.size()); }
uint32_t FrameRenderer::width() const { return impl_->width; }
uint32_t FrameRenderer::height() const { return impl_->height; }

Ticket FrameRenderer::submit(const FrameInput& in) {
  Impl& I = *impl_;
  const auto started = std::chrono::steady_clock::now();
  // Everything that can refuse the frame runs before it takes its slot (the one FrameSlots hands out
  // next) or records anything.
  const uint32_t index = I.next_slot;
  Impl::Slot& s = I.slot[index];
  if (!s.finished) throw std::logic_error("FrameRenderer::submit: the frame on this slot was not finished");
  spike::StageTimer validating(spike::kValidate);
  ir::Diagnostics invalid = ir::validate_snapshot(in.snapshot, I.steps);
  validating.stop();
  if (invalid.has_errors()) throw Refused(std::move(invalid));
  const S::FrameSnapshot& snap = *flatbuffers::GetRoot<S::FrameSnapshot>(in.snapshot.data());

  FrameStats stats;
  stats.steps = I.steps;
  stats.tier1 = tier1::Tier1Pass::has_content(snap);
  uint32_t view_id = 0;
  if (const ViewTransformEntry* v = find_view_transform(I.settings.view_transform)) view_id = v->shader_id;
  tier1::PreparedPtr prepared;
  if (stats.tier1) {
    spike::StageTimer preparing(spike::kTier1Prepare);
    if (I.variant != tier1::kAbufPxCs && I.variant != tier1::kTile)
      refuse(ir::code("FRAME_VARIANT_UNAVAILABLE"), "tier1.transparency resolved to '" + I.variant + "'; this build implements abuf_px_cs and tile");
    if (tier1::Tier1Pass::reads_view_transform(snap) && view_id == 0)
      refuse(ir::code("FRAME_VIEW_TRANSFORM_UNAVAILABLE"),
             "view transform '" + I.settings.view_transform + "' is not in the frame pipeline's table, and the frame has scene-referred content");
    if (!I.tier1) {
      tier1::Limits lim = I.opt.limits;
      const expr::Evaluator ev = I.settings.expr_evaluator == S::ExprEvaluator::Kernel ? expr::Evaluator::Kernel : expr::Evaluator::Tape;
      I.tier1 = std::make_unique<tier1::Tier1Pass>(I.dev, I.width, I.height, uint32_t(I.slot.size()), lim, I.variant, ev);
    }
    prepared = I.tier1->prepare(snap, I.steps, in.resources);
    stats.steps_3d = tier1::Tier1Pass::steps_3d(*prepared);
  }

  const tier0::PathResource paths = [&](const S::Hash256& h) -> std::span<const uint8_t> {
    if (!in.resources) return {};
    ir::Hash k;
    std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
    return in.resources(k);
  };
  try {
    spike::StageTimer listing(spike::kTier0Lists);
    tier0::overlay_lists(snap, int(I.width), int(I.height), paths, tier0::kFlattenTolerance, I.lists);
  } catch (const std::invalid_argument& e) {
    refuse(ir::code("FRAME_OVERLAY_INVALID"), e.what());
  }
  I.strips.resize(I.lists.steps.size());
  tier0::Config cfg;
  cfg.mode = tier0_mode(I.settings.tier0_mode);
  std::vector<const tier0::StripBuffer*> strip_ptrs;
  try {
    spike::StageTimer building(spike::kTier0Strips);
    for (size_t k = 0; k < I.lists.steps.size(); ++k) {
      I.builder.build(I.lists.steps[k], cfg, I.strips[k]);
      strip_ptrs.push_back(&I.strips[k]);
    }
  } catch (const std::invalid_argument& e) {
    refuse(ir::code("FRAME_OVERLAY_INVALID"), e.what());
  } catch (const std::length_error& e) {
    refuse(ir::code("FRAME_OVERLAY_INVALID"), e.what());
  }

  // Every limit is checked before anything is recorded (the pre-pass's jobs in prepare, above), so a
  // refused frame records nothing and leaves the slot, its Y5 included, as the last frame left it.
  try {
    spike::StageTimer checking(spike::kTier0Check);
    I.overlay.check(strip_ptrs, in.entity);
  } catch (const tier0::Y5TooLarge& e) {
    refuse(ir::code("FRAME_OVERLAY_TOO_LARGE"), e.what());
  }

  std::shared_ptr<tier1::Prepared> shared = std::move(prepared);
  const std::array<float, 3> background = tier1::Tier1Pass::background_linear(*snap.view());
  const Ticket t = I.record_submit(index, std::move(strip_ptrs), shared, in.entity, in.capture, background, view_id,
                                   stats, started);
  if (spike::replay()) I.replay_src = {true, shared, I.slot[index].stats, background, view_id};
  return t;
}

// Spike B's replay knock-out: the last submitted frame's recording, again, with no CPU frame work
// (no validation, Tier-1 preparation, overlay lists or strip build): the same strips and Tier-1
// records uploaded into the next slot, the same pre-pass, Tier 0 pass, 3D steps and composites.
Ticket FrameRenderer::replay() {
  Impl& I = *impl_;
  const auto started = std::chrono::steady_clock::now();
  if (!I.replay_src.valid) throw std::logic_error("FrameRenderer::replay: no frame was submitted to replay");
  const uint32_t index = I.next_slot;
  if (!I.slot[index].finished) throw std::logic_error("FrameRenderer::replay: the frame on this slot was not finished");
  std::vector<const tier0::StripBuffer*> strip_ptrs;
  for (const tier0::StripBuffer& b : I.strips) strip_ptrs.push_back(&b);
  FrameStats stats = I.replay_src.stats;
  stats.prepass_tape = stats.prepass_kernel = 0;
  return I.record_submit(index, std::move(strip_ptrs), I.replay_src.prepared, false, nullptr, I.replay_src.background,
                         I.replay_src.view_id, stats, started);
}

FrameOutput FrameRenderer::finish(Ticket t) {
  Impl& I = *impl_;
  if (t.slot >= I.slot.size()) throw std::invalid_argument("FrameRenderer::finish: no such slot");
  Impl::Slot& s = I.slot[t.slot];
  if (s.finished || s.frame != t.frame) throw std::logic_error("FrameRenderer::finish: the ticket was finished already or is stale");
  // The ticket ends here whatever happens: the slot drops the frame's pins and capture.
  auto end = [&] {
    s.finished = true;
    s.prepared.reset();
    s.capture = nullptr;
  };
  // A frame is returned only if no submission on the device failed with a serial after the renderer was made and up
  // to the frame's last one (frame.h, Device failures). Its own submission's failure throws from wait, with the
  // device's error nested; any other in the window, from failedBetween.
  try {
    I.dev.wait(s.serial);
    if (s.stats.tier1) {
      for (;;) {
        tier1::Usage u;
        try {
          u = I.tier1->check(t.slot);
        } catch (const std::runtime_error& e) {  // the device refused the counters' readback (Refused passes)
          frame_failed("frame " + std::to_string(t.frame) + ": " + e.what());
        }
        s.stats.nodes = u.nodes;
        s.stats.unresolved = u.unresolved;
        s.stats.max_layers = u.max_layers;
        if (!u.overflow) break;
        ++s.stats.renders;
        CommandEncoder* enc = I.dev.beginCommands();
        s.stamps.clear();
        try {
          if (I.profiled()) s.stamps.first = I.stamp(*enc, s.stamps);
          I.prepass(*enc, s, *s.prepared, s.stats);  // a new submission records the pre-pass again
          I.record_frame(*enc, t.slot, s);
        } catch (...) {
          // Ends what was recorded, which may have written the slot's target: its serial is the slot's last, so a
          // later frame's window and read's cover its outcome.
          s.serial = I.dev.submit(enc);
          I.dev.settle(s.serial);
          throw;
        }
        if (I.profiled()) s.stamps.last = I.stamp(*enc, s.stamps);
        s.serial = I.dev.submit(enc);
        I.dev.wait(s.serial);
      }
    }
    if (I.dev.failedBetween(I.made, s.serial))
      frame_failed("frame " + std::to_string(t.frame) + ": a submission on the device failed since the renderer was "
                   "made, and the uploads it cached across frames may have ridden it; make a new renderer");
  } catch (const rhi::SubmissionFailed& e) {
    end();
    submission_failed("frame " + std::to_string(t.frame), e);
  } catch (...) {
    end();
    throw;
  }
  end();
  // By the indices the recording's own writes returned: a capture may write timestamps between them.
  I.read_times(s);
  if (I.tier1) s.stats.tier1_bytes = I.tier1->device_bytes();
  FrameOutput o;
  o.target = s.target;
  o.entity = s.entity_requested ? s.entity : nullptr;
  o.width = I.width;
  o.height = I.height;
  o.stats = s.stats;
  o.overlay = s.y5;
  return o;
}

CpuFrame FrameRenderer::read(const FrameOutput& o) {
  Impl& I = *impl_;
  const uint32_t row = (o.width * 4 + 255) / 256 * 256;
  const uint64_t rgba_bytes = uint64_t(row) * o.height, entity_bytes = uint64_t(o.width) * o.height * 4;
  if (!I.read_rgba || I.read_rgba->desc.size < rgba_bytes) {
    if (I.read_rgba) I.dev.destroy(I.read_rgba);
    I.read_rgba = nullptr;
    I.read_rgba = I.buffer(rgba_bytes, kBufReadback | kBufCopyDst, "frame.read.rgba");
  }
  if (o.entity && (!I.read_entity || I.read_entity->desc.size < entity_bytes)) {
    if (I.read_entity) I.dev.destroy(I.read_entity);
    I.read_entity = nullptr;
    I.read_entity = I.buffer(entity_bytes, kBufReadback | kBufCopyDst, "frame.read.entity");
  }
  CommandEncoder* enc = I.dev.beginCommands();
  enc->copyTextureToBuffer(o.target, I.read_rgba, 0, row);
  if (o.entity) enc->copyBufferToBuffer(o.entity, 0, I.read_entity, 0, entity_bytes);
  const SubmitSerial copy = I.dev.submit(enc);
  try {
    I.dev.wait(copy);
  } catch (const rhi::SubmissionFailed& e) {
    submission_failed("FrameRenderer::read's copy", e);
  }
  // The bytes copied are those of the last frame submitted on the output's slot, finished or not (a stale output
  // reads its replacement): the window (finish) closes at that frame's serial; the copy's own outcome is wait's.
  SubmitSerial through = copy;
  for (const Impl::Slot& s : I.slot)
    if (s.target == o.target) through = s.serial;
  if (I.dev.failedBetween(I.made, through))
    frame_failed("FrameRenderer::read: a submission on the device failed since the renderer was made, at or before the "
                 "output's slot's last frame; make a new renderer");
  CpuFrame f;
  f.width = o.width;
  f.height = o.height;
  f.rgba8.resize(size_t(o.width) * o.height * 4);
  const uint8_t* p = static_cast<const uint8_t*>(I.dev.mapRead(I.read_rgba));
  const void* e = o.entity ? I.dev.mapRead(I.read_entity) : nullptr;
  // A refusal by mapRead: a failed earlier write to the read buffer that this copy did not cover whole (rhi.h).
  if (!p || (o.entity && !e))
    frame_failed("FrameRenderer::read: the device refused the read buffer, which a failed submission wrote; make a new "
                 "renderer");
  for (uint32_t y = 0; y < o.height; ++y) std::memcpy(&f.rgba8[size_t(y) * o.width * 4], p + size_t(y) * row, size_t(o.width) * 4);
  if (o.entity) {
    f.entity.resize(size_t(o.width) * o.height);
    std::memcpy(f.entity.data(), e, entity_bytes);
  }
  return f;
}

}  // namespace palladion::render::frame
