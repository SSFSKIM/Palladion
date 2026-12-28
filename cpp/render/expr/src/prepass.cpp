#include "palladion/render/expr/prepass.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>

#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/expr/kernel_bindings.h"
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
std::uint64_t Outputs::seam_offset(std::uint32_t step) const {
  return index_offset(steps) + kWord * std::uint64_t(step) * seam_words;
}
std::uint64_t Outputs::bytes() const { return seam_offset(steps); }

// ------------------------------------------------------------------ kernels

namespace {

struct Kernel {
  bool derivatives = false;  // EmitOptions::derivative_stream
  std::optional<std::uint32_t> nonce;  // EmitOptions::nonce (benchmarks)
  std::mutex m;
  std::condition_variable cv;
  bool created = false;  // emitted, and its module and pipeline made (or rejected)
  std::vector<std::uint8_t> code;  // SPIR-V words or MSL text
  rhi::ShaderModule* module = nullptr;
  rhi::ComputePipeline* pipeline = nullptr;
  std::string error;
};

}  // namespace

namespace {

/// A surface's buffers, grown as needed, and their bind group.
struct BufferSet {
  rhi::Buffer *job = nullptr, *leaves = nullptr, *aux = nullptr, *uv = nullptr, *out = nullptr;
  std::uint64_t job_cap = 0, leaves_cap = 0, aux_cap = 0, uv_cap = 0, out_cap = 0;
  rhi::BindGroup* group = nullptr;

  void destroy(rhi::Device& dev) {
    if (group) dev.destroy(group);
    for (rhi::Buffer* b : {job, leaves, aux, uv, out})
      if (b) dev.destroy(b);
    *this = {};
  }
};

#if defined(__APPLE__)
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
struct AutoreleasePool {
  void* p = objc_autoreleasePoolPush();
  ~AutoreleasePool() { objc_autoreleasePoolPop(p); }
};
#else
struct AutoreleasePool {};
#endif

std::uint64_t next_owner_id() {
  static std::atomic<std::uint64_t> id{0};
  return ++id;
}

}  // namespace

class Surface : public std::enable_shared_from_this<Surface> {
 public:
  std::uint32_t leaf_count = 0;  // Lowered::leaf_count (the lowering itself is not kept)
  bool surface_normal = true;  // params == 2
  bool derivatives = false;    // SurfaceOptions::derivative_stream
  std::uint64_t owner = 0;     // the Prepass that prepared it (Impl::id)
  std::vector<std::uint32_t> aux;  // tape words, or constants' bits
  std::shared_ptr<Kernel> kernel;
  BufferSet buffers;
  bool aux_dirty = true;
  rhi::Device* device = nullptr;

  // The device defers destruction until the work submitted so far (and the open
  // encoder's) has completed; Outputs::hold keeps a surface alive for later consumers.
  ~Surface() {
    if (device) buffers.destroy(*device);
  }
};

struct Prepass::Impl {
  rhi::Device& dev;
  PrepassOptions options;
  rhi::ShaderModule* interp_module = nullptr;
  rhi::ShaderModule* seam_module = nullptr;
  rhi::BindGroupLayout* layout = nullptr;
  rhi::Backend backend;
  std::uint64_t id = next_owner_id();
  rhi::ComputePipeline *interp = nullptr, *fixup = nullptr, *flags = nullptr;
  rhi::ComputePipeline *seam_decide = nullptr, *seam_copy = nullptr;  // expr_seam.slang
  /// By structure, derivative stream and, for benchmarks only, a serial that makes every
  /// prepare a never-seen kernel (0 otherwise).
  std::map<std::tuple<ir::Hash, bool, std::uint32_t>, std::shared_ptr<Kernel>> kernels;
  std::uint32_t bench_serial = 0;
  PrepassStats stats;

  // The compile pool.
  std::mutex qm;
  std::condition_variable qcv;
  std::deque<std::pair<std::shared_ptr<Kernel>, std::shared_ptr<const Lowered>>> queue;
  bool stopping = false;
  bool held = false;  // PrepassOptions::bench.hold_compiles, until release_compiles()
  std::vector<std::thread> workers;

  explicit Impl(rhi::Device& d, const PrepassOptions& o)
      : dev(d), options(o), backend(d.caps().backend), held(o.bench.hold_compiles) {}

  ~Impl() {
    {
      std::lock_guard lock(qm);
      stopping = true;
      queue.clear();  // compiles nobody will use; creations in flight finish and are joined
    }
    qcv.notify_all();
    for (std::thread& t : workers) t.join();
    for (auto& [key, k] : kernels) {
      if (k->pipeline) dev.destroy(k->pipeline);
      if (k->module) dev.destroy(k->module);
    }
    if (seam_copy) dev.destroy(seam_copy);
    if (seam_decide) dev.destroy(seam_decide);
    if (flags) dev.destroy(flags);
    if (fixup) dev.destroy(fixup);
    if (interp) dev.destroy(interp);
    if (layout) dev.destroy(layout);
    if (interp_module) dev.destroy(interp_module);
    if (seam_module) dev.destroy(seam_module);
  }

  void emit(Kernel& k, const Lowered& l) {
    EmitOptions eo;
    eo.metal_fast_math = options.metal_fast_math;
    eo.nonce = k.nonce;
    eo.derivative_stream = k.derivatives;
    if (backend == rhi::Backend::Metal) {  // the backend is copied: caps() is the recording thread's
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
    const rhi::ShaderModuleDesc md{k.code, std::span(&entry, 1), "expr kernel", {}};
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
        qcv.wait(lock, [&] { return stopping || (!queue.empty() && !held); });
        if (stopping) return;
        std::tie(k, l) = queue.front();
        queue.pop_front();
      }
      // Emission and creation both run here: rhi.h lets createShaderModule and
      // createComputePipeline run on any thread, concurrently with recording.
      {
        // The thread is ours: drain what the Metal compiler autoreleases on it per kernel.
        AutoreleasePool pool;
        emit(*k, *l);
        create(*k);
      }
      {
        std::lock_guard lock(k->m);
        k->created = true;
      }
      k->cv.notify_all();
    }
  }

  /// The kernel's pipeline, waiting for its compile if it is still running (a kernel
  /// preset never substitutes the interpreter).
  rhi::ComputePipeline* pipeline(Kernel& k) {
    std::unique_lock lock(k.m);
    if (!k.created) {
      ++stats.compile_waits;
      k.cv.wait(lock, [&] { return k.created; });
    }
    return k.pipeline;
  }

  /// The largest output a job may have: the device's largest storage binding, and word
  /// offsets that fit the job record's 32 bits.
  std::uint64_t output_limit() const {
    return std::min<std::uint64_t>(dev.caps().maxStorageBufferBindingSize, 4 * std::uint64_t(0xFFFFFFFFu));
  }

  /// Grows `b` to `need` bytes (geometrically, within the binding limit); false when the
  /// device refuses the buffer.
  bool grow(rhi::Buffer*& b, std::uint64_t& cap, std::uint64_t need, std::uint32_t usage, const char* label,
            BufferSet& set) {
    need = std::max<std::uint64_t>(need, 16);
    if (b && cap >= need) return true;
    if (b) dev.destroy(b);
    if (set.group) {
      dev.destroy(set.group);
      set.group = nullptr;
    }
    cap = std::max(need, std::min(cap * 2, output_limit()));
    b = dev.createBuffer({cap, usage, label});
    if (!b) cap = 0;
    return b != nullptr;
  }

  /// Why the job would be refused (empty: it would not be), its sizes in `o`. Records nothing;
  /// under Kernel it waits for the surface's kernel, as record would.
  std::string check(const Surface& s, std::uint32_t mode, const Grid& grid, std::span<const float> uv,
                    std::span<const float> leaves, bool surface_normal, Outputs& o) {
    if (s.owner != id) return "the surface was prepared by another pre-pass (its evaluator and kernels are that one's)";
    if (mode == abi::kModePoints && uv.size() % 2 != 0)
      return "the explicit points hold " + std::to_string(uv.size()) + " coordinates, not (u, v) pairs";
    const std::uint64_t samples = mode == abi::kModeGrid ? std::uint64_t(grid.u) * grid.v : uv.size() / 2;
    if (mode == abi::kModeGrid && samples != 0 && !grid_size_ok(grid.u, grid.v, surface_normal))
      return std::string("a ") + (surface_normal ? "surface's grid is at least 2 x 2" : "curve's grid is at least 2 x 1") +
             " samples (abi.h), not " + std::to_string(grid.u) + " x " + std::to_string(grid.v);
    const std::uint32_t lc = s.leaf_count;
    if (lc == 0 ? !leaves.empty() : (leaves.empty() || leaves.size() % lc != 0))
      return "the leaves hold " + std::to_string(leaves.size()) + " values, not leaf_count (" + std::to_string(lc) +
             ") per shutter step";
    const std::uint64_t steps = lc == 0 ? 1 : leaves.size() / lc;
    const std::uint64_t cells =
        mode == abi::kModeGrid && surface_normal && samples != 0 ? std::uint64_t(grid.u - 1) * (grid.v - 1) : 0;
    const std::uint64_t sample_bytes = abi::kSampleBytes + (s.derivatives ? abi::kDerivativeSampleBytes : 0);
    // The seam words: one per workgroup of the decision, over gridV + gridU pairs (abi.h), for a grid surface.
    const std::uint64_t seam_words = cells != 0 ? (std::uint64_t(grid.u) + grid.v + abi::kGroupSize - 1) / abi::kGroupSize : 0;
    const std::uint64_t bytes = steps * (samples * sample_bytes + cells * abi::kCellBytes + seam_words * abi::kSeamBytes);
    const std::uint64_t limit = output_limit();
    const std::string over = samples > abi::kMaxSamplesPerStep
                                 ? "over " + std::to_string(abi::kMaxSamplesPerStep) + " samples per step"
                             : steps > abi::kMaxSteps ? "over " + std::to_string(abi::kMaxSteps) + " steps"
                             : bytes > limit ? "over the largest output binding, " + std::to_string(limit) + " bytes"
                                             : "";
    for (const auto& [name, n] : {std::pair{"leaves", leaves.size()}, std::pair{"tape or constants", s.aux.size()},
                                  std::pair{"explicit points", uv.size()}})
      if (4 * std::uint64_t(n) > limit)
        return "the pre-pass's " + std::string(name) + " are " + std::to_string(4 * std::uint64_t(n)) +
               " bytes, over the largest storage binding, " + std::to_string(limit) + " bytes";
    if (!over.empty())
      return "the pre-pass job of " + std::to_string(samples) + " samples x " + std::to_string(steps) + " steps (" +
             std::to_string(bytes) + " bytes of output) is " + over;
    o.steps = static_cast<std::uint32_t>(steps);
    o.count = static_cast<std::uint32_t>(samples);
    o.cells = static_cast<std::uint32_t>(cells);
    o.seam_words = static_cast<std::uint32_t>(seam_words);
    o.derivatives = s.derivatives;
    // The evaluator last: under Kernel this waits for the kernel; a rejected one is refused.
    if (s.kernel && o.count != 0 && !pipeline(*s.kernel)) return s.kernel->error;
    return {};
  }

  Outputs record(rhi::CommandEncoder& enc, Surface& s, std::uint32_t mode, const Grid& grid,
                 std::span<const float> uv, std::span<const float> leaves, bool surface_normal) {
    Outputs o;
    auto refuse = [&](std::string why) {
      Outputs r;
      r.error = std::move(why);
      return r;
    };
    // Every refusal of the job is check's: add a new limit there. Nothing below refuses but the
    // device itself (a buffer, bind group or pass it does not create).
    if (std::string why = check(s, mode, grid, uv, leaves, surface_normal, o); !why.empty()) return refuse(std::move(why));
    rhi::ComputePipeline* eval = s.kernel && o.count != 0 ? pipeline(*s.kernel) : interp;
    const std::uint32_t lc = s.leaf_count;

    using namespace rhi;
    BufferSet& b = s.buffers;
    if (!grow(b.job, b.job_cap, abi::kJobWords * 4, kBufStorage | kBufCopyDst, "expr job", b) ||
        !grow(b.leaves, b.leaves_cap, leaves.size() * 4, kBufStorage | kBufCopyDst, "expr leaves", b) ||
        !grow(b.aux, b.aux_cap, s.aux.size() * 4, kBufStorage | kBufCopyDst, "expr aux", b) ||
        !grow(b.uv, b.uv_cap, uv.size() * 4, kBufStorage | kBufCopyDst, "expr uv", b) ||
        !grow(b.out, b.out_cap, o.bytes(), kBufStorage | kBufVertex | kBufIndex | kBufCopySrc, "expr out", b))
      return refuse("the device refused a pre-pass buffer (" + std::to_string(o.bytes()) + " bytes of output)");
    if (!b.group) {
      const BindGroupEntry e[abi::kBindingCount] = {{abi::kBindingJob, b.job},
                                                    {abi::kBindingLeaves, b.leaves},
                                                    {abi::kBindingAux, b.aux},
                                                    {abi::kBindingUv, b.uv},
                                                    {abi::kBindingOut, b.out}};
      b.group = dev.createBindGroup({layout, e, "expr group"});
      if (!b.group) return refuse("the device refused the pre-pass's bind group");
      s.aux_dirty = true;
    }
    o.buffer = b.out;
    o.hold = s.shared_from_this();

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
    // A surface's seam word, for each step (abi.h); kNoRegion where nothing is welded.
    const bool seam = o.seam_words != 0 && !options.bench.no_seam;
    job[abi::kJobOutS] = seam ? static_cast<std::uint32_t>(o.seam_offset(0) / kWord) : abi::kNoRegion;
    dev.writeBuffer(b.job, 0, job, sizeof job);
    if (!leaves.empty()) dev.writeBuffer(b.leaves, 0, leaves.data(), leaves.size() * 4);
    if (!uv.empty()) dev.writeBuffer(b.uv, 0, uv.data(), uv.size() * 4);
    if (s.aux_dirty && !s.aux.empty()) dev.writeBuffer(b.aux, 0, s.aux.data(), s.aux.size() * 4);
    s.aux_dirty = false;
    if (o.count == 0) return o;  // nothing to evaluate: no pass, so none declares a write it does not make

    BindGroup* groups[] = {b.group};
    const std::uint32_t gx = (o.count + abi::kGroupSize - 1) / abi::kGroupSize;
    // The seam's dispatches (expr_seam.slang), beside the fix-up and flags passes' own: one thread per pair of end
    // samples, gridV + gridU a step, only where there is a seam word. Each writes no word of the output buffer its
    // pass's main dispatch reads or writes, and reads none it writes (shared reads are safe), so the pass names the
    // buffer race-free (rhi.h ComputePassDesc):
    //  - fix-up pass: exprSeamDecide reads the P words of A and the flag words F of the end columns (rows) and those
    //    beside them, and writes the step's seam words S; exprFixup writes the N words of A (fallback normals and sample 0's) and
    //    the index stream I, and reads F, P (where a normal falls back, the sample's and its neighbours') and the N
    //    words it writes. Neither writes a word the other reads or writes.
    //  - flags pass: exprSeamCopy reads S and the first column's (row's) P words and writes the last column's (row's)
    //    P words; exprFlags reads the flag words F and the N words of A and writes F. Neither writes a word the other
    //    reads or writes.
    Buffer* race_free[] = {b.out};
    const std::uint32_t sx = (grid.u + grid.v + abi::kGroupSize - 1) / abi::kGroupSize;
    std::size_t t = 0;
    const std::tuple<ComputePipeline*, ComputePipeline*, const char*> passes[] = {
        {eval, nullptr, "expr evaluate"}, {fixup, seam ? seam_decide : nullptr, "expr fixup"},
        {flags, seam ? seam_copy : nullptr, "expr flags"}};
    for (const auto& [p, sp, label] : passes) {
      if (options.bench.timestamps) o.timestamps[t++] = enc.writeTimestamp();
      ComputePassDesc pd{groups, label};
      if (sp) pd.raceFreeBuffers = race_free;
      ComputePass* pass = enc.beginComputePass(pd);
      if (!pass) return refuse(std::string("the device refused the pass ") + label);
      pass->setPipeline(p);
      pass->setBindGroup(abi::kGroup, b.group);
      pass->dispatch(gx, o.steps);
      if (sp) {
        pass->setPipeline(sp);  // which unbinds the group (rhi.h): the seam's pipeline has the interpreter's layout
        pass->setBindGroup(abi::kGroup, b.group);
        pass->dispatch(sx, o.steps);
        ++stats.seam_dispatches;
      }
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
void Prepass::release_compiles() {
  {
    std::lock_guard lock(impl_->qm);
    impl_->held = false;
  }
  impl_->qcv.notify_all();
}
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
  impl->flags = device.createComputePipeline({{impl->interp_module, "exprFlags"}, layouts, "expr flags"});
  if (!impl->interp || !impl->fixup || !impl->flags) {
    error = "the expression interpreter's pipelines were rejected";
    return nullptr;
  }
  // The seam's module shares the interpreter's bind-group layout (abi.h): the same ParameterBlock.
  impl->seam_module = rhi::createShaderModule(device, shaders::expr_seam());
  if (impl->seam_module) {
    impl->seam_decide = device.createComputePipeline({{impl->seam_module, "exprSeamDecide"}, layouts, "expr seam decide"});
    impl->seam_copy = device.createComputePipeline({{impl->seam_module, "exprSeamCopy"}, layouts, "expr seam copy"});
  }
  if (!impl->seam_decide || !impl->seam_copy) {
    error = "the expression pre-pass's seam module or pipelines were rejected";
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
  if (l && l->textures) {
    error = "the formula reads a field from point to point, which only the frame's graph gives a surface";
    return nullptr;
  }
  if (!l) return nullptr;
  auto s = std::make_shared<Surface>();
  s->owner = impl_->id;
  s->device = &impl_->dev;
  s->surface_normal = params == 2;
  s->derivatives = options.derivative_stream;
  s->leaf_count = l->leaf_count;
  if (impl_->options.evaluator == Evaluator::Tape) {
    auto t = compile_tape(*l, error);
    if (!t) return nullptr;
    s->aux = std::move(t->words);
    put_samples(s->aux, t->headers(), *l);
  } else {
    s->aux = constant_words(*l);
    put_samples(s->aux, std::uint32_t(l->constants.size()), *l);
    const std::uint32_t fresh = impl_->options.bench.nonce ? ++impl_->bench_serial : 0;
    auto& k = impl_->kernels[{l->structure, s->derivatives, fresh}];
    if (k) {
      ++impl_->stats.kernel_reuses;
    } else {
      k = std::make_shared<Kernel>();
      k->derivatives = s->derivatives;
      if (impl_->options.bench.nonce) k->nonce = *impl_->options.bench.nonce + fresh;
      ++impl_->stats.kernels_compiled;
      {
        std::lock_guard lock(impl_->qm);
        impl_->queue.emplace_back(k, std::make_shared<const Lowered>(std::move(*l)));
      }
      impl_->qcv.notify_one();
    }
    s->kernel = k;
  }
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
  if (s->leaf_count != g.leaf_count()) {
    error = "the KernelGeometry's leaf_count is " + std::to_string(g.leaf_count()) + ", but its kernel has " +
            std::to_string(s->leaf_count) + " Time and Read nodes";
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

namespace {
// A KernelGeometry's grid and leaves.
Grid grid_of(const schema::KernelGeometry& g) {
  Grid grid;
  grid.u = g.u_samples();
  grid.v = g.v_samples();
  if (const schema::Vec4f* d = g.domain()) grid.u0 = d->x(), grid.u1 = d->y(), grid.v0 = d->z(), grid.v1 = d->w();
  return grid;
}
std::span<const float> leaves_of(const schema::KernelGeometry& g) {
  return g.params() ? std::span(g.params()->data(), g.params()->size()) : std::span<const float>();
}
}  // namespace

std::string Prepass::check(const Surface& s, const Grid& grid, std::span<const float> leaves) const {
  Outputs o;
  return impl_->check(s, abi::kModeGrid, grid, {}, leaves, s.surface_normal, o);
}

std::string Prepass::check(const Surface& s, const schema::KernelGeometry& g) const { return check(s, grid_of(g), leaves_of(g)); }

Outputs Prepass::record(rhi::CommandEncoder& enc, Surface& s, const Grid& grid, std::span<const float> leaves) {
  return impl_->record(enc, s, abi::kModeGrid, grid, {}, leaves, s.surface_normal);
}

Outputs Prepass::record(rhi::CommandEncoder& enc, Surface& s, const schema::KernelGeometry& g) {
  return record(enc, s, grid_of(g), leaves_of(g));
}

Outputs Prepass::record_points(rhi::CommandEncoder& enc, Surface& s, std::span<const float> uv,
                               std::span<const float> leaves, bool surface_normal) {
  return impl_->record(enc, s, abi::kModePoints, Grid{}, uv, leaves, surface_normal);
}

}  // namespace palladion::render::expr
