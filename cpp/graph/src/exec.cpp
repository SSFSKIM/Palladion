#include "palladion/graph/exec.h"

#include <algorithm>

namespace palladion::graph {

const Value* NodeShape::param(std::string_view name) const {
  for (const auto& [n, v] : shape)
    if (n == name) return &v;
  return nullptr;
}

std::uint64_t PlanContext::tuning_value(std::string_view name, std::uint64_t fallback) const {
  for (const auto& [n, v] : tuning)
    if (n == name) return v;
  return fallback;
}

SlotRef SlotRef::own(std::uint32_t slot) {
  SlotRef r;
  r.space = Space::Own;
  r.index = slot;
  return r;
}

SlotRef SlotRef::input(std::uint32_t port, std::int32_t element, std::uint32_t component, Port product,
                       std::uint32_t link) {
  SlotRef r;
  r.space = Space::Input;
  r.index = port;
  r.element = element;
  r.component = component;
  r.product = product;
  r.link = link;
  return r;
}

SlotRef SlotRef::output(Port port, std::uint32_t component, std::uint32_t link) {
  SlotRef r;
  r.space = Space::Output;
  r.index = std::uint32_t(port);
  r.component = component;
  r.link = link;
  return r;
}

bool FusedForm::runs_on(gpu::DeviceClass c) const {
  return std::find(classes.begin(), classes.end(), c) != classes.end();
}

gpu::PassEncoder* RecordContext::open() const {
  const gpu::PassDecl& p = graph.passes[pass];
  switch (p.kind) {
    case gpu::PassKind::Compute: return list.compute(pass);
    case gpu::PassKind::Native: return list.native(pass);
    case gpu::PassKind::Render: {
      std::vector<gpu::Attachment> atts;
      for (std::uint32_t i = 0; i < p.useCount; ++i) {
        const gpu::UseDecl& u = graph.uses[p.firstUse + i];
        if (!(u.stages & (gpu::kStageColorTarget | gpu::kStageDepthTarget))) continue;
        gpu::Attachment a;
        a.use = i;
        a.load = u.access != gpu::Access::Write;
        a.store = u.access != gpu::Access::Read;
        atts.push_back(a);
      }
      return list.render(pass, atts);
    }
    default: return nullptr;
  }
}

gpu::Pipeline* PipelineCache::compute(const std::shared_ptr<const gpu::ShaderModule>& module, const std::string& entry) {
  for (auto& [k, p] : made_)
    if (k.first == module.get() && k.second == entry) return p.get();
  gpu::ComputePipelineDesc d;
  d.module = module;
  d.entry = entry;
  d.label = module->id + "." + entry;
  auto p = device_->computePipeline(d);
  made_.push_back({{module.get(), entry}, p});
  return p.get();
}

std::uint32_t parts_of(std::uint64_t bytes, std::uint32_t record_bytes, std::uint64_t limit) {
  const std::uint64_t record = record_bytes ? record_bytes : 1;
  bytes = std::max<std::uint64_t>(bytes, record);
  if (!limit || bytes <= limit) return 1;
  const std::uint64_t per = std::max<std::uint64_t>(limit / record, 1) * record;
  return std::uint32_t((bytes + per - 1) / per);
}

}  // namespace palladion::graph
