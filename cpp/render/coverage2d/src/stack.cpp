// The kept layers under and over all else of a step (LayerStack): one pass, which reads the layers' cells and writes the
// overlay (coverage2d_stack.slang). A step of such layers alone is drawn by it and nothing else, as a member of its own; of
// any other step the members' own passes draw the rest, over nothing, and it comes last, in place.
#include <cstring>

#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d::parts {
namespace {

using namespace graph;
constexpr char kStackTiles[] = "stack_tiles", kLayerTiles[] = "layer_tiles";  // the frame's, and by the layers it lays
constexpr uint32_t kStackKernels = 4;

struct StackPush {
  uint64_t paints = 0, products = 0, pixels = 0, records = 0;
  uint32_t width = 0, height = 0, begin = 0, count = 0, columns = 0, layers = 0, under = 0, base = 0;
  uint64_t ids = 0;
  uint32_t with_ids = 0, pad = 0;
};
using Layout = shaders::push::coverage2d_stack::g;
static_assert(offsetof(StackPush, columns) == Layout::offset::columns && offsetof(StackPush, base) == Layout::offset::base &&
              offsetof(StackPush, ids) == Layout::offset::ids && offsetof(StackPush, with_ids) == Layout::offset::with_ids &&
              Layout::size <= sizeof(StackPush));

bool alone(const LayerStack* s) { return s && !s->drawn; }

Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  Fragment f;
  f.cpu = true;
  add_stack(f, shapes.front());
  return f;
}

bool fits(const FitContext& c) {
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerStack* s = frame_data(ctx).stack(step_of(c.nodes));
    if (!alone(s)) return c.within("a step that shows other than kept layers", 1, 0);
    return c.within(stack_counts(s, ctx.settings.output_width, ctx.settings.output_height));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerStack* stack = frame_data(ctx).stack(step_of(c.nodes));
    if (!alone(stack)) s.error = "coverage2d: a step that shows other than kept layers";
    else if (ctx.settings.output_width != c.width || ctx.settings.output_height != c.height)
      s.error = "coverage2d: the step was not laid out at the node's size";
    if (!s.error.empty()) return s;
    stack_sizes(c, s);
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX, largest = std::max(s.slots[0], regions::overlay_pixel_bytes(c.width, c.height));
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be laid out";
  }
  return s;
}

const LayerStack* stack_of(const void* frame, std::span<const Node* const> nodes) {
  return frame_data(regions::FrameContext::from(frame)).stack(step_of(nodes));
}

}  // namespace

std::vector<Count> stack_counts(const LayerStack* s, uint32_t width, uint32_t height) {
  if (!s) return {{kStackTiles, 1, 1}, {kLayerTiles, 0, 0}};  // a pass is there, and dispatches nothing
  const uint64_t tiles = regions::overlay_tiles(width, height);
  return {{kStackTiles, tiles, 1}, {kLayerTiles, tiles * s->paints.size(), s->paints.size()}};
}

void add_stack(Fragment& f, const NodeShape& shape) {
  using enum gpu::Access;
  const uint32_t layers = layers_of(shape);
  if (!layers) return;
  PassTemplate p;
  p.name = kStackPass;
  p.cut = CutAxis{kStackTiles, 1, std::nullopt};
  Cost c;  // guesses: about twice what fourteen layers of an illustration took on the L4
  c.fixed = Cost::Fs::fs(8'000'000'000);
  c.unit = Cost::Fs::fs(20'000'000);
  c.counts = {{kLayerTiles, Cost::Fs::fs(5'000'000)}};
  p.cost = c;
  p.uses = {{SlotRef::own(uint32_t(f.slots.size())), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), f.passes.empty() ? Write : ReadWrite, gpu::kStageCompute}};
  f.slots.push_back({"stack", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  if (shape.ids) p.uses.push_back({SlotRef::output(Port::Ids), f.passes.empty() ? Write : ReadWrite, gpu::kStageCompute});
  read_layers(f, p, layers);
  f.passes.push_back(std::move(p));
}

void stack_sizes(const SizeContext& c, Sizes& s) {
  const size_t layers = c.nodes.front()->inputs.at(0).size();
  if (!layers) return;
  const LayerStack* stack = stack_of(c.frame, c.nodes);
  s.slots.push_back(stack ? 4 * stack->words.size() : 16);
  s.slots.push_back(layer_table_bytes(layers));
  for (Count& n : stack_counts(stack, c.width, c.height)) s.counts.push_back(std::move(n));
}

void write_stack(const CpuContext& c) {
  const LayerStack* s = stack_of(c.frame, c.nodes);
  if (!s) return;
  std::memcpy(c.stream[c.stream.size() - 2].data(), s->words.data(), 4 * s->words.size());  // its table is the last
  count_stream(4 * s->words.size());
}

void stack_kernels(Implementation& i) {
  const auto module = shaders::coverage2d_stack();
  i.exec.modules.push_back(module);
  for (const char* e : {"stack", "stackTurned", "stackDrawn", "stackDrawnTurned"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
}

void record_stack(RecordContext& c) {
  const LayerStack* s = stack_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  if (s) {
    StackPush p;
    p.paints = e->address(c.uses[0][0]);
    p.pixels = e->address(c.uses[1][regions::OverlayPixels]), p.records = e->address(c.uses[1][regions::OverlayTiles]);
    if (c.tmpl.uses[2].slot == SlotRef::output(Port::Ids)) p.with_ids = 1, p.ids = e->handle(c.uses[2][0]);
    p.products = write_layer_table(c, *e);
    p.width = c.width, p.height = c.height;
    p.begin = uint32_t(c.chunk.begin), p.count = uint32_t(c.chunk.end - c.chunk.begin);
    const uint32_t rows = (p.count - 1) / 65535 + 1;
    p.columns = (p.count - 1) / rows + 1;
    p.layers = uint32_t(s->paints.size()), p.under = s->under, p.base = s->base ? p.layers + 1 : 0;
    e->dispatch(c.pipelines[c.pipelines.size() - kStackKernels + 2 * s->drawn + s->turned], &p, sizeof p, p.columns, rows);
  }
  e->end();
}

Implementation stack_member() {
  Implementation i = member(kStack);
  i.classes = {gpu::DeviceClass::VulkanCore};  // as the layers' own nodes
  stack_kernels(i);
  i.exec.plan = plan;
  i.exec.fits = fits;
  i.exec.sizes = sizes;
  i.exec.cpu = write_stack;
  i.exec.record = record_stack;
  return i;
}

}  // namespace palladion::render::coverage2d::parts
