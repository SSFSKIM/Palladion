#include "palladion/render/exprnodes/node.h"

#include <chrono>
#include <cstddef>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/shaders/pld_exprnodes_shaders.h"

namespace palladion::render::exprnodes {
namespace {

using namespace graph;
namespace abi = expr::abi;
namespace interp_layout = shaders::push::exprnodes_interp;
namespace seam_layout = shaders::push::exprnodes_seam;

static_assert(interp_layout::gExpr::size == sizeof(ExprPush) && seam_layout::gExpr::size == sizeof(ExprPush));
static_assert(interp_layout::gExpr::offset::job == offsetof(ExprPush, job) &&
              interp_layout::gExpr::offset::leaves == offsetof(ExprPush, leaves) &&
              interp_layout::gExpr::offset::aux == offsetof(ExprPush, aux) &&
              interp_layout::gExpr::offset::uv == offsetof(ExprPush, uv) &&
              interp_layout::gExpr::offset::outw == offsetof(ExprPush, out) &&
              interp_layout::gExpr::offset::sampleBase == offsetof(ExprPush, sample_base) &&
              interp_layout::gExpr::offset::stepBase == offsetof(ExprPush, step_base) &&
              interp_layout::gExpr::offset::groupBase == offsetof(ExprPush, group_base));
static_assert(seam_layout::gExpr::offset::outw == offsetof(ExprPush, out) &&
              seam_layout::gExpr::offset::groupBase == offsetof(ExprPush, group_base));

constexpr std::uint64_t kJobBytes = abi::kJobWords * 4;
constexpr const char* kPassNames[] = {"expr.evaluate", "expr.fixup", "expr.flags"};

// Pipelines, in the order Executable::pipelines declares them; the evaluate pass's are last (the interpreter, or the
// package's kernels by structure).
enum Pipe : std::uint32_t { kFixup, kFlags, kDecide, kCopy, kEvaluate };

struct Impl;
const Coefficients& row_of(const Impl& im, const PlanContext& pc, Coefficients& table);

Fragment plan(const PlanContext& pc, const Impl& im) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"input", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"aux", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate eval;
  eval.name = kPassNames[0];
  eval.kind = gpu::PassKind::Compute;
  eval.uses = {{SlotRef::own(0), Read, gpu::kStageCompute},
               {SlotRef::own(1), Read, gpu::kStageCompute},
               {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
  f.passes.push_back(std::move(eval));
  for (int k : {1, 2}) {
    PassTemplate p;
    p.name = kPassNames[k];
    p.kind = gpu::PassKind::Compute;
    p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), ReadWrite, gpu::kStageCompute}};
    f.passes.push_back(std::move(p));
  }
  Coefficients table;
  const Coefficients& row = row_of(im, pc, table);
  for (int k = 0; k < 3; ++k) {
    f.passes[k].cost = cost_of(Pass(k), row);
    f.passes[k].cut = axis_of(Pass(k));
  }
  return f;
}

/// What an implementation's functions share.
struct Impl {
  Evaluator evaluator = Evaluator::Tape;
  Options options;
  std::shared_ptr<const Package> package;  // Kernel: the package it was registered for
  std::map<ir::Hash, std::uint32_t> kernel_of;  // Kernel: structure -> its index among the evaluate pipelines
};

/// The pass costs' row: a test's fixture, else the table's for the class and evaluator.
const Coefficients& row_of(const Impl& im, const PlanContext& pc, Coefficients& table) {
  if (im.options.coefficients) return *im.options.coefficients;
  table = coefficients(pc.device_class, im.evaluator);
  return table;
}

const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.expressions)
    throw std::invalid_argument("the frame context holds no expression producer data (exprnodes::FrameData::make)");
  return *ctx.producers.expressions;
}

/// The node's surface: the Kernel evaluator's own package, else the opened scene's (FrameData::package).
const Surface* surface_of(const Impl& im, const FrameData& fd, const Values& v, std::string& error) {
  const Package* pkg = im.package ? im.package.get() : fd.package();
  if (!pkg) {
    error = "engine.expr_surface: the frame's expression data holds no opened package";
    return nullptr;
  }
  const Surface* s = pkg->find(v.kernel, v.outputs);
  if (!s) {
    error = "engine.expr_surface: the surface of kernel " + v.kernel.hex() + " and outputs " + v.outputs.hex() +
            " was not lowered when the package opened";
    return nullptr;
  }
  if (!s->error.empty()) {
    error = s->error;
    return nullptr;
  }
  if (im.evaluator == Evaluator::Tape && !s->tape_error.empty()) {
    error = s->tape_error;
    return nullptr;
  }
  if (im.evaluator == Evaluator::Kernel && !im.kernel_of.contains(s->structure)) {
    error = "engine.expr_surface: the package's kernel evaluator holds no kernel of structure " + s->structure.hex();
    return nullptr;
  }
  return s;
}

const std::vector<std::uint32_t>& aux_of(const Impl& im, const Surface& s) {
  return im.evaluator == Evaluator::Tape ? s.tape : s.constants;
}

std::string too_large(const char* what, std::uint64_t needed, std::uint64_t limit) {
  return std::string("engine.expr_surface: the ") + what + " needs " + std::to_string(needed) +
         " bytes as one buffer; the device binds at most " + std::to_string(limit);
}

Sizes sizes(const SizeContext& c, const Impl& im) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const FrameData& fd = frame_data(ctx);
    const Values v = values_of(c.nodes.front()->params);
    if (v.u < 2 || v.v < 2) {
      s.error = "engine.expr_surface: a surface's grid is at least 2 x 2 samples (abi.h), not " + std::to_string(v.u) +
                " x " + std::to_string(v.v);
      return s;
    }
    const std::uint32_t shutter = std::max<std::uint32_t>(1, ctx.settings.shutter_steps);
    if (v.leaf_steps == 0 || v.leaf_steps > abi::kMaxSteps) {
      s.error = "engine.expr_surface: leaf_steps is " + std::to_string(v.leaf_steps) + ", outside 1 to abi.h's " +
                std::to_string(abi::kMaxSteps) + " steps a dispatch";
      return s;
    }
    if (v.leaf_steps != 1 && v.leaf_steps != shutter) {
      s.error = "engine.expr_surface: leaf_steps is " + std::to_string(v.leaf_steps) +
                ", neither 1 (collapsed leaves) nor the frame's shutter steps (" + std::to_string(shutter) + ")";
      return s;
    }
    if (std::uint64_t(v.u) * v.v > abi::kMaxSamplesPerStep) {
      s.error = "engine.expr_surface: " + std::to_string(std::uint64_t(v.u) * v.v) + " samples a step, over abi.h's " +
                std::to_string(abi::kMaxSamplesPerStep);
      return s;
    }
    const Surface* surface = surface_of(im, fd, v, s.error);
    if (!surface) return s;
    if (surface->leaf_count != v.leaf_count) {
      s.error = "engine.expr_surface: leaf_count is " + std::to_string(v.leaf_count) + ", but its kernel has " +
                std::to_string(surface->leaf_count) + " Time, RuntimeInput and Read nodes";
      return s;
    }
    const std::vector<float>* leaves = fd.leaves(v.leaves);
    if (!leaves) {
      s.error = "engine.expr_surface: the frame's expression data holds no leaf block of hash " + v.leaves.hex();
      return s;
    }
    if (leaves->size() != std::uint64_t(v.leaf_steps) * v.leaf_count) {
      s.error = "engine.expr_surface: the leaf block holds " + std::to_string(leaves->size()) + " values, not leaf_steps (" +
                std::to_string(v.leaf_steps) + ") x leaf_count (" + std::to_string(v.leaf_count) + ")";
      return s;
    }
    const StreamsLayout l = streams_layout(v.u, v.v, v.leaf_steps);
    const std::uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    // Word offsets fit the job record's 32 bits (prepass.cpp's output_limit).
    const std::uint64_t product_limit = std::min(limit, 4 * std::uint64_t(0xFFFFFFFFu));
    const std::uint64_t input = kJobBytes + 4 * std::uint64_t(leaves->size());
    const std::uint64_t aux = std::max<std::uint64_t>(4, 4 * std::uint64_t(aux_of(im, *surface).size()));
    if (l.bytes() > product_limit) s.error = too_large("streams", l.bytes(), product_limit);
    else if (input > limit) s.error = too_large("job record and leaves", input, limit);
    else if (aux > limit) s.error = too_large(im.evaluator == Evaluator::Tape ? "tape" : "constants", aux, limit);
    if (!s.error.empty()) return s;
    s.counts = counts_of(l, im.evaluator == Evaluator::Tape ? surface->tape_operations : surface->operations);
    s.slots = {input, aux};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  const Values v = values_of(c.nodes.front()->params);
  // A node `sizes` refuses (a grid below 2 x 2, too many samples or steps) is laid out at one record, so that its
  // refusal is the one `sizes` names and not a zero-sized product's.
  const bool valid = v.u >= 2 && v.v >= 2 && std::uint64_t(v.u) * v.v <= abi::kMaxSamplesPerStep && v.leaf_steps >= 1 &&
                     v.leaf_steps <= abi::kMaxSteps;
  return {{valid ? streams_layout(v.u, v.v, v.leaf_steps).bytes() : 4}};
}

void cpu(const CpuContext& c, const Impl& im) {
  const auto t0 = std::chrono::steady_clock::now();
  const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
  const FrameData& fd = frame_data(ctx);
  const Values v = values_of(c.nodes.front()->params);
  std::string error;
  const Surface* surface = surface_of(im, fd, v, error);
  const std::vector<float>* leaves = fd.leaves(v.leaves);
  if (!surface || !leaves) throw std::logic_error("engine.expr_surface: CPU work on a node that was not sized");
  std::span<std::byte> in = c.stream[0], aux = c.stream[1];
  const auto job = job_record(v);
  std::memcpy(in.data(), job.data(), kJobBytes);
  if (!leaves->empty()) std::memcpy(in.data() + kJobBytes, leaves->data(), leaves->size() * 4);
  // Every byte the evaluation reads is named by a parameter: the packed leaves must hash to the node's `leaves`.
  const ir::Hash packed = leaves_hash({reinterpret_cast<const float*>(in.data() + kJobBytes), leaves->size()});
  if (packed != v.leaves)
    throw std::runtime_error("engine.expr_surface: the packed leaf block hashes to " + packed.hex() +
                             ", not the node's `leaves` " + v.leaves.hex());
  const std::vector<std::uint32_t>& words = aux_of(im, *surface);
  if (words.empty()) std::memset(aux.data(), 0, 4);
  else std::memcpy(aux.data(), words.data(), words.size() * 4);
  const std::uint64_t written = kJobBytes + leaves->size() * 4 + std::max<std::size_t>(4, words.size() * 4);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
  fd.count(im.evaluator == Evaluator::Kernel, std::uint64_t(ns), written);
}

void record(RecordContext& c, const Impl& im) {
  const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
  const FrameData& fd = frame_data(ctx);
  const Values v = values_of(c.nodes.front()->params);
  std::string error;
  const Surface* surface = surface_of(im, fd, v, error);
  if (!surface) throw std::logic_error("engine.expr_surface: a record of a node that was not sized: " + error);
  const Pass pass = Pass(c.template_index);
  const std::uint32_t main_use = pass == Pass::Evaluate ? 2 : 1;
  if (c.uses[main_use].size() != 1) throw std::logic_error("engine.expr_surface: its product is one slot");
  const StreamsLayout l = streams_layout(v.u, v.v, v.leaf_steps);
  // The chunk N3's lowering handed this pass (every pass declares a cut axis; uncut, the whole extent).
  const std::uint64_t whole = extent(pass, l);
  const std::uint64_t begin = c.chunk.end ? c.chunk.begin : 0, end = c.chunk.end ? c.chunk.end : whole;
  if (end > whole || begin >= end)
    throw std::logic_error("engine.expr_surface: a chunk [" + std::to_string(begin) + ", " + std::to_string(end) +
                           ") outside its pass's extent " + std::to_string(whole));
  const std::vector<Rect> rs = rects(pass, l, begin, end);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ExprPush p;
  p.job = e->address(c.uses[0][0]);
  p.leaves = p.job + kJobBytes;
  p.uv = p.job;  // grid mode: unread (abi.h)
  p.aux = pass == Pass::Evaluate ? e->address(c.uses[1][0]) : p.job;  // read by the evaluate pass alone
  p.out = e->address(c.uses[main_use][0]);
  gpu::Pipeline* main = nullptr;
  if (pass == Pass::Evaluate)
    main = c.pipelines[kEvaluate + (im.evaluator == Evaluator::Kernel ? im.kernel_of.at(surface->structure) : 0)];
  else
    main = c.pipelines[pass == Pass::Fixup ? kFixup : kFlags];
  gpu::Pipeline* seam = pass == Pass::Fixup ? c.pipelines[kDecide] : pass == Pass::Flags ? c.pipelines[kCopy] : nullptr;
  for (std::uint32_t ri = 0; ri < rs.size(); ++ri) {
    if (im.options.only_rect && *im.options.only_rect != ri) continue;
    const Rect& r = rs[ri];
    ExprPush q = p;
    q.sample_base = r.group * abi::kGroupSize;
    q.step_base = r.step;
    q.group_base = r.group;
    if (im.options.observe) im.options.observe(pass, r, q);
    e->dispatch(r.seam ? seam : main, &q, sizeof q, r.groups, r.steps);
  }
  e->end();
}

Implementation make(const Impl& im, const char* id, const char* group,
                    std::vector<std::shared_ptr<const gpu::ShaderModule>> extra) {
  const auto interp = im.options.interp ? im.options.interp : shaders::exprnodes_interp();
  const auto seam = im.options.seam ? im.options.seam : shaders::exprnodes_seam();
  Implementation i;
  i.kind = kKind;
  i.id = im.options.id ? im.options.id : id;
  i.group = group;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kForm, "", {}};
  i.exec.modules = {interp, seam};
  i.exec.pipelines = {gpu::ComputePipelineDesc{interp, "exprFixup", "expr.fixup"},
                      gpu::ComputePipelineDesc{interp, "exprFlags", "expr.flags"},
                      gpu::ComputePipelineDesc{seam, "exprSeamDecide", "expr.seam_decide"},
                      gpu::ComputePipelineDesc{seam, "exprSeamCopy", "expr.seam_copy"}};
  if (im.evaluator == Evaluator::Tape)
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{interp, "exprInterpret", "expr.interpret"});
  for (const auto& m : extra) {
    i.exec.modules.push_back(m);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, expr::kKernelEntry, m->id});
  }
  auto shared = std::make_shared<const Impl>(im);
  i.exec.plan = [shared](std::span<const NodeShape>, const PlanContext& pc) { return plan(pc, *shared); };
  i.exec.sizes = [shared](const SizeContext& c) { return sizes(c, *shared); };
  i.exec.outputs = outputs;
  i.exec.cpu = [shared](const CpuContext& c) { cpu(c, *shared); };
  i.exec.record = [shared](RecordContext& c) { record(c, *shared); };
  return i;
}

}  // namespace

void register_tape(Registry& r, const Options& o) {
  ensure_streams_form(r);
  Impl im;
  im.evaluator = Evaluator::Tape;
  im.options = o;
  std::string error;
  if (!r.add_implementation(make(im, kTapeImplementation, kTapeGroup, {}), &error)) throw std::logic_error(error);
}

std::size_t add_kernel_evaluator(Registry& r, std::shared_ptr<const Package> package, const Options& o) {
  if (!package) throw std::logic_error("exprnodes: the kernel evaluator needs its package");
  ensure_streams_form(r);
  Impl im;
  im.evaluator = Evaluator::Kernel;
  im.options = o;
  std::vector<std::shared_ptr<const gpu::ShaderModule>> modules;
  const expr::EmitOptions eo = production_emit_options();
  for (const ir::Hash& structure : package->structures())
    for (const Surface& s : package->surfaces())
      if (s.lowered && s.structure == structure) {
        im.kernel_of[structure] = std::uint32_t(modules.size());
        modules.push_back(kernel_module(*s.lowered, eo));
        break;
      }
  im.package = std::move(package);
  std::string error;
  if (!r.add_implementation(make(im, kKernelImplementation, kKernelGroup, modules), &error)) throw std::logic_error(error);
  return modules.size();
}

void prefer(Registry& r, Evaluator e) {
  std::string error;
  for (gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kKind, c, {e == Evaluator::Tape ? kTapeGroup : kKernelGroup}, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::exprnodes
