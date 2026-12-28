// engine.crowd.cards (crowd.h): the small opaque copies at 32 moments of the shutter. shaders/view3d/crowd_cards.slang has the
// kernels.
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

enum Port : U { List, Light, Low, Tiles, Stands };
enum Slot : U { Colour, Depth };
enum Param : U { View, Scene, Margin, Step, Across, Down };
constexpr U kSolids = 1, kUnderLow = 2, kBoth = 4, kParted = 8;
constexpr U kTiles[2] = {4, 2};
struct CardsPush {
  Bytes head, copies, light;
  U slice, flags;
  Bytes tiles = 0, asked = 0, solid = 0;
};
struct SumPush {
  Bytes head, about;
  U slice, flags;
  Bytes asked = 0, veil = 0, colour, depth, low, then, light, shown = 0, under = 0, under_shown = 0;
};
static_assert(sizeof(CardsPush) == shaders::push::crowd_cards::gDraw::size && sizeof(SumPush) == shaders::push::crowd_cards::gSum::size);

bool there(const auto& n, U port) { return !n.inputs[port].empty(); }
SlotRef listed(U component) { return SlotRef::input(List, 0, component); }
SlotRef stands(U component) { return SlotRef::input(Stands, 0, component); }

Fragment plan(const NodeShape& node, bool both, bool parted) {
  constexpr U cs = gpu::kStageCompute, vf = gpu::kStageVertex | gpu::kStageFragment;
  const bool low = there(node, Low), solids = there(node, Stands);
  Fragment f;
  f.slots = {{"colour", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled},
             {"depth", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled}};
  for (U slice = 0; slice < abi::kCrowdPoses - 1; ++slice) {
    PassTemplate draw, sum;
    draw.name = "crowd.cards", draw.kind = gpu::PassKind::Render;
    draw.uses = {{listed(CrowdListHead), Read, vf | gpu::kStageIndirect}, {listed(CrowdListCopies), Read, gpu::kStageVertex}, {SlotRef::input(Light), Read, gpu::kStageVertex}};
    if (solids) draw.uses.insert(draw.uses.end(), {{SlotRef::input(Tiles, 0, SolidTilesOf), Read, gpu::kStageFragment}, {stands(SolidsAsked), Read, gpu::kStageFragment}, {stands(SolidsSolid), Read, gpu::kStageFragment}});
    draw.uses.push_back({SlotRef::own(Colour), Write, gpu::kStageColorTarget}), draw.uses.push_back({SlotRef::own(Depth), Write, gpu::kStageDepthTarget});
    sum.name = "crowd.cards.sum";
    sum.uses = {{listed(CrowdListHead), Read, cs}, {SlotRef::own(Colour), Read, cs}, {SlotRef::own(Depth), Read, cs}};
    if (parted) sum.uses.insert(sum.uses.end(), {{stands(SolidsAsked), Read, cs}, {stands(SolidsVeil), Read, cs}});
    if (low) sum.uses.push_back({SlotRef::input(Low), Read, cs});
    const auto out = [&](U component) { sum.uses.push_back({SlotRef::output(graph::Port::Main, component), slice ? ReadWrite : Write, cs}); };
    out(CardsThen), out(CardsAbout);
    for (U k = 0; k < (1u + both) * (1u + parted); ++k) out(CardsSlabs + k);
    draw.cost = sum.cost = Cost{Cost::Fs::fs(20'000'000), {}, {}};  // provisional
    f.passes.push_back(std::move(draw)), f.passes.push_back(std::move(sum));
  }
  return f;
}

Sizes sizes(const SizeContext& c, bool parted) {
  const Crowd& all = Crowd::of_frame(c.frame);
  Sizes s;
  if (all.head.slices + 1 != abi::kCrowdPoses) s.error = "engine.crowd.cards draws copies that move, and nothing moves";
  const bool solids = there(*c.nodes.front(), Stands);
  if (there(*c.nodes.front(), Tiles) != solids || (parted && !solids)) s.error = "engine.crowd.cards: what stands at the pixels comes with its tiles, and what parts copies with both";
  s.slots = {0, 0};
  const std::array<U, 2> size{all.head.size[0] * kTiles[0], all.head.size[1] * kTiles[1]};
  s.extents = {size, size};
  return s;
}

void record(RecordContext& c, bool both, bool parted) {
  const Crowd& all = Crowd::of_frame(c.frame);
  const Node& node = *c.nodes.front();
  const bool solids = there(node, Stands), low = there(node, Low), draws = c.template_index % 2 == 0;
  const U slice = c.template_index / 2, flags = (solids ? kSolids : 0) | (low ? kUnderLow : 0) | (both ? kBoth : 0) | (parted ? kParted : 0);
  if (draws) {
    const std::array<gpu::Attachment, 2> to{gpu::Attachment{.use = c.use(SlotRef::own(Colour))}, gpu::Attachment{.use = c.use(SlotRef::own(Depth)), .store = true}};
    auto* e = c.list.render(c.pass, to);
    if (!e) return;
    const auto& residents = all.view->residents();
    if (!residents || residents->pin(c).size() == residents->size()) {
      CardsPush push{c.address(*e, listed(CrowdListHead)), c.address(*e, listed(CrowdListCopies)), c.address(*e, SlotRef::input(Light)), slice, flags};
      if (solids) push.tiles = c.address(*e, SlotRef::input(Tiles, 0, SolidTilesOf)), push.asked = c.address(*e, stands(SolidsAsked)), push.solid = c.address(*e, stands(SolidsSolid));
      e->drawIndirect(c.pipelines[0], &push, sizeof push, c.use(listed(CrowdListHead)), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, drawn));
    }
    return e->end();
  }
  auto* e = c.open();
  if (!e) return;
  const auto out = [&](U component) { return SlotRef::output(graph::Port::Main, component); };
  SumPush push{.head = c.address(*e, listed(CrowdListHead)), .about = c.address(*e, out(CardsAbout)), .slice = slice, .flags = flags, .colour = c.handle(*e, SlotRef::own(Colour)), .depth = c.handle(*e, SlotRef::own(Depth)),
               .low = low ? c.handle(*e, SlotRef::input(Low)) : 0, .then = c.handle(*e, out(CardsThen)), .light = c.handle(*e, out(card_slab(parted, false, false)))};
  if (both) push.shown = c.handle(*e, out(card_slab(parted, false, true)));
  if (parted) push.under = c.handle(*e, out(card_slab(parted, true, false))), push.asked = c.address(*e, stands(SolidsAsked)), push.veil = c.address(*e, stands(SolidsVeil));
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
    i.forms = {cards_form(both, parted), "", {{kCrowdListForm}, {kCrowdLightForm}, {kCrowdLowForm}, {kSolidTilesForm}, {kSolidsForm}}};
    const auto module = shaders::crowd_cards();
    i.exec.modules = {module};
    gpu::RenderPipelineDesc p;
    p.module = module, p.vertex = "vsCards", p.fragment = "fsCards", p.label = "crowd.cards";
    p.colors = {{gpu::Format::RGBA16Float}};
    p.depth = gpu::Format::Depth32Float, p.depthWrite = true, p.depthCompare = gpu::CompareOp::Greater;
    i.exec.pipelines = {p, gpu::ComputePipelineDesc{module, "crowdCardsSum", "crowd.cards.sum"}};
    i.exec.plan = [both, parted](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front(), both, parted); };
    i.exec.sizes = [parted](const SizeContext& c) { return sizes(c, parted); };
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
