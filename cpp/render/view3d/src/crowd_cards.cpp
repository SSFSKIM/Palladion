// engine.crowd.cards (crowd.h): the small opaque copies at 32 moments of the shutter. shaders/view3d/crowd_cards.slang has the
// kernels.
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

enum Port : U { List, Light, Low, Hides };
enum Slot : U { Colour, Depth };
enum Param : U { View, Scene, Margin, Step, Across, Down };
constexpr U kSolids = 1, kUnderLow = 2, kBoth = 4, kParted = 8;
constexpr U kTiles[2] = {4, 2};
struct CardsPush {
  Bytes head, copies, light;
  U slice, flags;
  Bytes then;
};
struct SumPush {
  Bytes head, about;
  U slice, flags;
  Bytes colour, depth, then, low, then_out, light, shown = 0, under = 0, under_shown = 0;
};
static_assert(sizeof(CardsPush) == shaders::push::crowd_cards::gDraw::size && sizeof(SumPush) == shaders::push::crowd_cards::gSum::size);

template <class N>
bool there(const N& n, U port) { return !n.inputs[port].empty() && n.inputs[port][0].from != std::remove_cvref_t<decltype(n.inputs[port][0])>::From::Absent; }
SlotRef listed(U component) { return SlotRef::input(List, 0, component); }

Fragment plan(const NodeShape& node, bool both, bool parted) {
  constexpr U cs = gpu::kStageCompute, vf = gpu::kStageVertex | gpu::kStageFragment;
  const bool low = there(node, Low), hides = there(node, Hides);
  Fragment f;
  f.slots = {{"colour", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled},
             {"depth", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled}};
  for (U slice = 0; slice < abi::kCrowdPoses - 1; ++slice) {
    PassTemplate draw, sum;
    draw.name = "crowd.cards", draw.kind = gpu::PassKind::Render;
    draw.uses = {{listed(CrowdListHead), Read, vf | gpu::kStageIndirect}, {listed(CrowdListCopies), Read, gpu::kStageVertex}, {SlotRef::input(Light), Read, gpu::kStageVertex}};
    if (hides) draw.uses.push_back({SlotRef::input(Hides, 0, HidesThen), Read, gpu::kStageFragment});
    draw.uses.push_back({SlotRef::own(Colour), Write, gpu::kStageColorTarget}), draw.uses.push_back({SlotRef::own(Depth), Write, gpu::kStageDepthTarget});
    sum.name = "crowd.cards.sum";
    sum.uses = {{listed(CrowdListHead), Read, cs}, {SlotRef::own(Colour), Read, cs}, {SlotRef::own(Depth), Read, cs}};
    if (hides) sum.uses.push_back({SlotRef::input(Hides, 0, HidesThen), Read, cs});
    if (low) sum.uses.push_back({SlotRef::input(Low), Read, cs});
    const auto out = [&](U component) { sum.uses.push_back({SlotRef::output(graph::Port::Main, component), slice ? ReadWrite : Write, cs}); };
    out(CardsThen), out(CardsAbout);
    for (U k = 0; k < (1u + both) * (1u + parted); ++k) out(CardsSlabs + k);
    draw.cost = sum.cost = Cost{Cost::Fs::fs(20'000'000), {}, {}};  // provisional
    f.passes.push_back(std::move(draw)), f.passes.push_back(std::move(sum));
  }
  return f;
}

Sizes sizes(const SizeContext& c) {
  const Crowd& all = Crowd::of_frame(c.frame);
  Sizes s;
  if (all.head.slices + 1 != abi::kCrowdPoses) s.error = "engine.crowd.cards draws copies that move, and nothing moves";
  s.slots = {0, 0};
  const std::array<U, 2> size{all.head.size[0] * kTiles[0], all.head.size[1] * kTiles[1]};
  s.extents = {size, size};
  return s;
}

void record(RecordContext& c, bool both, bool parted) {
  const Crowd& all = Crowd::of_frame(c.frame);
  const Node& node = *c.nodes.front();
  const bool hides = there(node, Hides), low = there(node, Low), draws = c.template_index % 2 == 0;
  const U slice = c.template_index / 2, flags = (hides ? kSolids : 0) | (low ? kUnderLow : 0) | (both ? kBoth : 0) | (parted ? kParted : 0);
  const SlotRef then = SlotRef::input(Hides, 0, HidesThen);
  if (draws) {
    const std::array<gpu::Attachment, 2> to{gpu::Attachment{.use = c.use(SlotRef::own(Colour))}, gpu::Attachment{.use = c.use(SlotRef::own(Depth)), .store = true}};
    auto* e = c.list.render(c.pass, to);
    if (!e) return;
    const auto& residents = all.view->residents();
    if (!residents || residents->pin(c).size() == residents->size()) {
      const CardsPush push{c.address(*e, listed(CrowdListHead)), c.address(*e, listed(CrowdListCopies)), c.address(*e, SlotRef::input(Light)), slice, flags, hides ? c.handle(*e, then) : 0};
      e->drawIndirect(c.pipelines[0], &push, sizeof push, c.use(listed(CrowdListHead)), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, drawn));
    }
    return e->end();
  }
  auto* e = c.open();
  if (!e) return;
  const auto out = [&](U component) { return SlotRef::output(graph::Port::Main, component); };
  SumPush push{.head = c.address(*e, listed(CrowdListHead)), .about = c.address(*e, out(CardsAbout)), .slice = slice, .flags = flags, .colour = c.handle(*e, SlotRef::own(Colour)), .depth = c.handle(*e, SlotRef::own(Depth)),
               .then = hides ? c.handle(*e, then) : 0, .low = low ? c.handle(*e, SlotRef::input(Low)) : 0, .then_out = c.handle(*e, out(CardsThen)), .light = c.handle(*e, out(card_slab(parted, false, false)))};
  if (both) push.shown = c.handle(*e, out(card_slab(parted, false, true)));
  if (parted) push.under = c.handle(*e, out(card_slab(parted, true, false)));
  if (both && parted) push.under_shown = c.handle(*e, out(card_slab(parted, true, true)));
  e->dispatch(c.pipelines[1], &push, sizeof push, (all.head.size[0] + 7) / 8, (all.head.size[1] + 7) / 8);
  e->end();
}
}  // namespace

void register_crowd_cards(Registry& r) {
  std::string error;
  for (U which = 0; which < 4; ++which) {
    const bool both = which & 1, parted = which & 2;
    Implementation i;
    i.kind = i.id = i.group = cards_kind(both, parted);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {cards_form(both, parted), "", {{kCrowdListForm}, {kCrowdLightForm}, {kCrowdLowForm}, {kCrowdHidesForm}}};
    const auto module = shaders::crowd_cards();
    i.exec.modules = {module};
    gpu::RenderPipelineDesc p;
    p.module = module, p.vertex = "vsCards", p.fragment = "fsCards", p.label = "crowd.cards";
    p.colors = {{gpu::Format::RGBA16Float}};
    p.depth = gpu::Format::Depth32Float, p.depthWrite = true, p.depthCompare = gpu::CompareOp::Greater;
    i.exec.pipelines = {p, gpu::ComputePipelineDesc{module, "crowdCardsSum", "crowd.cards.sum"}};
    i.exec.plan = [both, parted](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front(), both, parted); };
    i.exec.sizes = sizes;
    i.exec.outputs = [both, parted](const SizeContext& c) {
      std::vector<Bytes> bytes(CardsSlabs + (1 + both) * (1 + parted));
      const auto& h = Crowd::of_frame(c.frame).head;
      bytes[CardsAbout] = (Bytes(8) * (abi::kCrowdPoses - 1) + 32) * ((h.size[0] + 7) / 8) * ((h.size[1] + 7) / 8);
      return std::vector<std::vector<Bytes>>{bytes};
    };
    i.exec.record = [both, parted](RecordContext& c) { record(c, both, parted); };
    const std::string kind = i.kind;
    if (!r.add_implementation(std::move(i), &error) || !r.prefer(kind, gpu::DeviceClass::VulkanCore, {kind}, &error)) throw std::logic_error("crowd cards: " + error);
  }
}

}  // namespace palladion::render::view3d
