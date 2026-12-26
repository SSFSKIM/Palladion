// Some tiles of a view, as sky.h's kFreshForm says them: one in so many, wherever they lie. For what the light of the rest is
// not asked for, and what a frame's light then costs.
#pragma once
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::sky::test {

inline constexpr char kSomeTilesKind[] = "check.fresh";
/// Whether tile (x, y) is one of them; of 1 all are. A pattern of no even spacing, so that each has others beside it now and then.
inline bool is_fresh(std::uint32_t x, std::uint32_t y, std::uint32_t each) { return ((x * 2654435761u ^ (y + 7) * 2246822519u) * 3266489917u >> 16) % each == 0; }

inline void register_fresh(graph::Registry& r) {
  using namespace graph;
  using U = std::uint32_t;
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_fresh: " + error); };
  NodeKind k;
  k.id = kSomeTilesKind, k.stage = Stage::Data;
  PortDecl of;
  of.name = "surfaces";
  k.inputs = {of};
  ParamDecl each;
  each.name = "each", each.type = ParamType::U32;
  k.params = {each};
  k.output = as_port(0);
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = kSomeTilesKind, i.id = "pattern", i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kFreshForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "check.fresh", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  static constexpr auto bytes = [](U width, U height) { return 4 * fresh_words(std::uint64_t((width + 7) / 8) * ((height + 7) / 8)); };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{bytes(c.width, c.height)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {bytes(c.width, c.height)};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const U across = (c.width + 7) / 8, down = (c.height + 7) / 8, tiles = across * down;
    std::vector<U> words(fresh_words(tiles));
    U n = 0;
    for (U t = 0; t < tiles; ++t)
      if (is_fresh(t % across, t / across, c.nodes[0]->params[0].u)) words[8 + n++] = t % across | t / across << 16, words[8 + tiles + t / 32] |= 1u << t % 32;
    words[0] = words[3] = n, words[1] = words[2] = words[5] = words[6] = 1, words[4] = (9 * n + 63) / 64;
    std::memcpy(c.stream[0].data(), words.data(), 4 * words.size());
  };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, bytes(c.width, c.height)); };
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kSomeTilesKind, cls, {"pattern"}, &error));
}
/// source::Parts::outputs, with them.
inline std::function<void(graph::Registry&)> with_fresh() {
  return [](graph::Registry& r) { loop::register_output_kinds(r), loop::register_fused_outputs(r), view3d::register_raster_outputs(r), register_fresh(r); };
}

}  // namespace palladion::render::sky::test
