// The identity harness's capture (test-only, D13a): an implementation of engine.composite registered in the harness's
// registry only, which reads the overlay port's element of each logical step and copies its 16-byte records into step k
// of a Readback product (a Fill of zeros for an absent element), and copies the ids of element 0 (the opening step's)
// into a Readback ids product. It computes nothing: what it reads back is the overlay node's bytes.
#pragma once
#include <cstdint>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/registry.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::overlay2d::test {

inline constexpr char kCaptureY5[] = "check.overlay2d.y5.v1";
inline constexpr char kCaptureIds[] = "check.overlay2d.ids.v1";

inline void register_capture(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  Component y5;
  y5.name = "records";
  y5.kind = gpu::SlotKind::Bytes;
  y5.record_bytes = 16;
  y5.memory = gpu::Memory::Readback;
  Component ids = y5;
  ids.name = "ids";
  ids.record_bytes = 4;
  require(r.add_form({kCaptureY5, {y5}, "exact"}, &error));
  require(r.add_form({kCaptureIds, {ids}, "exact"}, &error));
  Implementation i;
  i.kind = "engine.composite";
  i.id = "check.overlay2d.capture";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kCaptureY5, kCaptureIds, {{}, {regions::kOverlay}}};
  i.exec.plan = [](std::span<const NodeShape> shapes, const PlanContext& pc) {
    using enum gpu::Access;
    const NodeShape& n = shapes.front();
    Fragment f;
    const std::uint32_t steps = pc.shutter_steps;
    const auto& overlay = n.inputs[1];
    for (std::uint32_t k = 0; k < steps; ++k) {
      const std::int32_t e = overlay.size() == 1 ? 0 : std::int32_t(k);
      const bool present = !overlay.empty() && overlay[std::size_t(e)].from != InputShape::From::Absent;
      PassTemplate p;
      p.name = "capture.step" + std::to_string(k);
      p.kind = present ? gpu::PassKind::Copy : gpu::PassKind::Fill;
      if (present) p.uses.push_back({SlotRef::input(1, e), Read, gpu::kStageCopy});
      p.uses.push_back({SlotRef::output(Port::Main), Write, gpu::kStageCopy, std::uint16_t(k), std::uint16_t(steps)});
      f.passes.push_back(std::move(p));
    }
    if (n.ids) {
      const bool present = !overlay.empty() && overlay[0].from != InputShape::From::Absent;
      PassTemplate p;
      p.name = "capture.ids";
      p.kind = present ? gpu::PassKind::Copy : gpu::PassKind::Fill;
      if (present) p.uses.push_back({SlotRef::input(1, 0, 0, Port::Ids), Read, gpu::kStageCopy});
      p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCopy});
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  // The main port holds every step's picture, so its bytes are not the record size times the raster: laid out here.
  i.exec.outputs = [](const SizeContext& c) {
    const std::uint64_t plane = std::uint64_t(c.width) * c.height;
    const std::uint32_t steps = std::uint32_t(c.fragment.passes.size()) - (c.fragment.passes.back().name == "capture.ids");
    return std::vector<std::vector<std::uint64_t>>{{plane * 16 * steps}, {plane * 4}};
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    const std::uint64_t plane = std::uint64_t(c.width) * c.height;
    const bool ids = c.tmpl.name == "capture.ids";
    const std::uint64_t offset = ids ? 0 : plane * 16 * c.template_index;
    const std::uint64_t bytes = ids ? plane * 4 : plane * 16;
    if (c.tmpl.kind == gpu::PassKind::Fill) c.list.fill(c.pass, offset, bytes, 0);
    else if (ids) c.list.copy(c.pass, 0, 0, bytes, 0, c.width * 4);
    else c.list.copy(c.pass, 0, offset, bytes);
  };
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

}  // namespace palladion::render::overlay2d::test
