// engine.hidden: shaders/view3d/hidden.slang.
#include <algorithm>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_clear_shaders.h"

namespace palladion::render::clear {
namespace {
using namespace graph;
using enum gpu::Access;

struct Push {
  A rest, k, s, more, bits;
  U width, height, first, pad;
};
static_assert(sizeof(Push) == shaders::push::hidden::g::size);
constexpr U kParts[] = {view3d::SurfacesRest, view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore};

void record(RecordContext& c) {
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto at = [&](U use) { return c.uses[use].at(0); };
  const Push p{e->address(at(0)), e->handle(at(1)), e->handle(at(2)), e->handle(at(3)), e->address(at(4)), c.width, c.height, c.template_index == 0, 0};
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 31) / 32, (c.height + 7) / 8);
  e->end();
}

}  // namespace

void register_hidden(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_hidden: " + error); };
  view3d::ensure_surface_forms(r);
  require(r.add_form({.id = view3d::kHiddenForm, .components = {{.name = "bits", .kind = gpu::SlotKind::Bytes, .record_bytes = 4}}, .rounding = ""}, &error));
  PortDecl by;
  by.name = "by", by.list = true;
  NodeKind k;
  k.id = view3d::kHidden, k.stage = Stage::Data, k.inputs = {by}, k.output = as_port(0), k.reuse = Reuse::Frame;
  require(r.add_kind(k, &error));
  Implementation i;
  i.kind = k.id, i.id = "hidden";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {view3d::kHiddenForm, "", {{view3d::kSurfacesForm}}};
  auto& x = i.exec;
  x.modules = {shaders::hidden()};
  x.pipelines = {gpu::ComputePipelineDesc{x.modules[0], "csHide", "hidden"}};
  x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) {
    Fragment f;
    for (U e = 0; e < nodes.front().inputs[0].size(); ++e) {
      PassTemplate p{"hidden", gpu::PassKind::Compute};
      for (const U part : kParts) p.uses.push_back({SlotRef::input(0, std::int32_t(e), part), Read, gpu::kStageCompute});
      p.uses.push_back({SlotRef::output(), e ? ReadWrite : Write, gpu::kStageCompute});
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{4 * A((c.width + 31) / 32) * c.height}}; };
  x.record = record;
  require(r.add_implementation(std::move(i), &error));
}

}  // namespace palladion::render::clear
