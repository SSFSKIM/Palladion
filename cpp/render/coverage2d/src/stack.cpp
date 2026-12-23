// The member of engine.overlay2d's group that draws a step of kept layers alone (LayerStack): one pass, which reads the
// layers' cells and writes the overlay (coverage2d_stack.slang). Nothing is binned and the CPU draws nothing.
#include <cstring>

#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d::parts {
namespace {

using namespace graph;
constexpr char kLayerTiles[] = "layer_tiles";  // the frame's tiles by the layers it shows

struct StackPush {
  uint64_t paints = 0, products = 0, pixels = 0, records = 0;
  uint32_t width = 0, height = 0, begin = 0, count = 0, columns = 0, layers = 0, base = 0, with_ids = 0;
  uint64_t ids = 0;
};
using Layout = shaders::push::coverage2d_stack::g;
static_assert(sizeof(StackPush) == Layout::size && offsetof(StackPush, columns) == Layout::offset::columns &&
              offsetof(StackPush, base) == Layout::offset::base && offsetof(StackPush, ids) == Layout::offset::ids);

Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"paints", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = kStackPass;
  p.cut = CutAxis{kTiles, 1, std::nullopt};
  Cost c;  // guesses: about twice what fourteen layers of an illustration took on the L4
  c.fixed = Cost::Fs::fs(8'000'000'000);
  c.unit = Cost::Fs::fs(20'000'000);
  c.counts = {{kLayerTiles, Cost::Fs::fs(5'000'000)}};
  p.cost = c;
  p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
  if (shapes.front().ids) p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
  if (const uint32_t layers = layers_of(shapes.front())) read_layers(f, p, layers);
  f.passes.push_back(std::move(p));
  return f;
}

std::vector<Count> counts(const LayerStack& s, uint32_t width, uint32_t height) {
  const uint64_t tiles = regions::overlay_tiles(width, height);
  return {{kTiles, tiles, 1}, {kLayerTiles, tiles * s.layers, s.layers}};
}

bool fits(const FitContext& c) {
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerStack* s = frame_data(ctx).stack(step_of(c.nodes), ctx);
    if (!s) return c.within("a step the frame does not have", 1, 0);
    if (!s->refusal.empty()) return c.within(s->refusal, 1, 0);
    return c.within(counts(*s, ctx.settings.output_width, ctx.settings.output_height));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerStack* stack = frame_data(ctx).stack(step_of(c.nodes), ctx);
    if (!stack) s.error = "the frame has no overlay step of the node's hash";
    else if (!stack->refusal.empty()) s.error = "coverage2d: " + stack->refusal;
    else if (ctx.settings.output_width != c.width || ctx.settings.output_height != c.height)
      s.error = "coverage2d: the step was not laid out at the node's size";
    if (!s.error.empty()) return s;
    s.slots = {4 * stack->words.size(), layer_table_bytes(c.nodes.front()->inputs.at(0).size())};
    s.counts = counts(*stack, c.width, c.height);
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX, largest = std::max(s.slots[0], regions::overlay_pixel_bytes(c.width, c.height));
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be laid out";
  }
  return s;
}

const LayerStack& laid(const void* frame, std::span<const Node* const> nodes) {
  const LayerStack* s = frame_data(regions::FrameContext::from(frame)).find_stack(step_of(nodes));
  if (!s || !s->refusal.empty()) throw std::logic_error("coverage2d: a step that was not sized");
  return *s;
}

void cpu(const CpuContext& c) {
  const LayerStack& s = laid(c.frame, c.nodes);
  std::memcpy(c.stream[0].data(), s.words.data(), 4 * s.words.size());
  count_stream(4 * s.words.size());
}

void record(RecordContext& c) {
  const LayerStack& s = laid(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  StackPush p;
  p.paints = e->address(c.uses[0][0]);
  p.pixels = e->address(c.uses[1][regions::OverlayPixels]), p.records = e->address(c.uses[1][regions::OverlayTiles]);
  if (c.tmpl.uses.size() > 2 && c.tmpl.uses[2].slot == SlotRef::output(Port::Ids)) p.with_ids = 1, p.ids = e->handle(c.uses[2][0]);
  p.products = write_layer_table(c, *e);
  p.width = c.width, p.height = c.height;
  p.begin = uint32_t(c.chunk.begin), p.count = uint32_t(c.chunk.end - c.chunk.begin);
  const uint32_t rows = (p.count - 1) / 65535 + 1;
  p.columns = (p.count - 1) / rows + 1;
  p.layers = s.layers, p.base = s.base;
  e->dispatch(c.pipelines[s.turned], &p, sizeof p, p.columns, rows);
  e->end();
}

}  // namespace

Implementation stack_member() {
  Implementation i = member(kStack);
  i.classes = {gpu::DeviceClass::VulkanCore};  // as the layers' own nodes
  const auto module = shaders::coverage2d_stack();
  i.exec.modules = {module};
  for (const char* e : {"stack", "stackTurned"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
  i.exec.plan = plan;
  i.exec.fits = fits;
  i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = record;
  return i;
}

}  // namespace palladion::render::coverage2d::parts
