#include "arguments.h"

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shapes/form.h"

namespace palladion::render::rows {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

const Drawings& drawings(const void* frame) {
  const auto& rows = regions::FrameContext::from(frame).producers.rows;
  if (!rows || !rows->drawings) throw std::invalid_argument("no drawings in the frame");
  return *rows->drawings;
}

// Calls name a program in their own scene, not a pipeline index. Even equal programs can have different code in a film.
struct ImplementationData {
  std::shared_ptr<const package::Package> joined;
  std::vector<std::size_t> pipelines;  // by place in the join

  struct Kernel {
    const package::Shader& shader;
    U code;  // by place in this frame's package
    std::size_t pipeline;
  };
  Kernel kernel(const Drawings& f, const Drawing& d) const {
    const auto& call = *d.made->steps.front().call;
    const auto local = f.shaders ? f.shaders->find(call) : -1;
    if (local < 0 || local > UINT32_MAX || call.point != schema::ShaderPoint::DataRow)
      throw std::invalid_argument("no row shader in the frame's package for program " + call.program.hex());
    const auto& shader = f.shaders->shaders()[local];
    const auto index = joined->find(shader);
    if (index < 0 || pipelines[index] == SIZE_MAX)
      throw std::invalid_argument("no pipeline in the registry for row shader " + shader.name);
    return {shader, U(local), pipelines[index]};
  }
};

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& context) {
  const auto& n = shapes.front();
  const U steps = std::max(1u, n.param("steps")->u);
  Fragment f;
  f.slots = {{"arguments", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  // Each template writes one disjoint slice of every requested column. A cut within it divides that slice by call.
  Complement all;
  all.slots = {SlotRef::output()};
  all.disjoint = true;
  for (U step = 0; step < steps; ++step) {
    PassTemplate p;
    p.name = "made_rows." + std::to_string(step);
    p.table = 0;
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    for (std::size_t k = 0; k < n.inputs[0].size(); ++k)
      p.uses.push_back({SlotRef::input(0, std::int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
    p.cost = package::rows_cost(context.device_class);
    p.cut = package::rows_cut();
    f.passes.push_back(std::move(p));
    all.members.push_back(step);
  }
  if (steps > 1) f.complements.push_back(std::move(all));
  return f;
}

// Keep the package's table at the aligned start of the row. Each emitted chunk has its own row, including its inputs.
Bytes inputs_at(const package::Shader& shader) { return (package::rows_table_bytes(shader) + 15) / 16 * 16; }

Sizes sizes(const SizeContext& c, const ImplementationData& impl) {
  Sizes s;
  try {
    const auto& f = drawings(c.frame);
    const auto& n = *c.nodes.front();
    const auto& d = f.find(n.params[0].hash);
    if (n.params[1].u != d.layout.steps || n.inputs[0].size() != d.groups.size())
      throw std::invalid_argument("the graph and frame disagree on shutter steps or pose inputs");
    detail::check(d, c.slot_bytes_limit);
    for (const auto& source : d.sources) {
      if (source.order.is_zero()) continue;
      const auto order = f.orders.find(source.order);
      if (!f.set || order == f.orders.end() || order->second >= f.set->size() ||
          f.set->layout(order->second).bytes < 4 * Bytes(source.layout.vertices))
        throw std::invalid_argument("missing inverse point numbering of mesh " + source.order.hex());
    }
    const auto& shader = impl.kernel(f, d).shader;
    if (!shader.row->run() || d.layout.rows % shader.row->run() != 0)
      throw std::invalid_argument(shader.name + " needs a whole number of runs");
    const auto* outputs = shader.row->outputs();
    if (!outputs || outputs->size() != d.made->columns.size())
      throw std::invalid_argument(shader.name + " has a different number of outputs");
    for (U k = 0; k < outputs->size(); ++k)
      if (outputs->Get(k)->size() != d.made->columns[k].width)
        throw std::invalid_argument(shader.name + " has a different width at output " + std::to_string(k));
    s.counts = package::rows_counts(shader, d.layout.rows);
    s.slots = {inputs_at(shader) + detail::argument_bytes(d)};
  } catch (const std::exception& e) {
    s.error = std::string(kDrawing) + ": " + e.what();
  }
  return s;
}

std::vector<std::vector<Bytes>> outputs(const SizeContext& c) {
  // Layout precedes sizing. Do not let the graph divide an impossible request into many pieces before sizes() refuses it.
  try {
    const Bytes words = drawings(c.frame).find(c.nodes.front()->params[0].hash).layout.words;
    if (words && words <= (c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX) / 4) return {{4 * words}};
  } catch (const std::invalid_argument&) {
    // sizes() reports the missing drawing by name.
  }
  return {{4}};
}

void record(RecordContext& c, const ImplementationData& impl) {
  const auto& frame = drawings(c.frame);
  const auto& d = frame.find(c.nodes.front()->params[0].hash);
  const auto kernel = impl.kernel(frame, d);
  auto* encoder = c.open();
  if (!encoder) return;
  const auto table = c.table(*encoder);
  if (table.bytes.empty()) return;
  std::span<const Bytes> pins;
  if (std::ranges::any_of(d.sources, [](const auto& source) { return !source.order.is_zero(); })) {
    pins = frame.set->pin(c);
    if (pins.empty()) return;  // recording refused
  }
  std::vector<Bytes> groups;
  groups.reserve(d.groups.size());
  for (std::size_t k = 0; k < d.groups.size(); ++k) groups.push_back(c.address(*encoder, SlotRef::input(0, std::int32_t(k))));
  const Bytes out = c.address(*encoder, SlotRef::output());
  const Bytes at = inputs_at(kernel.shader);
  const TableRow inputs{table.bytes.subspan(at), table.address + at};
  const TableRow columns{table.bytes.first(package::rows_table_bytes(kernel.shader)), table.address};
  detail::Arguments args;
  const auto run = args.pack(d, c.template_index, *kernel.shader.row, kernel.code, inputs, out, groups, frame, pins);
  package::record(*encoder, c.pipelines[kernel.pipeline], *frame.shaders, run, columns, U(c.chunk.begin), U(c.chunk.end));
  encoder->end();
}

}  // namespace

void register_drawing_kind(Registry& r) {
  NodeKind k;
  k.id = kDrawing;
  k.stage = Stage::Data;
  k.reuse = Reuse::Shared;
  PortDecl poses;
  poses.name = "poses", poses.structure = Structure::Records, poses.list = true;
  k.inputs = {poses};
  ParamDecl drawing, steps;
  drawing.name = "drawing", drawing.type = ParamType::Hash;
  steps.name = "steps", steps.type = ParamType::U32, steps.shape = true;
  k.params = {drawing, steps};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  ensure_form(r);
  shapes::ensure_form(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("made rows: " + error);
}

void add_drawings(Registry& r, std::shared_ptr<const package::Package> shaders) {
  if (!shaders) return;
  Implementation i;
  auto impl = std::make_shared<ImplementationData>();
  impl->joined = std::move(shaders);
  for (const auto& shader : impl->joined->shaders()) {
    const bool row = shader.point == schema::ShaderPoint::DataRow;
    impl->pipelines.push_back(row ? i.exec.pipelines.size() : SIZE_MAX);
    if (!row) continue;
    i.exec.modules.push_back(shader.module);
    i.exec.pipelines.push_back(package::rows_pipeline(shader));
  }
  if (i.exec.pipelines.empty()) return;
  i.kind = i.id = i.group = kDrawing;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kForm, "", {{shapes::kForm}}};
  i.exec.plan = plan;
  i.exec.outputs = outputs;
  i.exec.sizes = [impl](const SizeContext& c) { return sizes(c, *impl); };
  i.exec.record = [impl](RecordContext& c) { record(c, *impl); };
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("made rows: " + error);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kDrawing, cls, {kDrawing}, &error)) throw std::logic_error("made rows: " + error);
}

}  // namespace palladion::render::rows
