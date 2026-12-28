// engine.crowd.marks (crowd.h): which texels of the copies that an author's shader paints are to be worked out.
// shaders/view3d/crowd_marks.slang has the kernels.
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/crowd_tiles.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

enum Slot : U { Groups };
enum Pass : U { Want, Fit, Write_ };
constexpr U kRoomParam = 4, kScales = 12;  // crowd_marks.slang's
struct Push {
  Bytes head, copies, seen, tiles, blocks, groups;
  U room, most;
};
static_assert(sizeof(Push) == shaders::push::crowd_marks::gPush::size);

SlotRef listed(U component) { return SlotRef::input(0, 0, component); }
}  // namespace

U crowd_texels(const scene::FrameDescription& d, U width, U height) {
  // Four for each pixel: what paints a picture lies a few times over itself. One at least of each copy.
  const Bytes each = 4 * Bytes(width) * height;
  return U(std::min<Bytes>(std::max({each, Bytes(1) << 20, 2 * Bytes(crowd_rows(*d.scene3))}), Bytes(1) << 29));
}

void register_crowd_marks_node(Registry& r) {
  std::string error;
  Implementation i;
  i.kind = i.id = i.group = kCrowdMarks;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kCrowdTilesForm, "", {{kCrowdListForm}}};
  const auto module = shaders::crowd_marks();
  i.exec.modules = {module};
  for (const char* entry : {"marksWant", "marksFit", "marksWrite"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("crowd.") + entry});
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    constexpr U cs = gpu::kStageCompute;
    Fragment f;
    f.slots = {{"groups"}};
    const auto pass = [&](const char* name, std::vector<UseTemplate> uses) {
      PassTemplate p;
      p.name = name, p.uses = std::move(uses);
      p.cost = Cost{Cost::Fs::fs(30'000'000'000ull), {}, {}};  // provisional
      f.passes.push_back(std::move(p));
    };
    const auto head = [](bool indirect) { return UseTemplate{listed(CrowdListHead), Read, cs | (indirect ? gpu::kStageIndirect : 0u)}; };
    const auto out = [](U component, gpu::Access a) { return UseTemplate{SlotRef::output(Port::Main, component), a, cs}; };
    pass("crowd.marks.want", {head(true), {listed(CrowdListCopies), Read, cs}, {listed(CrowdListSeen), Read, cs}, {SlotRef::own(Groups), Write, cs}});
    pass("crowd.marks.fit", {head(false), {SlotRef::own(Groups), ReadWrite, cs}, out(CrowdTilesList, Write)});
    pass("crowd.marks", {head(true), {listed(CrowdListCopies), Read, cs}, {listed(CrowdListSeen), Read, cs}, {SlotRef::own(Groups), Read, cs}, out(CrowdTilesList, ReadWrite), out(CrowdTilesBlocks, Write)});
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {Bytes(4) * (kScales + 1) * std::max<Bytes>((Bytes(Crowd::of_frame(c.frame).head.rows) + 63) / 64, 1)};
    return s;
  };
  i.exec.outputs = [](const SizeContext& c) {
    const Bytes room = c.nodes.front()->params[kRoomParam].u;
    return std::vector<std::vector<Bytes>>{{sizeof(abi::CrowdTiles) + sizeof(abi::CrowdTile) * std::max<Bytes>(Crowd::of_frame(c.frame).marks, 1), 4 * ((room + abi::kTileBlock - 1) / abi::kTileBlock)}};
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto address = [&](SlotRef slot) {
      const auto it = std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot);
      return it == c.tmpl.uses.end() ? Bytes(0) : e->address(c.uses[std::size_t(it - c.tmpl.uses.begin())][0]);
    };
    const Push push{address(listed(CrowdListHead)), address(listed(CrowdListCopies)), address(listed(CrowdListSeen)), address(SlotRef::output(Port::Main, CrowdTilesList)),
                    address(SlotRef::output(Port::Main, CrowdTilesBlocks)), address(SlotRef::own(Groups)), c.nodes.front()->params[kRoomParam].u, Crowd::of_frame(c.frame).marks};
    if (c.template_index == Fit) e->dispatch(c.pipelines[Fit], &push, sizeof push, 1);
    else e->dispatchIndirect(c.pipelines[c.template_index], &push, sizeof push, c.use(listed(CrowdListHead)), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, lit));
    e->end();
  };
  if (!r.add_implementation(std::move(i), &error) || !r.prefer(kCrowdMarks, gpu::DeviceClass::VulkanCore, {kCrowdMarks}, &error)) throw std::logic_error("crowd marks: " + error);
}

}  // namespace palladion::render::view3d
