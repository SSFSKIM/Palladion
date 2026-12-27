// engine.lens.mirrors (lens.h).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "id_step.h"
#include "images_step.h"
#include "lit_step.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lens.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

// engine.shutter.glass's ports, with the view's engine.shutter.need in the place of its light; and the view's light, or nothing for a layer.
constexpr U kNeed = lit_step::Materials, kSeen = kNeed + 1;
bool of_things(const auto& node) { return !node.inputs[lit_step::Mirrored].empty(); }
enum Slot : U { Values = id_step::kSlots, Poses_, Left, kSlots };
// Where what is mirrored of things is looked up too every pixel is asked by itself; else of 2 x 2 one, and of the others those that differ.
enum Pass : U { Addresses, All, ClearLeft = 1, Lead, Spread, Rest };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
constexpr Address kLeftHead = 16;
struct MirrorFrame {  // lens_mirrors.slang's
  SurfaceCamera then[2];
  float depths[3][2];
  float kr, focus, radius;
  U things = 0, asked = 0, seen = 0;
  float points[8][2];
};
struct Push {
  Address shaded = 0, frame = 0, posed = 0, ways = 0, left = 0, tiles = 0;
  U size[2];
  Address light = 0, place = 0, tint = 0, turn0 = 0, turn1 = 0, when = 0, whose = 0, seen = 0, things = 0;
};
static_assert(sizeof(Push) == shaders::push::lens_mirrors::g::size);

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.cpu = true;
  f.slots = id_step::slots();
  f.slots.push_back({"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}), f.slots.push_back({"poses", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.slots.push_back({"left"});
  PassTemplate addresses = id_step::addresses_pass(nodes.front()), mirrors;
  addresses.name = "lens.mirrors.addresses";
  lit_step::uses(addresses, nodes.front());
  mirrors.name = "lens.mirrors";
  mirrors.uses = id_step::uses(nodes.front());
  lit_step::uses(mirrors, nodes.front());
  for (const SlotRef& s : {SlotRef::own(Values), SlotRef::own(Poses_), SlotRef::input(kNeed, 0, ViewLists)}) mirrors.uses.push_back({s, Read, cs});
  const auto textures = [&](PassTemplate& p, gpu::Access access) { for (U k : {MirrorsTint, MirrorsTurn0, MirrorsTurn1, MirrorsWhen}) p.uses.push_back({out(k), access, cs}); };
  if (of_things(nodes.front())) {
    mirrors.uses.push_back({SlotRef::input(lit_step::Mirrored, 0, MirrorNear), Read, cs});
    textures(mirrors, Write), mirrors.uses.push_back({out(MirrorsTiles), Write, cs});
    for (U k : {MirrorsLight, MirrorsPlace, MirrorsWhose}) mirrors.uses.push_back({out(k), Write, cs});
    mirrors.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(100'000)}}, 1};
    f.passes = {std::move(addresses), std::move(mirrors)};
    return f;
  }
  PassTemplate lead = mirrors, spread = mirrors, rest = mirrors;
  lead.name = "lens.mirrors.lead", spread.name = "lens.mirrors.spread", rest.name = "lens.mirrors.rest";
  textures(lead, Write), textures(spread, ReadWrite), textures(rest, ReadWrite);
  lead.uses.push_back({out(MirrorsTiles), Write, cs}), spread.uses.push_back({out(MirrorsTiles), Read, cs});
  if (!nodes.front().inputs.at(kSeen).empty()) spread.uses.push_back({SlotRef::input(kSeen, 0, S), Read, cs});
  spread.uses.push_back({SlotRef::own(Left), ReadWrite, cs});
  rest.uses.push_back({SlotRef::own(Left), Read, cs | gpu::kStageIndirect});
  lead.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(30'000)}}, 1};
  spread.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(20'000)}}, 1};
  rest.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(50'000)}}, 1};
  f.passes = {std::move(addresses), {"lens.mirrors.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Left), Write, gpu::kStageCopy}}, {}, {}}, std::move(lead), std::move(spread), std::move(rest)};
  return f;
}

const ShutterData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shutter; }

Sizes sizes(const SizeContext& c) {
  Sizes s = id_step::sizes(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  if (!f.producers.shutter || f.producers.shutter->view != f.producers.view) return s.error = "what the lens sees mirrored has no prepared shutter", s;
  if (!discs_of(camera_of(c.frame, 1), f.producers.view->height)) return s.error = "the lens is closed in the middle of the shutter", s;
  s.slots[1] += lit_step::bytes(*f.producers.view);
  for (U t : {U(raster_step::kMeshes), U(id_step::kAddresses)}) s.slots[t] += lit_step::head_words(*c.nodes.front()) * sizeof(Address);
  s.slots.resize(kSlots, 0);
  s.extents.assign(kSlots, {0, 0});
  s.absent = {id_step::kIds, raster_step::kDepth};
  s.slots[Values] = sizeof(MirrorFrame), s.slots[Poses_] = motion_bytes(data_of(c.frame), 0);
  s.slots[Left] = kLeftHead + Address(c.width) * c.height * 4;
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  return s;
}

void upload(const CpuContext& c) {
  id_step::upload(c);
  const auto& data = data_of(c.frame);
  const auto& f = *data.view;
  const auto& p = c.nodes.front()->params;
  raster_step::light_at(c.frame, p[3].u, c.stream[0]);
  lit_step::put(f, p[2].u, p[3].u, c.width, c.stream[1].data() + (c.stream[1].size() - lit_step::bytes(f)));
  MirrorFrame m{};
  const auto& steps = f.source->view->steps;
  const scene::EyeBetween eye(steps);
  for (U k = 0; k < 2; ++k) {
    const scene::CameraStep then = eye.at(16. * k);
    m.then[k] = surface_camera(then, f.width, f.height, data.margin);
    std::ranges::copy(raster_depth(then), m.depths[1 + k]);
  }
  const scene::CameraStep& middle = camera_of(c.frame, 1);
  std::ranges::copy(raster_depth(middle), m.depths[0]);
  const Discs lens = *discs_of(middle, f.height);
  m.kr = float(lens.kr), m.focus = float(lens.focus), m.radius = middle.aperture / 2;
  m.things = of_things(*c.nodes.front()), m.seen = !c.nodes.front()->inputs[kSeen].empty();
  const auto points = lens_points();
  for (U k = 0; k < 8; ++k) m.points[k][0] = points[k][0], m.points[k][1] = points[k][1];
  double widest = 0;  // the triangle that takes in most of the lens
  for (U a = 0; a < 8; ++a)
    for (U b = a + 1; b < 8; ++b)
      for (U e = b + 1; e < 8; ++e) {
        const auto side = [&](U from, U to, U k) { return double(points[to][k]) - points[from][k]; };
        const double all = std::abs(side(a, b, 0) * side(a, e, 1) - side(a, b, 1) * side(a, e, 0));
        if (all > widest) widest = all, m.asked = a | b << 4 | e << 8;
      }
  std::memcpy(c.stream[Values].data(), &m, sizeof m);
  put_motions(data, 0, {c.width, c.height}, c.stream[Poses_]);
}

void record(RecordContext& c) {
  const bool things = of_things(*c.nodes.front());
  if (c.template_index == Addresses) return id_step::record_addresses(c, c.pipelines[0], true);
  if (!things && c.template_index == ClearLeft) {
    c.list.fill(c.pass, 0, kLeftHead, 0);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  Push p;
  p.shaded = by.address(SlotRef::own(id_step::kAddresses)) + lit_step::head_words(*c.nodes.front()) * sizeof(Address);
  p.frame = by.address(SlotRef::own(Values)), p.posed = by.address(SlotRef::own(Poses_));
  p.ways = by.address(SlotRef::input(kNeed, 0, ViewLists)) + kAllThings * Address(tiles(c.width)) * tiles(c.height);
  if (things) p.light = by.handle(out(MirrorsLight)), p.place = by.handle(out(MirrorsPlace)), p.whose = by.handle(out(MirrorsWhose)), p.things = by.handle(SlotRef::input(lit_step::Mirrored, 0, MirrorNear));
  p.tint = by.handle(out(MirrorsTint)), p.turn0 = by.handle(out(MirrorsTurn0)), p.turn1 = by.handle(out(MirrorsTurn1)), p.when = by.handle(out(MirrorsWhen));
  p.size[0] = c.width, p.size[1] = c.height, p.tiles = by.if_named(out(MirrorsTiles));
  if (things) {
    e->dispatch(images_step::of_frame(c, !data_of(c.frame).view->view3d.images.empty())[1], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
    return;
  }
  const U pass = c.template_index;
  auto* const run = images_step::of_frame(c, !data_of(c.frame).view->view3d.images.empty())[pass];
  if (pass == Spread && !c.nodes.front()->inputs[kSeen].empty()) p.seen = by.handle(SlotRef::input(kSeen, 0, S));
  if (pass != Lead) p.left = by.address(SlotRef::own(Left));
  const U side = pass == Lead ? 16 : 8;
  if (pass == Rest) e->dispatchIndirect(run, &p, sizeof p, by.use(SlotRef::own(Left)), 0);
  else e->dispatch(run, &p, sizeof p, (c.width + side - 1) / side, (c.height + side - 1) / side);
  e->end();
}
}  // namespace

void register_lens_mirrors(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lens_mirrors: " + error); };
  if (!r.kind(kShutterGlass)) throw std::logic_error("register_lens_mirrors: after register_shutter_lookup");
  const NodeKind glass = *r.kind(kShutterGlass);
  const auto texture = [](const char* name, gpu::Format format) {
    Component c;
    c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
    return c;
  };
  const Component words{"tiles", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 4};
  std::vector<Component> parts{texture("tint", gpu::Format::RGBA16Float), texture("turn", gpu::Format::RGBA16Float), texture("turn 2", gpu::Format::RGBA16Float), texture("when", gpu::Format::RG16Float), words};
  require(r.add_form({kLensMirrorsForm, parts, "", false}, &error));
  parts.push_back(texture("light", gpu::Format::RGBA16Float)), parts.push_back(texture("place", gpu::Format::RGBA32Uint)), parts.push_back(texture("whose", gpu::Format::R32Uint));
  require(r.add_form({kLensMirrorsThingsForm, std::move(parts), "", false}, &error));
  for (const bool things : {false, true}) {
    const std::string id = things ? kLensMirrorsThings : kLensMirrors;
    NodeKind k = glass;
    k.id = id;
    k.inputs.push_back(k.inputs.at(kNeed));  // the light
    k.inputs.at(kNeed).name = "need";
    k.inputs.at(kSeen).list = true;  // none for what lies in the layer
    k.output = as_port(lit_step::Seen);
    require(r.add_kind(std::move(k), &error));
    Implementation i;
    i.kind = i.id = i.group = id;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {things ? kLensMirrorsThingsForm : kLensMirrorsForm, "", {surface_forms(), {kSurfacesForm, kDrawnForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kMirrorForm},
                                     {kSurfacesForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kShutterForm}, {kStoredView}}};
    auto& x = i.exec;
    const auto module = shaders::lens_mirrors();
    x.modules = {shaders::addresses(), module};
    x.pipelines = {id_step::addresses_pipeline(), gpu::ComputePipelineDesc{module, "csMirrors", "lens.mirrors"}, gpu::ComputePipelineDesc{module, "csLead", "lens.mirrors.lead"},
                   gpu::ComputePipelineDesc{module, "csSpread", "lens.mirrors.spread"}, gpu::ComputePipelineDesc{module, "csRest", "lens.mirrors.rest"}};
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{module, shaders::lens_mirrors_images()}};
    images_step::with_images(x, pairs);
    x.plan = plan, x.sizes = sizes, x.cpu = upload, x.record = record;
    x.outputs = [things](const SizeContext& c) {
      std::vector<Address> bytes{0, 0, 0, 0, Address(tiles(c.width)) * tiles(c.height) * 4};
      if (things) bytes.resize(MirrorsWhose + 1, 0);
      return std::vector<std::vector<Address>>{std::move(bytes)};
    };
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
  }
}
}  // namespace palladion::render::view3d
