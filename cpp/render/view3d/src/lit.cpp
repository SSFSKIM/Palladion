#include "palladion/ir/light.h"
#include "palladion/render/view3d/lit.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::view3d {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

std::vector<U> casting_lamps(const scene::Scene3& s) {
  std::vector<U> out;
  for (U k = 0; k < s.lamps.size(); ++k) {
    const scene::Lamp& l = s.lamps[k];
    const bool shines = std::ranges::any_of(l.value.values, [](const auto& v) { return !ir::same_light(v, scene::LampValue{}); });
    if (l.casts_shadows && shines && (l.kind == schema::LightKind::Directional || l.kind == schema::LightKind::Rectangle)) out.push_back(k);
  }
  return out;
}

bool has_panel(const scene::Scene3& s) {
  return std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return l.kind == schema::LightKind::Rectangle; });
}
bool needs_lit(const scene::Scene3& s) {
  return has_panel(s) || std::ranges::any_of(s.lamps, [](const scene::Lamp& l) {
           return l.kind == schema::LightKind::Directional && l.angular_size != 0 && l.angular_size != float(ir::kSunAngularSize);
         });
}

U shares_where(const scene::Scene3& s) {
  U out = 0, at = 0;
  for (const U lamp : casting_lamps(s)) out |= ++at << 4 * lamp;
  return out;
}

namespace lit_step {
namespace {
// lit.slang's.
struct Lit {
  Bytes camera = 0;
  U lamps = 0, kinds = 0;
  float depth[2]{};
  Surfaces surfaces;
  LampShares shares;
  Bytes around_rest = 0, around_first = 0;  // an address, a handle; 0: all of it arrives
};
static_assert(sizeof(Lit) == kHeadWords * sizeof(Bytes));
}  // namespace

void uses(PassTemplate& pass, const NodeShape& node) {
  const auto read = [&](U port, U element, U component) {
    pass.uses.push_back({SlotRef::input(port, std::int32_t(element), component), gpu::Access::Read, gpu::kStageCompute});
  };
  if (!node.inputs.at(Seen).empty())
    for (const U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) read(Seen, 0, component);
  for (U e = 0; e < node.inputs.at(Shares).size(); ++e)
    for (const U component : {LampSharesLight, LampSharesRest}) read(Shares, e, component);
  if (!node.inputs.at(AllRound).empty())
    for (const U component : {AroundLightPart, AroundRest}) read(AllRound, 0, component);
}

std::string refusal(const SizeContext& c, const FrameData& f) {
  const std::size_t have = c.nodes.front()->inputs.at(Shares).size(), want = (casting_lamps(*f.source->scene3).size() + kNodeLamps - 1) / kNodeLamps;
  if (const std::size_t n = c.nodes.front()->inputs.at(AllRound).size(); n > (f.view3d.around.empty() ? 0u : 1u))
    return "a lit view has " + std::to_string(n) + " products of the light from all round, which its frame does not say it has";
  if (!have || (have == want && have <= kMostNodes)) return "";
  return "a lit view has " + std::to_string(have) + " products of its lamps' shares, not " + std::to_string(want) + " of at most " + std::to_string(kMostNodes);
}

std::string needed(const FrameData& f) {
  return has_panel(*f.source->scene3) ? "tier1.lamps: a Rectangle light is drawn where shadows are, by engine.lit3d alone" : "";
}

namespace {
bool lobes(const FrameData& f) { return has_panel(*f.source->scene3) || !f.view3d.around.empty(); }
}  // namespace

Bytes bytes(const FrameData& f) {
  return sizeof(SurfaceCamera) + f.view3d.lights * sizeof(light::LampRecord) + (f.view3d.around.empty() ? 0 : sizeof(AroundLight)) +
         (lobes(f) ? light::lobe_table().size_bytes() : 0);
}

void put(const FrameData& f, U k, U light, U width, std::byte* to) {
  const auto& cameras = f.source->view->steps;
  const SurfaceCamera camera = surface_camera(cameras[std::min<std::size_t>(k, cameras.size() - 1)], f.width, f.height, (width - f.width) / 2);
  std::memcpy(to, &camera, sizeof camera);
  to += sizeof camera;
  // The step's own light, exposed as the step has it, with the size that the scene gives the lamp.
  const StepUniforms& step = f.view3d.steps.at(light);
  for (U l = 0; l < f.view3d.lights; ++l) {
    const auto& d = step.lightDir[l];
    const auto& e = step.lightE[l];
    const scene::Lamp& of = f.source->scene3->lamps[l];
    const light::LampRecord lamp =
        of.kind == schema::LightKind::Rectangle
            ? light::rectangle(of.value.at(std::min(light, f.view3d.steps3d - 1)).place, of.width, of.height, of.two_sided, {e[0], e[1], e[2]}, 1, 1)
            : light::directional({d[0], d[1], d[2]}, {e[0], e[1], e[2]}, 1, of.angular_size, 1);
    std::memcpy(to, &lamp, sizeof lamp);
    to += sizeof lamp;
  }
  if (!f.view3d.around.empty()) std::memcpy(to, &f.view3d.around.at(light), sizeof(AroundLight)), to += sizeof(AroundLight);
  if (const auto table = light::lobe_table(); lobes(f)) std::memcpy(to, table.data(), table.size_bytes());
}

std::vector<Bytes> head(const RecordContext& c, const gpu::PassEncoder& e, const FrameData& f, Bytes camera) {
  const auto use = [&](U port, U element, U component) {
    const auto it = std::ranges::find(c.tmpl.uses, SlotRef::input(port, std::int32_t(element), component), &UseTemplate::slot);
    return c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  };
  Lit lit;
  lit.camera = camera, lit.lamps = f.view3d.lights;
  if (has_panel(*f.source->scene3)) lit.kinds |= 1u << light::kRectangle;
  if (!f.view3d.around.empty()) lit.kinds |= 1u << light::kSky;
  const auto& cameras = f.source->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(c.nodes.front()->params[2].u, cameras.size() - 1)];
  std::ranges::copy(raster_depth(eye), lit.depth);
  if (!c.nodes.front()->inputs.at(Seen).empty())
    lit.surfaces = {e.address(use(Seen, 0, SurfacesRest)), e.handle(use(Seen, 0, SurfacesK)), e.handle(use(Seen, 0, SurfacesS)),
                    e.handle(use(Seen, 0, SurfacesMore))};
  const U nodes = U(c.nodes.front()->inputs.at(Shares).size());  // no more than `refusal` lets by
  lit.shares.room = nodes ? std::numeric_limits<U>::max() : 0;
  if (nodes) lit.shares.where = shares_where(*f.source->scene3);
  for (U k = 0; k < nodes; ++k) {
    const U rest = use(Shares, k, LampSharesRest);
    const auto& slot = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + rest].slot];
    lit.shares.room = U(std::min<Bytes>(lit.shares.room, slot.bytes / 4));
    lit.shares.part[k] = {e.address(rest), e.handle(use(Shares, k, LampSharesLight))};
  }
  if (!c.nodes.front()->inputs.at(AllRound).empty())
    lit.around_rest = e.address(use(AllRound, 0, AroundRest)), lit.around_first = e.handle(use(AllRound, 0, AroundLightPart));
  std::vector<Bytes> words(kHeadWords);
  std::memcpy(words.data(), &lit, sizeof lit);
  return words;
}

}  // namespace lit_step

void register_lit_kind(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lit_kind: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(kSurfaces)) throw std::logic_error("register_lit_kind: after the engine's kinds and the surfaces'");
  Component light;
  light.name = "light", light.format = gpu::Format::R32Uint, light.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Component rest;
  rest.name = "rest", rest.kind = gpu::SlotKind::Bytes, rest.record_bytes = 4, rest.defined_by = "light";
  Component asked;
  asked.name = "asked", asked.kind = gpu::SlotKind::Bytes, asked.record_bytes = 4;
  require(r.add_form({kLampSharesForm, {light, rest, asked}, "", false}, &error));
  Component first;
  first.name = "light", first.format = gpu::Format::RGBA16Float, first.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Component others;
  others.name = "rest", others.kind = gpu::SlotKind::Bytes, others.record_bytes = 8, others.defined_by = "light";
  require(r.add_form({kAroundForm, {first, others}, "", false}, &error));
  NodeKind k;
  k.id = kLit;
  k.stage = view->stage, k.conversion = view->conversion;
  PortDecl seen, shares, around;
  seen.name = "seen";
  shares.name = "shares", shares.list = true;
  around.name = "around", around.list = true;
  k.inputs = {view->inputs.at(0), seen, shares, around};
  k.params = view->params, k.output = view->output;
  k.ids = view->ids, k.reuse = view->reuse;
  NodeKind wide = k;
  require(r.add_kind(std::move(k), &error));
  const NodeKind* surfaces = r.kind(kWideSurfaces);
  wide.id = kWideLit;
  wide.stage = surfaces->stage, wide.conversion = surfaces->conversion;
  wide.output = as_port(lit_step::Seen);
  ParamDecl lit_as;
  lit_as.name = "light", lit_as.type = ParamType::U32;
  wide.params.push_back(lit_as);
  wide.ids = false, wide.reuse = surfaces->reuse;
  require(r.add_kind(std::move(wide), &error));
}

}  // namespace palladion::render::view3d
