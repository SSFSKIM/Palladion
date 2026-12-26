#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

#include "id_step.h"
#include "images_step.h"
#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/coarse_light.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

// The first nine ports are lit_step's, those of transparent surfaces always empty.
enum Port : U { Coarse = lit_step::Materials + 1, Joins, Light };
enum Param : U { Step = 2, LitAs };
enum Slot : U { StepRecord, Records, Addresses, Told, Report, Meshes };
enum Pass : U { WriteAddresses, Clear, Make, Say };
constexpr A kTold = 80, kLightBytes = 16, kAnswerBytes = 8;

// coarse_light.slang's.
struct Push {
  A shaded, coarse_rest, light_rest, answers_rest, joins_rest, told;
  A coarse_k, coarse_s, coarse_more, light, light_read, answers, joins;
  U size, room, light_room;
  float limit;
};
static_assert(sizeof(Push) == 120 && sizeof(Push) == shaders::push::view_coarse::g::size && sizeof(Push) <= gpu::kPushBytes);

const FrameData& data_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("light at half the size: the frame context holds no view");
  return *view;
}
template <class N>
bool answers(const N& node) { return node.inputs.size() > Joins; }
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0].value_or(first_rest(pixels)));
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  const auto own = [](U slot) { return SlotRef::own(slot); };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"addresses"}, {"told"},
             {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate addresses = id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes});
  lit_step::uses(addresses, n);
  PassTemplate make{answers(n) ? "light.answers" : "light.places", gpu::PassKind::Compute, 0, Axis::None, {{own(Told), ReadWrite, cs}}, {}, {}};
  for (auto use : id_step::uses(n)) {
    if (use.slot == own(id_step::kAddresses)) use.slot = own(Addresses);
    make.uses.push_back(use);
  }
  lit_step::uses(make, n);
  for (const U part : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) make.uses.push_back({SlotRef::input(Coarse, 0, part), Read, cs});
  if (answers(n))
    for (const U port : {U(Joins), U(Light)})
      for (const U part : {0u, 1u}) make.uses.push_back({SlotRef::input(port, 0, part), Read, cs});
  for (const U part : {0u, 1u}) make.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
  f.passes = {std::move(addresses), {"clear told", gpu::PassKind::Fill, 0, Axis::None, {{own(Told), Write, copy}}, {}, {}}, std::move(make),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {{own(Told), Read, copy}, {own(Report), Write, copy}}, {}, {}}};
  f.judged = {{"light", {Report}}};
  f.capacities = {"rest"};
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const FrameData& f = data_of(c.frame);
    const Node& n = *c.nodes.front();
    if (s.error = lit_step::refusal(c, f); !s.error.empty()) return s;
    const A head = lit_step::head_words(n) * sizeof(A), by = answers(n) ? 1 : 2;
    SizeContext whole = c;
    whole.width *= U(by), whole.height *= U(by);
    const Sizes view = id_step::sizes(whole);
    if (s.error = view.error; !s.error.empty()) return s;
    const A addresses = view.slots.at(id_step::kAddresses);
    s.slots = {sizeof(StepUniforms), raster_step::records_bytes(f) + lit_step::bytes(f), addresses + head, kTold, kTold, addresses + head};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void cpu(const CpuContext& c) {
  const FrameData& f = data_of(c.frame);
  const Node& n = *c.nodes.front();
  // Of the view itself, whichever of the two this is.
  const U by = answers(n) ? 1 : 2, width = c.width * by, height = c.height * by, k = n.params[Step].u, light = n.params[LitAs].u;
  raster_step::upload(c.frame, k, raster_step::target_of(f, width, height), c.stream[StepRecord], c.stream[Records]);
  if (light != k) raster_step::light_at(c.frame, light, c.stream[StepRecord]);
  lit_step::put(f, k, light, width, c.stream[Records].data() + (c.stream[Records].size() - lit_step::bytes(f)));
}

void record(RecordContext& c) {
  const auto& f = data_of(c.frame);
  const auto pipelines = images_step::of_frame(c, !f.view3d.images.empty());
  switch (c.template_index) {
    case WriteAddresses: return id_step::record_addresses(c, pipelines[0], true);
    case Clear: c.list.fill(c.pass, 0, kTold, 0); return;
    case Say: c.list.copy(c.pass, 0, 0, kTold); return;
    default: break;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes.front();
  const auto at = [&](const SlotRef& slot) { return c.uses[std::size_t(std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot) - c.tmpl.uses.begin())].at(0); };
  const auto coarse = [&](U part) { return at(SlotRef::input(Coarse, 0, part)); };
  const auto out = [&](U part) { return at(SlotRef::output(graph::Port::Main, part)); };
  const auto bytes_of = [&](const SlotRef& slot) {
    const U use = U(std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot) - c.tmpl.uses.begin());
    return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes;
  };
  Push p{};
  p.shaded = e->address(at(SlotRef::own(Addresses))) + lit_step::head_words(n) * sizeof(A), p.told = e->address(at(SlotRef::own(Told)));
  p.coarse_rest = e->address(coarse(SurfacesRest)), p.coarse_k = e->handle(coarse(SurfacesK)), p.coarse_s = e->handle(coarse(SurfacesS)), p.coarse_more = e->handle(coarse(SurfacesMore));
  p.size = c.width | c.height << 16;
  if (answers(n)) {
    p.joins = e->handle(at(SlotRef::input(Joins, 0, 0))), p.joins_rest = e->address(at(SlotRef::input(Joins, 0, 1)));
    p.light_read = e->handle(at(SlotRef::input(Light, 0, 0))), p.light_rest = e->address(at(SlotRef::input(Light, 0, 1)));
    p.light_room = U(bytes_of(SlotRef::input(Light, 0, 1)) / kLightBytes);
    p.answers = e->handle(out(0)), p.answers_rest = e->address(out(1)), p.room = U(bytes_of(SlotRef::output(graph::Port::Main, 1)) / kAnswerBytes);
    static const char* said = std::getenv("PLD_COARSER_CODES");  // the trial's
    p.limit = said ? std::strtof(said, nullptr) : 4.f;
  } else {
    p.light = e->handle(out(0)), p.light_rest = e->address(out(1)), p.room = U(bytes_of(SlotRef::output(graph::Port::Main, 1)) / kLightBytes);
  }
  e->dispatch(pipelines[f.view3d.around.empty() ? 1 : 2], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  U w[kTold / 4]{};
  if (!words.empty() && words[0].size() >= kTold) std::memcpy(w, words[0].data(), kTold);
  Judgement j;
  if (w[0]) j.overflowed(0, w[0]);
  static const bool say = std::getenv("PLD_COARSER_SAY") != nullptr;  // the trial's
  if (say && w[2]) std::fprintf(stderr, "answers asks=%u of=%u known=%u | known tiles=%u of=%u asks=%u | asking tiles=%u of=%u asks=%u | joins=%u narrow=%u nearest=%u limit=%u rough=%u turns=%u leans=%u\n", w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12], w[13], w[14], w[15], w[16]);
  return j;
}

void add(Registry& r, const char* kind, bool worn) {
  using namespace shaders;
  std::string error;
  Implementation i;
  const bool at_places = kind == kLightPlaces;
  i.kind = kind, i.id = worn ? "light.materials" : "light", i.group = "light";
  i.classes = {gpu::DeviceClass::VulkanCore};
  const std::vector<std::string> surfaces = {kSurfacesForm, kDrawnForm}, shares = {kLampSharesForm}, around = {kAroundForm, kKnottedForm};
  i.forms = {at_places ? kLightPlacesForm : kLightAnswersForm, "", {surface_forms(), surfaces, shares, around, {kMirrorForm}, surfaces, shares, around, {kMaterialsForm}, {kSurfacesForm}}};
  if (!at_places) i.forms.inputs.push_back({"surface_joins.v1"}), i.forms.inputs.push_back({kLightPlacesForm});
  auto& x = i.exec;
  const auto addresses = id_step::addresses_pipeline();
  const char* entry = at_places ? "csPlaces2" : "csAnswer";
  x.modules = {addresses.module, worn ? view_coarse_materials() : view_coarse(), worn ? view_coarse_around_materials() : view_coarse_around()};
  x.pipelines = {addresses, gpu::ComputePipelineDesc{x.modules[1], entry, std::string("light.") + entry}, gpu::ComputePipelineDesc{x.modules[2], entry, std::string("light.around.") + entry}};
  const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{view_coarse(), view_coarse_images()}, {view_coarse_around(), view_coarse_around_images()},
      {view_coarse_materials(), view_coarse_materials_images()}, {view_coarse_around_materials(), view_coarse_around_materials_images()}};
  images_step::with_images(x, pairs);
  x.plan = plan;
  x.outputs = [at_places](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * (at_places ? kLightBytes : kAnswerBytes)}}; };
  x.sizes = sizes, x.cpu = cpu, x.record = record, x.judge = judge;
  x.fits = [worn](const FitContext& c) { return c.within(worn ? "surfaces without a package's shader" : "surfaces that wear a package's shader", c.nodes[0]->inputs[lit_step::Materials].empty() == worn, 0); };
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("register_coarse_light: " + error);
}
}  // namespace

void register_coarse_light(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_coarse_light: " + error); };
  const NodeKind* lit = r.kind(kLit);
  if (!lit) throw std::logic_error("register_coarse_light: after register_lit_kind");
  NodeKind k;
  k.id = kLightPlaces, k.stage = Stage::Data;
  k.inputs.assign(lit->inputs.begin(), lit->inputs.begin() + lit_step::Materials);
  k.params = lit->params;
  k.params.resize(LitAs);
  ParamDecl lit_as;
  lit_as.name = "light", lit_as.type = ParamType::U32;
  k.params.push_back(lit_as);
  PortDecl materials, coarse, joins, light;
  materials.name = lit_step::kMaterialsPort, materials.list = true, coarse.name = "coarser", joins.name = "joins", light.name = "light";
  k.inputs.push_back(materials), k.inputs.push_back(coarse);
  k.output = as_port(Coarse);
  k.reuse = Reuse::Frame;
  require(r.add_kind(k, &error));
  k.id = kLightAnswers;
  k.inputs.push_back(joins), k.inputs.push_back(light);
  k.output = as_port(lit_step::Seen);
  require(r.add_kind(std::move(k), &error));
  ensure_surface_forms(r);
  for (const char* kind : {kLightPlaces, kLightAnswers}) {
    add(r, kind, false), add(r, kind, true);
    require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {"light"}, &error));
  }
}

}  // namespace palladion::render::view3d
