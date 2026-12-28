// engine.crowd.light (crowd.h): the light that each copy sends. shaders/view3d/crowd_light.slang has the kernel.
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

enum Port : U { List, Shares, Sent };
enum Param : U { View, Scene, Margin, Step };
enum Slot : U { Lamps, Uniforms, Of };
enum Pass : U { Clear, Light };

// crowd_light.slang's.
struct CrowdLit {
  std::array<Bytes, lit_step::kLitWords> lit;
  std::array<Bytes, kMostNodes> shares{};
  Bytes step = 0;
  U room = UINT32_MAX, pad = 0;
};
struct Push {
  Bytes head, copies, seen, light, lit, of;
};
static_assert(sizeof(Push) == shaders::push::crowd_light::gPush::size);

const Crowd& crowd_of(const void* frame) { return Crowd::of_frame(frame); }

Fragment plan(const NodeShape& node) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  constexpr auto bytes = gpu::SlotKind::Bytes;
  constexpr auto stream = gpu::Memory::Stream;
  Fragment f;
  f.cpu = true;
  f.slots = {{"lamps", bytes, stream}, {"step", bytes, stream}, {"of", bytes, stream}};
  PassTemplate clear, light;
  clear.name = "crowd.light.clear", clear.kind = gpu::PassKind::Fill, clear.uses = {{SlotRef::output(), Write, copy}};
  light.name = "crowd.light";
  light.uses = {{SlotRef::input(List, 0, CrowdListHead), Read, cs | gpu::kStageIndirect}, {SlotRef::input(List, 0, CrowdListCopies), Read, cs}, {SlotRef::input(List, 0, CrowdListSeen), Read, cs},
                {SlotRef::output(), ReadWrite, cs}, {SlotRef::own(Lamps), Read, cs}, {SlotRef::own(Uniforms), Read, cs}, {SlotRef::own(Of), Read, cs}};
  for (U k = 0; k < node.inputs[Shares].size(); ++k) light.uses.push_back({SlotRef::input(Shares, std::int32_t(k)), Read, cs});
  for (U k = 0; k < node.inputs[Sent].size(); ++k) light.uses.push_back({SlotRef::input(Sent, std::int32_t(k)), Read, cs});
  light.table = Of;
  light.cost.emplace();
  light.cost->fixed = Cost::Fs::fs(30'000'000);  // provisional
  f.passes = {std::move(clear), std::move(light)};
  return f;
}

U light_step(const Crowd& all) { return U(std::min<std::size_t>(all.hides.step, all.view->view3d.steps.size() - 1)); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const Crowd& all = crowd_of(c.frame);
  const std::size_t have = c.nodes.front()->inputs[Shares].size(), want = share_nodes(*all.view->source->scene3).size();
  if (have && (have != want || have > kMostNodes)) s.error = "engine.crowd.light has " + std::to_string(have) + " products of its lamps' shares, not " + std::to_string(want) + " of at most " + std::to_string(kMostNodes);
  if (all.light && sends(*all.view->source->scene3) && c.nodes.front()->inputs[Sent].size() != 1) s.error = "engine.crowd.light has no grid of what the frame's surfaces send on (engine.sent_grid)";
  s.slots = {lit_step::bytes(*all.view), sizeof(StepUniforms), sizeof(CrowdLit)};
  return s;
}

void upload(const CpuContext& c) {
  const Crowd& all = crowd_of(c.frame);
  const FrameData& f = *all.view;
  const U step = light_step(all);
  lit_step::put(f, step, step, f.width + 2 * all.hides.margin, c.stream[Lamps].data());
  std::memcpy(c.stream[Uniforms].data(), &f.view3d.steps[step], sizeof(StepUniforms));
}

void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, 4 * abi::kCrowdLightHead, 0));
  auto* e = c.open();
  if (!e) return;
  const auto at = [&](SlotRef slot) { return c.address(*e, slot); };
  const Crowd& all = crowd_of(c.frame);
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const std::size_t shares = c.nodes.front()->inputs[Shares].size();
  CrowdLit of;
  of.lit = lit_step::bare_head(*all.view, at(SlotRef::own(Lamps)), shares != 0, c.nodes.front()->inputs[Sent].empty() ? 0 : c.handle(*e, SlotRef::input(Sent)));
  of.step = at(SlotRef::own(Uniforms));
  for (std::size_t k = 0; k < shares; ++k) {
    const SlotRef slot = SlotRef::input(Shares, std::int32_t(k));
    of.shares[k] = at(slot);
    of.room = U(std::min<Bytes>(of.room, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.use(slot)].slot].bytes / 8));
  }
  std::memcpy(row.bytes.data(), &of, sizeof of);
  const SlotRef head = SlotRef::input(List, 0, CrowdListHead);
  const Push push{at(head), at(SlotRef::input(List, 0, CrowdListCopies)), at(SlotRef::input(List, 0, CrowdListSeen)), at(SlotRef::output()), row.address, row.address + sizeof of.lit};
  e->dispatchIndirect(c.pipelines[0], &push, sizeof push, c.use(head), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, lit));
  e->end();
}
}  // namespace

void register_crowd_light(Registry& r) {
  std::string error;
  Implementation i;
  i.kind = i.id = i.group = kCrowdLight;
  i.classes = {gpu::DeviceClass::VulkanCore};
  constexpr char kPlaced[] = "placed_light.v1";  // shadows.h's, of a registry that has it
  i.forms = {kCrowdLightForm, "", {{kCrowdListForm}}};
  i.forms.inputs.push_back(r.form(kPlaced) ? std::vector<std::string>{kPlaced} : std::vector<std::string>{});
  i.forms.inputs.push_back(r.form(kSentGridForm) ? std::vector<std::string>{kSentGridForm} : std::vector<std::string>{});
  i.exec.modules = {shaders::crowd_light()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "crowdLight", "crowd.light"}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{crowd_of(c.frame).light_bytes()}}; };
  i.exec.cpu = upload;
  i.exec.record = record;
  if (!r.add_implementation(std::move(i), &error) || !r.prefer(kCrowdLight, gpu::DeviceClass::VulkanCore, {kCrowdLight}, &error)) throw std::logic_error("crowd light: " + error);
}

}  // namespace palladion::render::view3d
