// engine.crowd.asks (crowd.h): where a frame's copies of flat pictures ask what solid stands at each pixel.
// shaders/view3d/crowd_asks.slang has the kernel.
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

enum Port : U { List, Tiles };
struct Push {
  Bytes head, copies, tiles, asks;
};
static_assert(sizeof(Push) == shaders::push::crowd_asks::gPush::size);

SlotRef listed(U component) { return SlotRef::input(List, 0, component); }
Bytes bytes_of(const void* frame) {
  const auto& h = Crowd::of_frame(frame).head;
  return Bytes(4) * h.tiles[0] * h.tiles[1];
}
}  // namespace

void register_crowd_asks(Registry& r) {
  std::string error;
  Implementation i;
  i.kind = i.id = i.group = kCrowdAsks;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kCrowdAsksForm, "", {{kCrowdListForm}, {kSolidTilesForm}}};
  const auto module = shaders::crowd_asks();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "crowdAsks", "crowd.asks"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    constexpr U cs = gpu::kStageCompute;
    Fragment f;
    PassTemplate asks;
    asks.name = "crowd.asks";
    asks.uses = {{listed(CrowdListHead), Read, cs | gpu::kStageIndirect}, {listed(CrowdListCopies), Read, cs}, {SlotRef::input(Tiles, 0, SolidTilesOf), Read, cs}, {SlotRef::output(), ReadWrite, cs}};
    asks.cost = Cost{Cost::Fs::fs(50'000'000'000ull), {}, {}};  // provisional
    f.passes = {{"crowd.clear.asks", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(), Write, gpu::kStageCopy}}, {}, {}}, std::move(asks)};
    return f;
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{bytes_of(c.frame)}}; };
  i.exec.record = [](RecordContext& c) {
    if (c.template_index == 0) {
      c.list.fill(c.pass, 0, bytes_of(c.frame), 0);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const Push push{c.address(*e, listed(CrowdListHead)), c.address(*e, listed(CrowdListCopies)), c.address(*e, SlotRef::input(Tiles, 0, SolidTilesOf)), c.address(*e, SlotRef::output())};
    e->dispatchIndirect(c.pipelines[0], &push, sizeof push, c.use(listed(CrowdListHead)), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, asks));
    e->end();
  };
  if (!r.add_implementation(std::move(i), &error) || !r.prefer(kCrowdAsks, gpu::DeviceClass::VulkanCore, {kCrowdAsks}, &error)) throw std::logic_error("crowd asks: " + error);
}

}  // namespace palladion::render::view3d
