// A step of the frame that is cut (LayerStack): one pass, which reads the kept layers' cells and the overlays of the runs,
// each drawn by a node of its own, and writes the step's overlay (coverage2d_stack.slang). A member of its own, which
// takes those steps and no other.
#include <algorithm>
#include <cstring>

#include "node_parts.h"
#include "trial_store.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"
#include "palladion/shaders/pld_coverage2d_trial_shaders.h"

namespace palladion::render::coverage2d::parts {
namespace {

using namespace graph;
constexpr uint64_t kAppleGuess = 8;  // times the L4's: no pass of these has been timed on a Mac
constexpr char kStackTiles[] = "stack_tiles", kLayerTiles[] = "layer_tiles";  // the frame's, and by what is laid there

struct StackPush {
  uint64_t paints = 0, products = 0, pixels = 0, records = 0;
  uint32_t width = 0, height = 0, begin = 0, count = 0, columns = 0, layers = 0, runs = 0, base = 0, pieces = 0, count_of = 0;
};
using Layout = shaders::push::coverage2d_stack::g;
static_assert(offsetof(StackPush, columns) == Layout::offset::columns && offsetof(StackPush, base) == Layout::offset::base &&
              offsetof(StackPush, pieces) == Layout::offset::pieces && offsetof(StackPush, count_of) == Layout::offset::count_of && Layout::size == sizeof(StackPush));

uint32_t runs_of(const NodeShape& s) { return s.inputs.size() < 2 ? 0 : uint32_t(s.inputs[1].size()); }

const FrameLayers::Step* step_in(const void* frame, std::span<const Node* const> nodes) {
  return frame_data(regions::FrameContext::from(frame)).cut(step_of(nodes));
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"stack", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = kStackPass;
  p.cut = CutAxis{kStackTiles, 1, std::nullopt};
  const uint64_t scale = pc.device_class == gpu::DeviceClass::AppleTile ? kAppleGuess : 1;
  Cost c;  // guesses: about twice what fourteen layers of an illustration took on the L4
  c.fixed = Cost::Fs::fs(8'000'000'000 * scale);
  c.unit = Cost::Fs::fs(20'000'000 * scale);
  c.counts = {{kLayerTiles, Cost::Fs::fs(5'000'000 * scale)}};
  p.cost = c;
  p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
  read_products(f, p, runs_of(shapes.front()), layers_of(shapes.front()));
  f.passes.push_back(std::move(p));
  return f;
}

std::vector<Count> counts(const FrameLayers::Step& s, uint32_t width, uint32_t height) {
  const uint64_t tiles = regions::overlay_tiles(width, height), each = s.stack->paints.size() + s.runs;
  return {{kStackTiles, tiles, 1}, {kLayerTiles, tiles * each, each}};
}

bool fits(const FitContext& c) {
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const FrameLayers::Step* s = frame_data(ctx).cut(step_of(c.nodes));
    if (!s) return c.within("a step that is drawn as it is", 1, 0);
    return c.within(counts(*s, ctx.settings.output_width, ctx.settings.output_height));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const FrameLayers::Step* step = frame_data(ctx).cut(step_of(c.nodes));
    const auto& in = c.nodes.front()->inputs;
    if (!step) s.error = "coverage2d: a step that is drawn as it is";
    else if (ctx.settings.output_width != c.width || ctx.settings.output_height != c.height)
      s.error = "coverage2d: the step was not laid out at the node's size";
    else if (in.at(0).size() != (step->laid.made.empty() ? step->laid.names.size() : step->laid.makers.size()) || in.at(1).size() != step->runs)
      s.error = "coverage2d: the node reads other than its step's layers and runs";
    if (!s.error.empty()) return s;
    s.slots = {4 * step->stack->words.size(), product_table_bytes(step->runs, step->laid.names.size())};
    s.counts = counts(*step, c.width, c.height);
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX, largest = std::max(s.slots[0], regions::overlay_pixel_bytes(c.width, c.height));
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be laid out";
  }
  return s;
}

void cpu(const CpuContext& c) {
  const auto& words = step_in(c.frame, c.nodes)->stack->words;
  std::memcpy(c.stream[0].data(), words.data(), 4 * words.size());
  count_stream(4 * words.size());
}

void record(RecordContext& c) {
  const FrameLayers::Step& step = *step_in(c.frame, c.nodes);
  const LayerStack& s = *step.stack;
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  StackPush p;
  p.paints = e->address(c.uses[0][0]);
  p.pixels = e->address(c.uses[1][regions::OverlayPixels]), p.records = e->address(c.uses[1][regions::OverlayTiles]);
  p.products = write_products(c, *e, &step.laid);
  p.width = c.width, p.height = c.height;
  p.begin = uint32_t(c.chunk.begin), p.count = uint32_t(c.chunk.end - c.chunk.begin);
  const uint32_t rows = (p.count - 1) / 65535 + 1;
  p.columns = (p.count - 1) / rows + 1;
  p.layers = uint32_t(s.paints.size()), p.runs = step.runs, p.count_of = uint32_t(s.pieces.size()), p.pieces = uint32_t(s.words.size()) - 4 * p.count_of, p.base = s.base ? p.layers + 1 : 0;
  e->dispatch(c.pipelines[2 * (s.groups ? 2 : step.runs != 0) + s.turned], &p, sizeof p, p.columns, rows);
  e->end();
}

}  // namespace

Implementation stack_member() {
  Implementation i = member(kStack);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  const auto module = trial_store() == TrialStore::Small  ? trial::coverage2d_stack_small()
                      : trial_store() == TrialStore::None ? trial::coverage2d_stack_none()
                                                          : shaders::coverage2d_stack();
  i.exec.modules = {module};
  for (const char* e : {"stack", "stackTurned", "stackRuns", "stackRunsTurned", "stackGroups", "stackGroupsTurned"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
  i.exec.plan = plan;
  i.exec.fits = fits;
  i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = record;
  return i;
}

}  // namespace palladion::render::coverage2d::parts
