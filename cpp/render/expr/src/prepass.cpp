#include "palladion/render/expr/prepass.h"

#include <algorithm>
#include <bit>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "palladion/render/expr/emit.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/render/expr/tape.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_shaders_expr.h"

namespace palladion::render::expr {

Evaluator evaluator_of(const schema::ResolvedPreset& preset) {
  const schema::PresetSettings* s = preset.settings();
  return s && s->expr_evaluator() == schema::ExprEvaluator::Kernel ? Evaluator::Kernel : Evaluator::Tape;
}

// ------------------------------------------------------------------ outputs

namespace {
constexpr std::uint64_t kWord = 4;
/// abi.h's grid sizes, for a non-empty grid.
bool grid_size_ok(std::uint32_t u, std::uint32_t v, bool surface) { return u >= 2 && (surface ? v >= 2 : v == 1); }
}

std::uint64_t Outputs::draw_offset(std::uint32_t step) const {
  return kWord * (std::uint64_t(step) * count * abi::kStreamFloats);
}
std::uint64_t Outputs::derivative_offset(std::uint32_t step) const {
  return kWord * (std::uint64_t(steps + step) * count * abi::kStreamFloats);
}
std::uint64_t Outputs::flags_offset(std::uint32_t step) const {
  const std::uint64_t regions = derivatives ? 2 : 1;
  return kWord * (regions * steps * count * abi::kStreamFloats + std::uint64_t(step) * count);
}
std::uint64_t Outputs::index_offset(std::uint32_t step) const {
  return flags_offset(steps) + kWord * std::uint64_t(step) * cells * abi::kCellIndices;
}
std::uint64_t Outputs::bytes() const { return index_offset(steps); }

// ------------------------------------------------------------------ kernels

namespace {

/// Creating shader modules and pipelines from worker threads waits for K2.c's RHI
/// contract (rhi.h's "Threads:" rule). Until then workers emit, and the recording
/// thread creates when a surface is first recorded.
constexpr bool kCreateOffRecordingThread = false;

struct Kernel {
  bool derivatives = false;  // EmitOptions::derivative_stream
  std::mutex m;
  std::condition_variable cv;
  bool emitted = false, created = false;
  std::vector<std::uint8_t> code;  // SPIR-V words or MSL text
  rhi::ShaderModule* module = nullptr;
  rhi::ComputePipeline* pipeline = nullptr;
  std::string error;
};

}  // namespace

class Surface {
 public:
  Lowered lowered;
  bool surface_normal = true;  // params == 2
  bool derivatives = false;    // SurfaceOptions::derivative_stream
  std::vector<std::uint32_t> aux;  // tape words, or constants' bits
  std::shared_ptr<Kernel> kernel;
  // Per-surface buffers, grown as needed, and their bind group.
  rhi::Buffer *job = nullptr, *leaves = nullptr, *auxbuf = nullptr, *uv = nullptr, *out = nullptr;
  std::uint64_t job_cap = 0, leaves_cap = 0, aux_cap = 0, uv_cap = 0, out_cap = 0;
  rhi::BindGroup* group = nullptr;
  bool aux_dirty = true;
  rhi::Device* device = nullptr;

  ~Surface() {
    if (!device) return;
    if (group) device->destroy(group);
    for (rhi::Buffer* b : {job, leaves, auxbuf, uv, out})
      if (b) device->destroy(b);
  }
};

struct Prepass::Impl {
  rhi::Device& dev;
  PrepassOptions options;
  rhi::ShaderModule* interp_module = nullptr;
  rhi::BindGroupLayout* layout = nullptr;
  rhi::ComputePipeline *interp = nullptr, *fixup = nullptr;
  std::map<std::pair<ir::Hash, bool>, std::shared_ptr<Kernel>> kernels;  // structure, derivative stream
  PrepassStats stats;

  // The compile pool.
  std::mutex qm;
  std::condition_variable qcv;
  std::deque<std::pair<std::shared_ptr<Kernel>, std::shared_ptr<const Lowered>>> queue;
  bool stopping = false;
  std::vector<std::thread> workers;

  explicit Impl(rhi::Device& d, const PrepassOptions& o) : dev(d), options(o) {}

  ~Impl() {
    {
      std::lock_guard lock(qm);
      stopping = true;
    }
    qcv.notify_all();
    for (std::thread& t : workers) t.join();
    for (auto& [key, k] : kernels) {
      if (k->pipeline) dev.destroy(k->pipeline);
      if (k->module) dev.destroy(k->module);
    }
    if (fixup) dev.destroy(fixup);
    if (interp) dev.destroy(interp);
    if (layout) dev.destroy(layout);
    if (interp_module) dev.destroy(interp_module);
  }

  void emit(Kernel& k, const Lowered& l) {
    EmitOptions eo;
    eo.metal_fast_math = options.metal_fast_math;
    eo.nonce = options.bench.nonce;
    eo.derivative_stream = k.derivatives;
    if (dev.caps().backend == rhi::Backend::Metal) {
      const std::string msl = emit_msl(l, eo);
      k.code.assign(msl.begin(), msl.end());
    } else {
      const std::vector<std::uint32_t> spv = emit_spirv(l, eo);
      k.code.resize(spv.size() * 4);
      std::memcpy(k.code.data(), spv.data(), k.code.size());
    }
  }

  void create(Kernel& k) {
    const rhi::ShaderEntryPoint entry{kKernelEntry, rhi::kStageCompute, {abi::kGroupSize, 1, 1}, kernel_bindings()};
    const rhi::ShaderModuleDesc md{k.code, std::span(&entry, 1), "expr kernel"};
    k.module = dev.createShaderModule(md);
    if (k.module) {
      rhi::BindGroupLayout* layouts[] = {layout};
      k.pipeline = dev.createComputePipeline({{k.module, kKernelEntry}, layouts, "expr kernel"});
    }
    if (!k.pipeline) k.error = "the expression kernel was rejected (the device's error count says why)";
  }

  void worker() {
    for (;;) {
      std::shared_ptr<Kernel> k;
      std::shared_ptr<const Lowered> l;
      {
        std::unique_lock lock(qm);
        qcv.wait(lock, [&] { return stopping || !queue.empty(); });
        if (stopping && queue.empty()) return;
        std::tie(k, l) = queue.front();
        queue.pop_front();
      }
      emit(*k, *l);
      if (kCreateOffRecordingThread) create(*k);
      {
        std::lock_guard lock(k->m);
        k->emitted = true;
        k->created = kCreateOffRecordingThread;
      }
      k->cv.notify_all();
    }
  }

  /// The kernel's pipeline, waiting for its compile if it is still running.
  rhi::ComputePipeline* pipeline(Kernel& k) {
    std::unique_lock lock(k.m);
    if (!k.created) {
      ++stats.compile_waits;
      k.cv.wait(lock, [&] { return k.emitted; });
      if (!k.created) {
        create(k);
        k.created = true;
      }
    }
    return k.pipeline;
  }

  rhi::Buffer* grow(rhi::Buffer* b, std::uint64_t& cap, std::uint64_t need, std::uint32_t usage, const char* label,
                    Surface& s) {
    need = std::max<std::uint64_t>(need, 16);
    if (b && cap >= need) return b;
    if (b) dev.destroy(b);
    if (s.group) {
      dev.destroy(s.group);
      s.group = nullptr;
    }
    cap = std::max(need, cap * 2);
    return dev.createBuffer({cap, usage, label});
  }

  Outputs record(rhi::CommandEncoder& enc, Surface& s, std::uint32_t mode, const Grid& grid,
                 std::span<const float> uv, std::span<const float> leaves, bool surface_normal) {
    Outputs o;
    const std::uint64_t samples = mode == abi::kModeGrid ? std::uint64_t(grid.u) * grid.v : uv.size() / 2;
    if (mode == abi::kModeGrid && samples != 0 && !grid_size_ok(grid.u, grid.v, surface_normal)) {
      o.error = std::string("a ") + (surface_normal ? "surface's grid is at least 2 x 2" : "curve's grid is at least 2 x 1") +
                " samples (abi.h), not " + std::to_string(grid.u) + " x " + std::to_string(grid.v);
      return o;
    }
    const std::uint32_t lc = s.lowered.leaf_count;
    const std::uint64_t steps = lc == 0 ? 1 : std::max<std::uint64_t>(1, leaves.size() / lc);
    const std::uint64_t cells =
        mode == abi::kModeGrid && surface_normal && samples != 0 ? std::uint64_t(grid.u - 1) * (grid.v - 1) : 0;
    const std::uint64_t sample_bytes = abi::kSampleBytes + (s.derivatives ? abi::kDerivativeSampleBytes : 0);
    const std::uint64_t bytes = steps * (samples * sample_bytes + cells * abi::kCellBytes);
    const std::uint64_t limit = dev.caps().maxStorageBufferBindingSize;
    const std::string over = samples > abi::kMaxSamplesPerStep
                                 ? "over " + std::to_string(abi::kMaxSamplesPerStep) + " samples per step"
                             : steps > abi::kMaxSteps ? "over " + std::to_string(abi::kMaxSteps) + " steps"
                             : bytes > limit
                                 ? "over the device's largest storage binding, " + std::to_string(limit) + " bytes"
                                 : "";
    if (!over.empty()) {
      o.error = "the pre-pass job of " + std::to_string(samples) + " samples x " + std::to_string(steps) +
                " steps (" + std::to_string(bytes) + " bytes of output) is " + over;
      return o;
    }
    o.steps = static_cast<std::uint32_t>(steps);
    o.count = static_cast<std::uint32_t>(samples);
    o.cells = static_cast<std::uint32_t>(cells);
    o.derivatives = s.derivatives;

    using namespace rhi;
    s.job = grow(s.job, s.job_cap, abi::kJobWords * 4, kBufStorage | kBufCopyDst, "expr job", s);
    s.leaves = grow(s.leaves, s.leaves_cap, leaves.size() * 4, kBufStorage | kBufCopyDst, "expr leaves", s);
    s.auxbuf = grow(s.auxbuf, s.aux_cap, s.aux.size() * 4, kBufStorage | kBufCopyDst, "expr aux", s);
    s.uv = grow(s.uv, s.uv_cap, uv.size() * 4, kBufStorage | kBufCopyDst, "expr uv", s);
    s.out = grow(s.out, s.out_cap, o.bytes(), kBufStorage | kBufVertex | kBufIndex | kBufCopySrc, "expr out", s);
    o.buffer = s.out;
    if (!s.group) {
      const BindGroupEntry e[abi::kBindingCount] = {{abi::kBindingJob, s.job},
                                                    {abi::kBindingLeaves, s.leaves},
                                                    {abi::kBindingAux, s.auxbuf},
                                                    {abi::kBindingUv, s.uv},
                                                    {abi::kBindingOut, s.out}};
      s.group = dev.createBindGroup({layout, e, "expr group"});
      s.aux_dirty = true;
    }

    std::uint32_t job[abi::kJobWords] = {};
    job[abi::kJobCount] = o.count;
    job[abi::kJobMode] = mode;
    job[abi::kJobGridU] = grid.u;
    job[abi::kJobGridV] = grid.v;
    job[abi::kJobU0] = std::bit_cast<std::uint32_t>(grid.u0);
    job[abi::kJobU1] = std::bit_cast<std::uint32_t>(grid.u1);
    job[abi::kJobV0] = std::bit_cast<std::uint32_t>(grid.v0);
    job[abi::kJobV1] = std::bit_cast<std::uint32_t>(grid.v1);
    job[abi::kJobSurface] = surface_normal ? 1 : 0;
    job[abi::kJobLeafStride] = o.steps > 1 ? lc : 0;
    job[abi::kJobOutA] = static_cast<std::uint32_t>(o.draw_offset(0) / kWord);
    job[abi::kJobOutB] = o.derivatives ? static_cast<std::uint32_t>(o.derivative_offset(0) / kWord) : abi::kNoRegion;
    job[abi::kJobOutF] = static_cast<std::uint32_t>(o.flags_offset(0) / kWord);
    job[abi::kJobOutI] = static_cast<std::uint32_t>(o.index_offset(0) / kWord);
    dev.writeBuffer(s.job, 0, job, sizeof job);
    if (!leaves.empty()) dev.writeBuffer(s.leaves, 0, leaves.data(), leaves.size() * 4);
    if (!uv.empty()) dev.writeBuffer(s.uv, 0, uv.data(), uv.size() * 4);
    if (s.aux_dirty && !s.aux.empty()) dev.writeBuffer(s.auxbuf, 0, s.aux.data(), s.aux.size() * 4);
    s.aux_dirty = false;
    if (o.count == 0) return o;  // nothing to evaluate: no pass, so none declares a write it does not make

    ComputePipeline* eval = s.kernel ? pipeline(*s.kernel) : interp;
    if (!eval) {
      Outputs r;
      r.error = s.kernel->error;
      return r;
    }
    BindGroup* groups[] = {s.group};
    const std::uint32_t gx = (o.count + abi::kGroupSize - 1) / abi::kGroupSize;
    std::size_t t = 0;
    if (options.bench.timestamps) o.timestamps[t++] = enc.writeTimestamp();
    for (ComputePipeline* p : {eval, fixup}) {
      if (p == fixup && options.bench.timestamps) o.timestamps[t++] = enc.writeTimestamp();
      ComputePass* pass = enc.beginComputePass({groups, p == fixup ? "expr fixup" : "expr evaluate"});
      pass->setPipeline(p);
      pass->setBindGroup(abi::kGroup, s.group);
      pass->dispatch(gx, o.steps);
      pass->end();
    }
    if (options.bench.timestamps) o.timestamps[t++] = enc.writeTimestamp();
    ++(s.kernel ? stats.kernel_dispatches : stats.tape_dispatches);
    return o;
  }
};

Prepass::Prepass(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Prepass::~Prepass() = default;
Evaluator Prepass::evaluator() const { return impl_->options.evaluator; }
PrepassStats Prepass::stats() const { return impl_->stats; }

std::unique_ptr<Prepass> Prepass::create(rhi::Device& device, const PrepassOptions& options, std::string& error) {
  auto impl = std::make_unique<Impl>(device, options);
  const rhi::ShaderSource& src = shaders::expr_interp();
  impl->interp_module = rhi::createShaderModule(device, src);
  impl->layout = rhi::createBindGroupLayout(device, src, abi::kGroup);
  if (!impl->interp_module || !impl->layout) {
    error = "the expression interpreter's module or layout was rejected";
    return nullptr;
  }
  rhi::BindGroupLayout* layouts[] = {impl->layout};
  impl->interp = device.createComputePipeline({{impl->interp_module, "exprInterpret"}, layouts, "expr interpreter"});
  impl->fixup = device.createComputePipeline({{impl->interp_module, "exprFixup"}, layouts, "expr fixup"});
  if (!impl->interp || !impl->fixup) {
    error = "the expression interpreter's pipelines were rejected";
    return nullptr;
  }
  if (options.evaluator == Evaluator::Kernel) {
    const unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    for (unsigned i = 0; i < n; ++i) impl->workers.emplace_back([p = impl.get()] { p->worker(); });
  }
  return std::unique_ptr<Prepass>(new Prepass(std::move(impl)));
}

std::shared_ptr<Surface> Prepass::prepare(const eval::Graph& graph, std::span<const std::uint32_t> outputs,
                                          std::uint32_t params, std::string& error, const SurfaceOptions& options) {
  auto l = lower(graph, outputs, params, error);
  if (!l) return nullptr;
  auto s = std::make_shared<Surface>();
  s->device = &impl_->dev;
  s->surface_normal = params == 2;
  s->derivatives = options.derivative_stream;
  if (impl_->options.evaluator == Evaluator::Tape) {
    auto t = compile_tape(*l, error);
    if (!t) return nullptr;
    s->aux = std::move(t->words);
  } else {
    for (float c : l->constants) s->aux.push_back(std::bit_cast<std::uint32_t>(c));
    auto& k = impl_->kernels[{l->structure, s->derivatives}];
    if (k) {
      ++impl_->stats.kernel_reuses;
    } else {
      k = std::make_shared<Kernel>();
      k->derivatives = s->derivatives;
      ++impl_->stats.kernels_compiled;
      {
        std::lock_guard lock(impl_->qm);
        impl_->queue.emplace_back(k, std::make_shared<const Lowered>(*l));
      }
      impl_->qcv.notify_one();
    }
    s->kernel = k;
  }
  s->lowered = std::move(*l);
  return s;
}

std::shared_ptr<Surface> Prepass::prepare(const eval::Graph& kernel, const schema::KernelGeometry& g, std::string& error,
                                          const SurfaceOptions& options) {
  if (!g.outputs() || g.outputs()->size() != 3) {
    error = "a KernelGeometry names three outputs (x, y, z)";
    return nullptr;
  }
  const std::uint32_t outs[3] = {g.outputs()->Get(0), g.outputs()->Get(1), g.outputs()->Get(2)};
  auto s = prepare(kernel, outs, 2, error, options);
  if (!s) return nullptr;
  if (s->lowered.leaf_count != g.leaf_count()) {
    error = "the KernelGeometry's leaf_count is " + std::to_string(g.leaf_count()) + ", but its kernel has " +
            std::to_string(s->lowered.leaf_count) + " Time and RuntimeInput nodes";
    return nullptr;
  }
  if (!grid_size_ok(g.u_samples(), g.v_samples(), true)) {
    error = "a KernelGeometry's grid is at least 2 x 2 samples, not " + std::to_string(g.u_samples()) + " x " +
            std::to_string(g.v_samples());
    return nullptr;
  }
  const std::size_t n = g.params() ? g.params()->size() : 0;
  if (g.leaf_count() == 0 ? n != 0 : n % g.leaf_count() != 0 || n == 0) {
    error = "the KernelGeometry's params hold " + std::to_string(n) + " values, not leaf_count (" +
            std::to_string(g.leaf_count()) + ") per shutter step";
    return nullptr;
  }
  return s;
}

bool Prepass::ready(const Surface& s) const {
  if (!s.kernel) return true;
  std::lock_guard lock(s.kernel->m);
  return s.kernel->created;
}

Outputs Prepass::record(rhi::CommandEncoder& enc, Surface& s, const Grid& grid, std::span<const float> leaves) {
  return impl_->record(enc, s, abi::kModeGrid, grid, {}, leaves, s.surface_normal);
}

Outputs Prepass::record(rhi::CommandEncoder& enc, Surface& s, const schema::KernelGeometry& g) {
  Grid grid;
  grid.u = g.u_samples();
  grid.v = g.v_samples();
  if (const schema::Vec4f* d = g.domain()) grid.u0 = d->x(), grid.u1 = d->y(), grid.v0 = d->z(), grid.v1 = d->w();
  std::span<const float> leaves;
  if (g.params()) leaves = std::span(g.params()->data(), g.params()->size());
  return record(enc, s, grid, leaves);
}

Outputs Prepass::record_points(rhi::CommandEncoder& enc, Surface& s, std::span<const float> uv,
                               std::span<const float> leaves, bool surface_normal) {
  return impl_->record(enc, s, abi::kModePoints, Grid{}, uv, leaves, surface_normal);
}

}  // namespace palladion::render::expr
