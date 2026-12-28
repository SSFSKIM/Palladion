#include "palladion/render/exprnodes/node.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/expr/rows.h"
#include "palladion/render/rows/form.h"
#include "palladion/render/rows/layout.h"
#include "palladion/render/shapes/form.h"
#include "palladion/shaders/pld_exprnodes_shaders.h"

namespace palladion::render::exprnodes {
namespace {

using namespace graph;
namespace abi = expr::abi;
namespace layout = shaders::push::exprnodes_fused;

static_assert(layout::gPush::size == sizeof(ExprPush));

constexpr const char* kPassNames[] = {"expr.evaluate", "expr.fixup", "expr.flags", "expr.place"};

// Pipelines, in the order Executable::pipelines declares them: the evaluate pass's are last (the interpreter, or the
// package's kernels by structure).
enum Pipe : std::uint32_t { kFixup, kFlags, kFolds, kEvaluate };
constexpr Pipe kPlace = kFolds;  // of a surface that is cut by the picture, which has no folds: what places it

/// What an implementation's functions share.
struct Impl {
  Evaluator evaluator = Evaluator::Tape;
  bool patches = false;  // engine.expr_patches
  bool bends = false;  // engine.bend and engine.forms: the evaluate pass alone, over its input's points
  bool forms = false;  // engine.forms, which bends too: its second input has what the rows of a table say
  Options options;
  const char* kind() const { return forms ? kForms : bends ? kBend : patches ? kPatchesKind : kKind; }
  std::map<ir::Hash, std::uint32_t> kernel_of;  // Kernel: structure -> its index among the evaluate pipelines
};

/// engine.expr_patches: where the samples stand, then as the other kind, the evaluation reading u and v from beside the product.
Fragment plan_patches(const Impl& im) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"input", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"places"}};
  const Coefficients row = im.options.coefficients.value_or(coefficients(im.evaluator));
  for (const Pass k : {Pass::Place, Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
    PassTemplate p;
    p.name = kPassNames[int(k)];
    p.kind = gpu::PassKind::Compute;
    p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), k == Pass::Place ? Write : ReadWrite, gpu::kStageCompute}};
    if (k == Pass::Place || k == Pass::Evaluate) p.uses.push_back({SlotRef::own(1), k == Pass::Place ? Write : Read, gpu::kStageCompute});
    p.cost = cost_of(k, row, k == Pass::Evaluate ? std::max<std::uint32_t>(1, std::uint32_t(im.kernel_of.size())) : 1);
    p.cut = axis_of(k);
    f.passes.push_back(std::move(p));
  }
  return f;
}

Fragment plan(const NodeShape& s, const Impl& im) {
  if (im.patches) return plan_patches(im);
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"input", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const bool textured = !im.bends && s.param("textured")->u;
  if (textured) f.slots.push_back({"textures", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  const Coefficients row = im.options.coefficients.value_or(coefficients(im.evaluator));
  for (int k = 0; k < (im.bends ? 1 : 3); ++k) {
    PassTemplate p;
    p.name = im.forms ? "expr.forms" : im.bends ? "expr.bend" : kPassNames[k];
    p.kind = gpu::PassKind::Compute;
    p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), k ? ReadWrite : Write, gpu::kStageCompute}};
    if (im.bends) p.uses.insert(p.uses.begin() + 1, {SlotRef::input(0), Read, gpu::kStageCompute});
    if (im.forms) p.uses.insert(p.uses.begin() + 2, {SlotRef::input(1), Read, gpu::kStageCompute});
    if (textured && !k) {
      p.uses.push_back({SlotRef::own(1), Read, gpu::kStageCompute}), p.table = 1;
      for (std::size_t e = 0; e < s.inputs[0].size(); ++e) p.uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, gpu::kStageCompute});
    }
    // A chunk of the evaluate pass has a dispatch for each kernel at most, and one of the flags pass another for the folds.
    p.cost = cost_of(Pass(k), row, k ? std::uint32_t(k) : std::max<std::uint32_t>(1, std::uint32_t(im.kernel_of.size())));
    p.cut = axis_of(Pass(k));
    f.passes.push_back(std::move(p));
  }
  return f;
}

const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.expressions)
    throw std::invalid_argument("the frame context holds no expression producer data (exprnodes::FrameData::make)");
  return *ctx.producers.expressions;
}

const FrameData::Prepared* prepared(const void* frame, const Node& node) {
  return frame_data(regions::FrameContext::from(frame)).find(node.params[0].hash);
}

/// Where each surface's own inputs lie in the stream, in words: behind the table the leaves, then what the evaluator reads, then the
/// folds. Of forms, whose leaves the kernel has beside its constants, then for each entry the uses of rows and those leaves, and which
/// row each form is.
struct Places {
  std::uint64_t patches = 0;
  std::uint64_t leaves = 0;
  Auxiliary aux;  // per entry
  std::uint64_t folds() const { return aux.words; }
  std::uint64_t uses = 0, rows = 0, words = 0;
};
Places places(const Impl& im, const FrameData::Prepared& g) {
  const std::uint64_t patches = g.records.size() * (sizeof(Record) / 4), leaves = patches + g.patch_words;
  std::vector<const Surface*> surfaces;
  for (const FrameData::Entry& e : g.entries) surfaces.push_back(e.surface);
  Places p{patches, leaves, {surfaces, im.evaluator == Evaluator::Tape, leaves + g.leaves}};
  p.uses = p.rows = p.words = p.aux.words + g.folds.size();
  if (!im.forms) return p;
  for (const FrameData::Entry& e : g.entries) p.rows += expr::kUseWords * e.formed->uses.size() + e.kernel->params.size();
  p.words = p.rows + (g.entries.empty() ? 0 : g.entries[0].formed->forms->rows.size());
  return p;
}
/// The k-th value of a row that an entry's kernel reads, in what engine.rows gives.
expr::Use use_of(const FrameData::Entry& e, std::size_t k) {
  const eval::RowWork& told = *e.formed->told;
  const rows::Layout l = rows::layout_of(told);
  const auto [value, component] = e.formed->uses[k];
  const std::uint32_t width = told.ask->plan.values[told.ask->plan.wanted[value]].width;
  return {std::uint32_t(l.kept[value] + std::uint64_t(std::min(e.step, l.steps - 1)) * l.rows * width + component), 0, width, l.rows};
}

std::string too_large(const Impl& im, const char* what, std::uint64_t needed, std::uint64_t limit) {
  return std::string(im.kind()) + ": the " + what + " needs " + std::to_string(needed) +
         " bytes as one buffer; the device binds at most " + std::to_string(limit);
}

/// Why a surface cannot be evaluated, or "".
std::string refusal(const Impl& im, const FrameData& fd, const FrameData::Entry& e, std::uint32_t shutter) {
  const std::string who = std::string(im.kind()) + ": ";
  const scene::Kernel& k = *e.kernel;
  if (im.bends) {
  } else if (k.u_samples < 2 || k.v_samples < 2)
    return who + "a surface's grid is at least 2 x 2 samples (abi.h), not " + std::to_string(k.u_samples) + " x " + std::to_string(k.v_samples);
  const std::uint32_t steps = im.bends ? 1 : leaf_steps(k);
  if (steps == 0 || steps > abi::kMaxSteps)
    return who + "its leaves hold " + std::to_string(steps) + " steps, outside 1 to abi.h's " + std::to_string(abi::kMaxSteps) + " steps a dispatch";
  if (steps > 2 && steps != shutter)  // two: a blurred frame described at two moments (scene/moments.h)
    return who + "its leaves hold " + std::to_string(steps) + " steps, neither 1 (collapsed leaves) nor 2 nor the frame's shutter steps (" + std::to_string(shutter) + ")";
  if (!im.bends && !k.patches && std::uint64_t(k.u_samples) * k.v_samples > abi::kMaxSamplesPerStep)
    return who + std::to_string(std::uint64_t(k.u_samples) * k.v_samples) + " samples a step, over abi.h's " + std::to_string(abi::kMaxSamplesPerStep);
  if (!fd.package()) return who + "the frame's expression data holds no opened package";
  if (!e.surface) return who + "the surface of kernel " + k.kernel.hex() + " was not lowered when the package opened";
  if (!e.surface->error.empty()) return e.surface->error;
  if (im.evaluator == Evaluator::Tape && !e.surface->tape_error.empty()) return e.surface->tape_error;
  if (im.evaluator == Evaluator::Kernel && !im.kernel_of.contains(e.surface->structure))
    return who + "the package's kernel evaluator holds no kernel of structure " + e.surface->structure.hex();
  if (bool(e.formed) != im.forms || (im.forms && e.surface->lowered && e.surface->lowered->formed > e.formed->uses.size()))
    return who + "its kernel and the frame differ in what they read of a row";
  if (e.surface->leaf_count != k.leaf_count)
    return who + "leaf_count is " + std::to_string(k.leaf_count) + ", but its kernel has " + std::to_string(e.surface->leaf_count) + " Time and Read nodes";
  if (e.surface->lowered && e.surface->lowered->textures > k.texture_count)
    return who + "its kernel reads " + std::to_string(e.surface->lowered->textures) + " textures of fields, and the frame has " + std::to_string(k.texture_count);
  if (k.params.size() != std::uint64_t(steps) * k.leaf_count)
    return who + "the leaf block holds " + std::to_string(k.params.size()) + " values, not steps (" + std::to_string(steps) + ") x leaf_count (" +
           std::to_string(k.leaf_count) + ")";
  return {};
}

Sizes sizes(const SizeContext& c, const Impl& im) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const FrameData& fd = frame_data(ctx);
    const FrameData::Prepared* g = fd.find(c.nodes.front()->params[0].hash);
    if (!g) {
      s.error = std::string(im.kind()) + ": the frame's expression data holds no surfaces of hash " + c.nodes.front()->params[0].hash.hex();
      return s;
    }
    std::vector<Work> work;
    for (const FrameData::Entry& e : g->entries) {
      s.error = refusal(im, fd, e, std::max<std::uint32_t>(1, ctx.settings.shutter_steps));
      if (!s.error.empty()) return s;
      if (im.patches && e.step) continue;  // counted with its first
      work.push_back({e.layout, im.evaluator == Evaluator::Tape ? e.surface->tape_operations : e.surface->operations, e.side});
    }
    const std::uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    // Word offsets fit the records' 32 bits (prepass.cpp's output_limit).
    const std::uint64_t words_limit = std::min(limit, 4 * std::uint64_t(0xFFFFFFFFu));
    const std::uint64_t input = std::max(4 * places(im, *g).words, 4 * g->places);
    if (g->bytes > words_limit) s.error = too_large(im, "streams", g->bytes, words_limit);
    else if (input > words_limit) s.error = too_large(im, im.evaluator == Evaluator::Tape ? "surfaces, tapes and tables" : "surfaces, constants and tables", input, words_limit);
    if (s.error.empty() && !im.bends && !im.patches && c.nodes.front()->inputs.at(0).size() != g->made.size()) s.error = "engine.expr_surface: the graph and the frame's data differ in what is made for its surfaces";
    if (!s.error.empty()) return s;
    s.counts = counts_of(work);
    s.slots = {input};
    if (im.patches) s.slots.push_back(4 * g->places);
    else if (!im.bends && c.nodes.front()->params[1].u) s.slots.push_back(8 * std::max<std::size_t>(g->textures.size(), 1));
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

std::vector<std::vector<std::uint64_t>> outputs(const SizeContext& c) {
  // What `sizes` refuses is laid out at one record, so that its refusal is the one it names.
  const FrameData::Prepared* g = prepared(c.frame, *c.nodes.front());
  return {{g ? g->bytes : 4}};
}

void cpu(const CpuContext& c, const Impl& im) {
  using Clock = std::chrono::steady_clock;
  regions::ProducerCounts* const counts = regions::CounterScope::current();
  const Clock::time_point start = counts ? Clock::now() : Clock::time_point{};
  const FrameData::Prepared* g = prepared(c.frame, *c.nodes.front());
  if (!g) throw std::logic_error("engine.expr_surface: CPU work on a node that was not sized");
  const Places at = places(im, *g);
  std::byte* const in = c.stream[0].data();
  std::uint64_t leaves = at.leaves;
  for (std::size_t i = 0; i < g->records.size(); ++i) {
    const std::span<const float> own = g->entries[i].leaves;
    Record r = g->records[i];  // `uv` is there already, or read by none
    r.leaves = std::uint32_t(leaves), r.aux = at.aux.at[i];
    if (im.patches) r.patches += std::uint32_t(at.patches);
    if (fold_extent(g->entries[i].layout, g->entries[i].side)) r.folds = std::uint32_t(at.folds() + g->entries[i].folds_at) - r.aux;
    std::memcpy(in + i * sizeof r, &r, sizeof r);
    if (im.forms) continue;
    if (!own.empty()) std::memcpy(in + 4 * leaves, own.data(), 4 * own.size());
    leaves += own.size();
  }
  std::uint64_t words = at.patches;
  for (const auto& p : g->patches) std::memcpy(in + 4 * words, p->words.data(), 4 * p->words.size()), words += p->words.size();
  at.aux.write(in);
  if (!g->folds.empty()) std::memcpy(in + 4 * at.folds(), g->folds.data(), 4 * g->folds.size());
  std::uint64_t uses = at.uses;
  for (std::size_t i = 0; im.forms && i < g->records.size(); ++i) {
    const FrameData::Entry& e = g->entries[i];
    const std::vector<std::uint32_t>& row_of = e.formed->forms->rows;  // the entries of a node are of one mesh
    const std::uint32_t words[] = {row_of.empty() ? abi::kNoRegion : std::uint32_t(at.rows - at.aux.at[i]), std::uint32_t(uses - at.aux.at[i]), 0};
    static_assert(abi::kJobPlacesOf == abi::kJobPlacesRows + 1);
    std::memcpy(in + i * sizeof(Record) + 4 * abi::kJobPlacesRows, words, 8), std::memcpy(in + i * sizeof(Record) + offsetof(Record, leaves), words + 2, 4);
    for (std::size_t k = 0; k < e.formed->uses.size(); ++k, uses += expr::kUseWords) {
      const expr::Use u = use_of(e, k);
      std::memcpy(in + 4 * uses, &u, sizeof u);
    }
    if (const auto& own = e.kernel->params; !own.empty()) std::memcpy(in + 4 * uses, own.data(), 4 * own.size()), uses += own.size();
    if (i == 0 && !row_of.empty()) std::memcpy(in + 4 * at.rows, row_of.data(), 4 * row_of.size());
  }
  if (counts) {  // however the passes are cut, and the bytes written, not the region's size
    counts->expr_prepare_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
    (im.evaluator == Evaluator::Kernel ? counts->kernel_evaluations : counts->tape_evaluations) += g->entries.size();
    counts->expr_stream_bytes += 4 * at.words;
  }
}

void record(RecordContext& c, const Impl& im) {
  const FrameData::Prepared* g = prepared(c.frame, *c.nodes.front());
  if (!g) throw std::logic_error("engine.expr_surface: a record of a node that was not sized");
  const Pass pass = im.patches ? std::array{Pass::Place, Pass::Evaluate, Pass::Fixup, Pass::Flags}[c.template_index] : Pass(c.template_index);
  const int axis = pass == Pass::Evaluate || pass == Pass::Place ? 0 : 1;
  const std::size_t product = im.forms ? 3 : im.bends ? 2 : 1;
  if (c.uses[product].size() != 1) throw std::logic_error(std::string(im.kind()) + ": its product is one slot");
  // The chunk N3's lowering handed this pass (every pass declares a cut axis; uncut, the whole extent).
  const std::uint64_t folds_from = g->units[axis], whole = folds_from + (pass == Pass::Flags ? g->fold_units : 0);
  const std::uint64_t begin = c.chunk.end ? c.chunk.begin : 0, end = c.chunk.end ? c.chunk.end : whole;
  if (whole > UINT32_MAX || end > whole || begin >= end)
    throw std::logic_error("engine.expr_surface: a chunk [" + std::to_string(begin) + ", " + std::to_string(end) +
                           ") outside its pass's extent " + std::to_string(whole));
  const bool textured = pass == Pass::Evaluate && !g->textures.empty();
  std::uint64_t textures = 0;
  gpu::PassEncoder* e = textured ? open_fields(c, g->textures, g->made, textures) : c.open();
  if (!e) return;
  // What the evaluators take `uv` from: the places of a surface that is cut by the picture, the points of a mesh that bends.
  const std::uint64_t in = e->address(c.uses[0][0]), out = e->address(c.uses[product][0]), uv = im.patches && axis == 0 ? e->address(c.uses[2][0]) : im.bends ? e->address(c.uses[1][0]) : in;
  const std::uint64_t rows = im.forms ? e->address(c.uses[2][0]) : in;
  const auto first = [&](std::uint32_t i) { return i < g->records.size() ? g->records[i].first[axis] : folds_from; };
  // The last record that starts at or before a unit.
  const auto holds = [&](std::uint64_t unit) {
    return std::uint32_t(std::ranges::upper_bound(g->records, unit, {}, [&](const Record& r) { return std::uint64_t(r.first[axis]); }) - g->records.begin()) - 1;
  };
  const auto dispatch = [&](gpu::Pipeline* pipe, std::uint64_t at, std::uint64_t last, std::uint32_t from, std::uint32_t count) {
    const std::uint64_t units = last - at;
    const ExprPush q{.job = in, .leaves = rows, .aux = in, .uv = uv, .out = out, .textures = textures, .unit_base = std::uint32_t(at), .unit_end = std::uint32_t(last), .first = from, .count = count};
    const std::uint32_t x = std::uint32_t(std::min<std::uint64_t>(units, kFold)), y = std::uint32_t((units + kFold - 1) / kFold) + im.options.pad_rows;
    if (im.options.observe) im.options.observe(pass, {q, x, y, 1, sizeof q, c.pass, c.chunk});
    e->dispatch(pipe, &q, sizeof q, x, y);
  };
  const std::uint64_t until = std::min(end, folds_from);
  for (std::uint64_t at = begin; at < until;) {
    // From `at` on, the chunk's units that one pipeline evaluates: all of them, or those of the surfaces of one kernel.
    const std::uint32_t from = holds(at);
    std::uint32_t to = holds(until - 1) + 1;
    const std::uint32_t evaluate = im.bends ? 0 : kEvaluate;
    gpu::Pipeline* pipe = c.pipelines[pass == Pass::Fixup ? kFixup : pass == Pass::Flags ? kFlags : pass == Pass::Place ? kPlace : evaluate];
    if (pass == Pass::Evaluate && im.evaluator == Evaluator::Kernel) {
      const std::uint32_t kernel = g->entries[from].surface->kernel;
      to = std::uint32_t(std::ranges::upper_bound(g->entries.begin() + from, g->entries.begin() + to, kernel, {},
                                                  [](const FrameData::Entry& x) { return x.surface->kernel; }) - g->entries.begin());
      pipe = c.pipelines[evaluate + im.kernel_of.at(g->entries[from].surface->structure)];
    }
    const std::uint64_t last = std::min<std::uint64_t>(until, first(to));
    dispatch(pipe, at, last, from, to - from);
    at = last;
  }
  // The folds' units come after every surface's, and are counted from their own first.
  if (end > folds_from) dispatch(c.pipelines[kFolds], std::max(begin, folds_from) - folds_from, end - folds_from, 0, std::uint32_t(g->records.size()));
  e->end();
}

Implementation make(const Impl& im, const char* id, const char* group, const std::vector<std::shared_ptr<const gpu::ShaderModule>>& kernels) {
  const auto fused = im.options.fused ? im.options.fused : shaders::exprnodes_fused();
  Implementation i;
  i.kind = im.kind();
  i.id = im.options.id ? im.options.id : id;
  i.group = group;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = im.bends ? PortForms{shapes::kForm, "", {{shapes::kForm}}} : PortForms{kForm, "", {}};
  if (im.forms) i.forms.inputs.push_back({rows::kForm});
  if (!im.bends && !im.patches) i.forms.inputs.push_back(package::texel_forms());
  i.exec.modules = {fused};
  if (im.patches) {
    const auto patches = shaders::patches();
    i.exec.modules.push_back(patches);
    i.exec.pipelines = {gpu::ComputePipelineDesc{patches, "exprFixupPatches", "expr.fixup_patches"}, gpu::ComputePipelineDesc{patches, "exprFlagsPatches", "expr.flags_patches"},
                        gpu::ComputePipelineDesc{patches, "exprPlacePatches", "expr.place_patches"}};
  } else if (!im.bends) {
    i.exec.pipelines = {gpu::ComputePipelineDesc{fused, "exprFixupFused", "expr.fixup_fused"},
                        gpu::ComputePipelineDesc{fused, "exprFlagsFused", "expr.flags_fused"},
                        gpu::ComputePipelineDesc{fused, "exprFoldsFused", "expr.folds_fused"}};
  }
  if (im.evaluator == Evaluator::Tape)
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{fused, "exprInterpretFused", "expr.interpret_fused"});
  for (const auto& m : kernels) {
    i.exec.modules.push_back(m);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, expr::kKernelEntry, m->id});
  }
  auto shared = std::make_shared<const Impl>(im);
  i.exec.plan = [shared](std::span<const NodeShape> s, const PlanContext&) { return plan(s[0], *shared); };
  i.exec.sizes = [shared](const SizeContext& c) { return sizes(c, *shared); };
  i.exec.outputs = outputs;
  i.exec.cpu = [shared](const CpuContext& c) { cpu(c, *shared); };
  i.exec.record = [shared](RecordContext& c) { record(c, *shared); };
  return i;
}

}  // namespace

gpu::PassEncoder* open_fields(graph::RecordContext& c, std::span<const scene::FrameTexture> all, std::span<const ir::Hash> made, std::uint64_t& address) {
  std::span<const std::uint64_t> held;  // the handles of the samples that the package holds
  const package::FrameData* const shaders = regions::FrameContext::from(c.frame).producers.shaders.get();
  if (!shaders) throw std::logic_error("expressions that read fields, in a frame without them (package::FrameData)");
  if (std::ranges::any_of(all, [](const auto& t) { return t.sample != nullptr; })) {
    held = shaders->residents()->pin(c);
    if (held.size() != shaders->residents()->size()) return nullptr;  // refused
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return nullptr;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return nullptr;  // the recording has stopped
  address = row.address;
  for (std::size_t k = 0; k < all.size(); ++k) {
    const scene::FrameTexture& t = all[k];
    const std::uint64_t handle = t.sample ? held[shaders->place(*t.sample)] : e->handle(c.uses[3 + std::size_t(std::ranges::find(made, t.field->hash) - made.begin())].at(0));
    std::memcpy(row.bytes.data() + 8 * k, &handle, 8);
  }
  return e;
}

void register_tape(Registry& r, const Options& o) {
  ensure_streams_form(r), shapes::ensure_form(r);
  package::ensure_texel_forms(r);
  Impl im;
  im.evaluator = Evaluator::Tape;
  im.options = o;
  std::string error;
  if (!r.add_implementation(make(im, kTapeImplementation, kTapeGroup, {}), &error)) throw std::logic_error(error);
  if (r.kind(kPatchesKind)) {
    im.patches = true;
    if (!r.add_implementation(make(im, kTapeImplementation, kTapeGroup, {}), &error)) throw std::logic_error(error);
    for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      if (!r.prefer(kPatchesKind, c, {kTapeGroup}, &error)) throw std::logic_error(error);
  }
  im.patches = false, im.bends = true;
  if (r.kind(kBend) && !r.add_implementation(make(im, kTapeBend, kTapeGroup, {}), &error)) throw std::logic_error(error);
  im.forms = true;
  if (r.kind(kForms)) rows::ensure_form(r);
  if (r.kind(kForms) && !r.add_implementation(make(im, kTapeForms, kTapeGroup, {}), &error)) throw std::logic_error(error);
}

std::size_t add_kernel_evaluator(Registry& r, std::shared_ptr<const Package> package, const Options& o) {
  if (!package) throw std::logic_error("exprnodes: the kernel evaluator needs its package");
  ensure_streams_form(r), shapes::ensure_form(r);
  package::ensure_texel_forms(r);
  Impl im;
  im.evaluator = Evaluator::Kernel;
  im.options = o;
  const expr::EmitOptions eo = production_emit_options();
  std::size_t all = 0;
  constexpr const char* kIds[] = {kKernelImplementation, kKernelBend, kKernelForms};
  for (int k = 0; k < 3; ++k) {
    im.patches = false, im.bends = k > 0, im.forms = k > 1, im.kernel_of.clear();
    if (!r.kind(im.kind())) break;
    if (im.forms) rows::ensure_form(r);
    std::vector<std::shared_ptr<const gpu::ShaderModule>> modules;
    for (const ir::Hash& structure : package->structures())
      for (const Surface& s : package->surfaces())
        if (s.lowered && s.structure == structure) {
          if (im.bends != (s.lowered->params == 3) || im.forms != (s.lowered->formed > 0)) break;
          im.kernel_of[structure] = std::uint32_t(modules.size());
          modules.push_back(kernel_module(*s.lowered, eo));
          break;
        }
    std::string error;
    if (!r.add_implementation(make(im, kIds[k], kKernelGroup, modules), &error)) throw std::logic_error(error);
    im.patches = !im.bends;
    if (im.patches && r.kind(kPatchesKind) && !r.add_implementation(make(im, kKernelImplementation, kKernelGroup, modules), &error)) throw std::logic_error(error);
    all += modules.size();
  }
  return all;
}

}  // namespace palladion::render::exprnodes
