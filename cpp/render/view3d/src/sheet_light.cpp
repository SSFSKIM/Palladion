// engine.sheet_light.paper: what the light at places on sheets makes of matte paper (shaders/view3d/sheet_light.slang).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "lit_step.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/card_pictures.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

enum : U { Places, Shares };            // ports
enum : U { PView, PScene, PLight, PExpected };
enum : U { Values, Row, Said, Report };  // own slots
enum : U { Clear, Paper, Say };         // passes
enum : U { UValues, URow, UPlaces, UPaper, USaid, UShares };
constexpr A kSaid = 8;
struct Frame {
  float env[4], eye[4];
};
struct Push {
  A frame, places, to, said;
  U room, pad = 0;
};
static_assert(sizeof(Push) == shaders::push::sheet_light::g::size);

const FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("sheet_light: the frame context holds no view");
  return *view;
}
A room_of(const SizeContext& c) { return (std::max<A>(c.learned[0].value_or(c.nodes[0]->params[PExpected].u), 1) + 63) / 64 * 64; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, args = gpu::kStageIndirect;
  Fragment f;
  f.cpu = true;
  f.slots = {{"lamps", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"lit", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"said"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  PassTemplate light{"sheet_light.paper", gpu::PassKind::Compute, 0, Axis::None,
                     {{SlotRef::own(Values), Read, cs}, {SlotRef::own(Row), Read, cs}, {SlotRef::input(Places), Read, cs | args}, {SlotRef::output(), Write, cs}, {SlotRef::own(Said), ReadWrite, cs}}, {}, {}, Row};
  for (U k = 0; k < nodes[0].inputs[Shares].size(); ++k) light.uses.push_back({SlotRef::input(Shares, std::int32_t(k)), Read, cs});
  f.passes = {{"sheet_light.paper.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Said), Write, copy}}, {}, {}}, std::move(light), {"sheet_light.paper.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Said), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}};
  f.judged = {{"sheet_light.paper", {Report}}};
  f.capacities = {"places"};
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.slots = {lit_step::bytes(view_of(c.frame)), sizeof(Frame) + lit_step::kLitWords * sizeof(A), kSaid, kSaid};
  return s;
}
void upload(const CpuContext& c) {
  const FrameData& f = view_of(c.frame);
  const U light = c.nodes[0]->params[PLight].u;
  lit_step::put(f, light, light, f.width, c.stream[Values].data());
}
void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, kSaid, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, kSaid));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const FrameData& f = view_of(c.frame);
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording has stopped
  const Node& n = *c.nodes[0];
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const U light = n.params[PLight].u;
  const auto& cameras = f.source->view->steps;
  const SurfaceCamera eye = surface_camera(cameras[std::min<std::size_t>(light, cameras.size() - 1)], f.width, f.height);
  Frame to{};
  std::copy_n(f.view3d.steps.at(light).env, 3, to.env);
  std::copy_n(eye.perspective != 0 ? eye.origin : eye.ahead, 3, to.eye), to.eye[3] = eye.perspective;
  if (eye.perspective == 0) {
    const float size = std::hypot(to.eye[0], to.eye[1], to.eye[2]);
    for (int a = 0; a < 3; ++a) to.eye[a] /= size;
  }
  std::vector<A> shares;
  for (U k = 0; k < n.inputs[Shares].size(); ++k) shares.push_back(address(UShares + k));
  const std::vector<A> lit = lit_step::head_of_places(f, address(UValues), shares);
  std::memcpy(row.bytes.data(), &to, sizeof to);
  std::memcpy(row.bytes.data() + sizeof to, lit.data(), lit.size() * sizeof(A));
  const Push p{row.address, address(UPlaces), address(UPaper), address(USaid), U(c.sizes.output_bytes[0][0] / 16)};
  e->dispatchIndirect(c.pipelines[0], &p, sizeof p, c.uses[UPlaces][0], 0);
  e->end();
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  U said[2];
  std::memcpy(said, words[0].data(), sizeof said);
  Judgement j;
  said[0] > said[1] ? j.overflowed(0, said[0]) : j.needed(0, said[0]);
  return j;
}

}  // namespace

NodeRef add_sheet_paper(GraphBuilder& b, const scene::FrameDescription& d, NodeRef places, std::span<const NodeRef> shares, U light, U expected) {
  std::vector<Input> arrives;
  for (const NodeRef n : shares) arrives.push_back(Input::of(n));
  return b.add(kSheetPaper, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(light), Value::u32(expected)}, {{Input::of(places)}, std::move(arrives)});
}

void register_sheet_paper(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sheet_paper: " + error); };
  NodeKind k;
  k.id = kSheetPaper;
  k.stage = Stage::Data;
  PortDecl places, shares;
  places.name = "places", places.structure = Structure::Records;
  shares.name = "shares", shares.structure = Structure::Records, shares.list = true;
  k.inputs = {places, shares};
  for (const auto& [name, type] : {std::pair{"view", ParamType::Hash}, {"scene", ParamType::Hash}, {"light", ParamType::U32}, {"expected", ParamType::U32}}) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  }
  k.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  k.reuse = Reuse::Frame;  // read by the places' own numbers
  require(r.add_kind(std::move(k), &error));
  Component sent;
  sent.name = "sent", sent.kind = gpu::SlotKind::Bytes, sent.record_bytes = 16;
  require(r.add_form({.id = kSheetPaperForm, .components = {sent}, .rounding = "", .lies_as_inputs = true}, &error));
  Implementation i;
  i.kind = kSheetPaper;
  i.id = "lamps";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kSheetPaperForm, "", {{kLightPlacesForm}, {kPlacedLightForm}}};
  auto& x = i.exec;
  x.modules = {shaders::sheet_light()};
  x.pipelines = {gpu::ComputePipelineDesc{x.modules[0], "csPaper", "sheet_light.csPaper"}};
  x.plan = plan, x.sizes = sizes, x.cpu = upload, x.record = record, x.judge = judge;
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{16 * room_of(c)}}; };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kSheetPaper, gpu::DeviceClass::VulkanCore, {"lamps"}, &error));
}

}  // namespace palladion::render::view3d
