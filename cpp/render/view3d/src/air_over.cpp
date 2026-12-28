// engine.air.tiles, engine.air.over and engine.air.before (air_over.h): shaders/regions/air_over.slang and shaders/view3d/air_before.slang.
#include "palladion/render/view3d/air_over.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Motion, Tiles, Bodies, Air = Bodies, Solids, Light, WalkedBodies };  // engine.air.tiles has the first three
enum Param : U { View, Scene, Steps, Margin };
enum Slot : U { Refs, Block, Queue = Block, Report };  // of the one, and of the other
enum TilesPass : U { Copy, TilesViews, Ask };
enum Pass : U { Views, ClearQueue, Place, Pixels, Keep };
enum Pipeline : U { CsRefs, CsPuts, CsTiles, CsPlace = CsTiles, CsOver };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's

struct AirPush {  // shutter.slang's, with AIR_OVER
  Address tables = 0, params = 0, views = 0, lists = 0, kinds = 0;
  U flags = 0, room = 0;
  Address tiles = 0, air = 0, bodies = 0, words = 0, other = 0, queue = 0, knots = 0, asked = 0, solid = 0;
};
static_assert(sizeof(AirPush) == regions::shaders::push::shutter_air_over::g::size && sizeof(AirPush) <= gpu::kPushBytes);
constexpr Address kRecord = 16, kPlace = 256 * kRecord;  // records come by as many as a tile has pixels
constexpr Address kQueueHead = 32, kBodyAt = 16;
constexpr Address kParams = 256;  // of the block, before the air

SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef light(U component) { return SlotRef::input(Light, 0, component); }

struct Size {
  U width, height, tiles, wide, high;  // the picture's, and the views'
  explicit Size(const void* frame) {
    const auto& f = regions::FrameContext::from(frame);
    const U margin = f.producers.shutter ? f.producers.shutter->margin : 0;
    width = f.width(), height = f.height(), wide = width + 2 * margin, high = height + 2 * margin;
    const auto [across, down] = solid_tiles(width, height);
    tiles = across * down;
  }
};
AirShutter air_of(const void* frame) {
  const auto& f = regions::FrameContext::from(frame);
  return {*f.description, {f.width(), f.height(), 0}};
}
std::string mismatch(const SizeContext& c) {
  const Node& n = *c.nodes.front();
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& p = n.params;
  if (!f.producers.shutter || f.producers.shutter->view != f.producers.view || f.producers.view->source != f.description || f.description->view->hash != p[View].hash || f.description->scene3->hash != p[Scene].hash)
    return "the air of a shutter has no prepared data, or another frame's";
  if (f.producers.shutter->margin != p[Margin].u || p[Margin].u % kSolidTile || p[Steps].u != f.producers.view->view3d.steps3d) return "the air of a shutter: the views are others than its data says";
  if (f.description->scene3->densities.empty()) return "the air of a shutter: nothing is in it";
  if (n.inputs[Motion].size() != kViews) return "the air of a shutter lies over two views";
  const U bodies = body_count(*f.description->scene3) * p[Steps].u;
  if (n.inputs[n.kind->id == kAirTiles ? U(Bodies) : U(WalkedBodies)].size() != bodies) return "the air of a shutter takes the walks through its bodies at every step";
  if (Size(c.frame).tiles >= 1u << 24) return "the air of a shutter: the picture is too large";
  return "";
}

UseTemplate use(SlotRef s, gpu::Access a, U stage = gpu::kStageCompute) { return {s, a, stage}; }
PassTemplate compute(const char* name, std::vector<UseTemplate> uses, std::vector<Cost::CountPrice> each = {}, U dispatches = 1) {
  PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, std::move(each), dispatches};
  return p;
}
void add(PassTemplate& p, std::initializer_list<SlotRef> read) {
  for (const SlotRef& s : read) p.uses.push_back(use(s, Read));
}
// The walks, each product once. Whoever asks the air reads them.
void add_bodies(PassTemplate& p, const NodeShape& n, U port) {
  const auto& all = n.inputs[port];
  for (U k = 0; k < all.size(); ++k)
    if (all[k].first_same == k)
      for (const U part : {BodiesWhole, BodiesPlaces}) add(p, {SlotRef::input(port, std::int32_t(k), part)});
}
Address refs_bytes(const Node& n, U port) { return kGivenRef + std::max<Address>(n.inputs[port].size(), 1) * kBodyAt; }

void record_bodies(const Node& node, gpu::Pipeline* puts, gpu::PassEncoder& e, const Named& by, U bodies, Address to) {
  const auto& all = node.inputs[bodies];
  for (U k = 0; k < all.size(); ++k) {
    std::int32_t same = 0;  // what stands still is walked once for both views, and named once (add_bodies)
    while (all[same].node != all[k].node) ++same;
    const OverlayPush p{to + k * kBodyAt, by.address(SlotRef::input(bodies, same, BodiesPlaces)), by.handle(SlotRef::input(bodies, same, BodiesWhole))};
    e.dispatch(puts, &p, sizeof p, 1);
  }
}
// The first view's record, and behind it where the walks are.
void record_views(RecordContext& c, gpu::PassEncoder& e, const Named& by, U bodies, bool lit) {
  const Node& node = *c.nodes.front();
  const Part q = part(0, node.params[Steps].u);
  const Address to = by.address(SlotRef::own(Refs));
  GivenRef r;
  r.at = q.at, r.from = q.begin, r.until = q.end;
  if (lit) {
    r.near = by.handle(moved(0, ViewNear)), r.motion = by.handle(moved(0, ViewMotion));
    r.samples = by.address(light(Store)), r.records = U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + by.use(light(Store))].slot].bytes / 64));
    r.ow = by.handle(light(Ow)), r.s = by.handle(light(S)), r.edge = by.handle(light(Edge));
  }
  put_record(e, c.pipelines[CsRefs], to, r);
  record_bodies(node, c.pipelines[CsPuts], e, by, bodies, to + kGivenRef);
}
// What both kernels that ask the air find where; `block`: the first node's.
AirPush push_of(const Named& by, SlotRef block) {
  AirPush p;
  p.params = by.address(block), p.air = p.params + kParams;
  p.views = by.address(SlotRef::own(Refs)), p.bodies = p.views + kGivenRef;
  p.kinds = by.address(moved(1, ViewKinds)), p.lists = by.if_named(moved(1, ViewLists));
  p.tiles = by.address(SlotRef::input(Tiles, 0, SolidTilesOf));
  return p;
}
const SlotRef kWordsOut = SlotRef::output(graph::Port::Main, 0);

// ---- What the tiles ask for
Fragment plan_tiles(const NodeShape& n) {
  Fragment f;
  f.cpu = true;
  f.slots = {{"views"}, {"block", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
  f.passes.push_back({"air.block", gpu::PassKind::Copy, 0, Axis::None, {use(SlotRef::own(Block), Read, gpu::kStageCopy), use(out(AirBlock), Write, gpu::kStageCopy)}, {}, {}});
  auto views = compute("air.views", {use(SlotRef::own(Refs), Write)}, {}, 2 + U(n.inputs[Bodies].size()));
  add_bodies(views, n, Bodies);
  auto tiles = compute("air.tiles", {use(out(AirAsks), Write), use(out(AirTileWords), Write)}, {{"tiles", Cost::Fs::fs(20'000'000)}});  // provisional, as all of these
  add(tiles, {out(AirBlock), SlotRef::own(Refs), moved(1, ViewKinds), moved(1, ViewLists), SlotRef::input(Tiles, 0, SolidTilesOf)});
  add_bodies(tiles, n, Bodies);
  f.passes.push_back(std::move(views)), f.passes.push_back(std::move(tiles));
  return f;
}
Sizes sizes_tiles(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  s.slots = {refs_bytes(*c.nodes.front(), Bodies), kParams + air_of(c.frame).bytes()};
  s.counts = {{"tiles", Size(c.frame).tiles, std::nullopt}};
  return s;
}
std::vector<std::vector<Address>> outputs_tiles(const SizeContext& c) {
  const Address words = Address(4) * Size(c.frame).tiles;
  const auto& f = regions::FrameContext::from(c.frame);
  return {{words, words, kParams + (f.description->scene3 ? air_of(c.frame).bytes() : 0)}};
}
void upload(const CpuContext& c) {
  const Size size(c.frame);
  const auto& v = *regions::FrameContext::from(c.frame).producers.view;
  Params p = params_of(c.frame, size.wide, size.high, c.nodes.front()->params[Steps].u, {});
  p.far = 0;  // the nearness kept is one over the distance, and is compared with nothing else here
  static_assert(sizeof p <= kParams);
  std::memcpy(c.stream[Block].data(), &p, sizeof p);
  air_of(c.frame).put(v.view3d.air_draw, v.view3d.air_look, 0, c.stream[Block].subspan(kParams));
}
void record_tiles(RecordContext& c) {
  if (c.template_index == Copy) {
    c.list.copy(c.pass, 0, 0, c.sizes.slots[Block]);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (c.template_index == TilesViews) record_views(c, *e, by, Bodies, false);
  else {
    const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
    AirPush p = push_of(by, out(AirBlock));
    p.words = by.address(out(AirTileWords)), p.other = by.address(out(AirAsks));
    const auto [across, down] = solid_tiles(Size(c.frame).width, Size(c.frame).height);
    e->dispatch(c.pipelines[CsTiles], &p, sizeof p, (across + 7) / 8, (down + 7) / 8);
  }
  e->end();
}

// ---- The pixels' knots
// For how many places of 256 records there is room: as many as earlier frames asked for, or at first one for each tile and a half more.
U room_of(const SizeContext& c) { return U(std::clamp<Address>(c.learned[0].value_or(Size(c.frame).tiles * 3 / 2 + 16), 1, (1u << 24) - 1)); }  // the word of a tile has 24 bits for it
Fragment plan(const NodeShape& n) {
  Fragment f;
  f.slots = {{"views"}, {"queue"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const SlotRef refs = SlotRef::own(Refs), queue = SlotRef::own(Queue), block = SlotRef::input(Air, 0, AirBlock), words = SlotRef::output(graph::Port::Main, AirWords);
  const auto lit = [&](PassTemplate& p) { add(p, {moved(0, ViewNear), moved(0, ViewMotion), light(Ow), light(S), light(Edge), light(Store)}); };
  auto views = compute("air.views", {use(refs, Write)}, {}, 2 + U(n.inputs[WalkedBodies].size()));
  lit(views), add_bodies(views, n, WalkedBodies);
  auto place = compute("air.place", {use(words, Write), use(queue, ReadWrite)}, {{"tiles", Cost::Fs::fs(1'000'000)}});
  add(place, {block, SlotRef::input(Air, 0, AirTileWords)});
  auto pixels = compute("air.over", {use(queue, Read, gpu::kStageCompute | gpu::kStageIndirect), use(SlotRef::output(graph::Port::Main, AirKnots), Write)}, {{"pixels", Cost::Fs::fs(300'000)}});
  add(pixels, {words, block, refs, moved(1, ViewKinds), moved(1, ViewLists), SlotRef::input(Tiles, 0, SolidTilesOf)});
  if (!n.inputs[Solids].empty()) add(pixels, {SlotRef::input(Solids, 0, SolidsAsked), SlotRef::input(Solids, 0, SolidsSolid)});
  lit(pixels), add_bodies(pixels, n, WalkedBodies);
  f.passes = {std::move(views), {"air.clear.queue", gpu::PassKind::Fill, 0, Axis::None, {use(queue, Write, gpu::kStageCopy)}, {}, {}}, std::move(place), std::move(pixels),
              {"air.report", gpu::PassKind::Copy, 0, Axis::None, {use(queue, Read, gpu::kStageCopy), use(SlotRef::own(Report), Write, gpu::kStageCopy)}, {}, {}}};
  f.judged = {{"air", {Report}}};
  f.capacities = {"records"};
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const Size size(c.frame);
  s.slots = {refs_bytes(*c.nodes.front(), WalkedBodies), kQueueHead + Address(4) * size.tiles, kQueueHead};
  if (const Address most = kPlace * room_of(c); c.slot_bytes_limit && most > c.slot_bytes_limit)
    s.error = "the air over a shutter needs " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  s.counts = {{"tiles", size.tiles, std::nullopt}, {"pixels", Address(size.width) * size.height, std::nullopt}};
  return s;
}
std::vector<std::vector<Address>> outputs(const SizeContext& c) { return {{Address(4) * Size(c.frame).tiles, kPlace * room_of(c)}}; }
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, 5> head{};
  if (!words.empty() && words[0].size() >= sizeof head) std::memcpy(head.data(), words[0].data(), sizeof head);
  if (!head[3]) j.exceeded("invalid report of the air over a shutter", 0, 1);
  else if (head[4] > head[3]) j.overflowed(0, head[4]);
  else j.needed(0, head[4]);
  return j;
}
void record(RecordContext& c) {
  const Pass pass = Pass(c.template_index);
  if (pass == ClearQueue) {
    c.list.fill(c.pass, 0, kQueueHead, 0);
    return;
  }
  if (pass == Keep) {
    c.list.copy(c.pass, 0, 0, kQueueHead);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == Views) {
    record_views(c, *e, by, WalkedBodies, true);
    e->end();
    return;
  }
  const SlotRef block = SlotRef::input(Air, 0, AirBlock);
  const U room = U(c.sizes.output_bytes[0][AirKnots] / kPlace);  // what an attempt was given
  if (pass == Place) {
    AirPush p;
    p.params = by.address(block), p.room = room;
    p.words = by.address(SlotRef::output(graph::Port::Main, AirWords)), p.other = by.address(SlotRef::input(Air, 0, AirTileWords)), p.queue = by.address(SlotRef::own(Queue));
    e->dispatch(c.pipelines[CsPlace], &p, sizeof p, (Size(c.frame).tiles + 63) / 64);
  } else {
    AirPush p = push_of(by, block);
    p.room = room;
    p.words = by.address(SlotRef::output(graph::Port::Main, AirWords)), p.knots = by.address(SlotRef::output(graph::Port::Main, AirKnots)), p.queue = by.address(SlotRef::own(Queue));
    p.asked = by.if_named(SlotRef::input(Solids, 0, SolidsAsked)), p.solid = by.if_named(SlotRef::input(Solids, 0, SolidsSolid));
    e->dispatchIndirect(c.pipelines[CsOver], &p, sizeof p, by.use(SlotRef::own(Queue)), 0);
  }
  e->end();
}
// ---- The air up to the picture's own distance. A body has the very same walk here as it has for the view behind it.
enum BeforePort : U { Picture, InAir, Walks };
struct BeforePush {
  Address air = 0, bodies = 0;
  U shown = 0, pictures = 0;
  Address quarters = 0;
  Address from[kLineParts + 2]{}, to[kLineParts + 2]{};
};
static_assert(kLinePictures <= kLineParts + 2);
static_assert(sizeof(BeforePush) == shaders::push::air_before::g::size && sizeof(BeforePush) <= gpu::kPushBytes);
SlotRef picture(U k) { return SlotRef::input(Picture, 0, k); }
SlotRef seen(U k) { return SlotRef::output(graph::Port::Main, k); }
Fragment plan_before(const NodeShape& n) {
  Fragment f;
  auto pixels = compute("air.before", {use(SlotRef::input(InAir, 0, AirBlock), Read), use(picture(kLinePictures), Read)}, {{"pixels", Cost::Fs::fs(300'000)}});
  for (U k = 0; k < kLinePictures; ++k) {
    pixels.uses.push_back(use(picture(k), Read));
    pixels.uses.push_back(use(seen(k), Write));
  }
  if (!n.inputs[Walks].empty()) {
    f.slots = {{"walks"}};
    auto walks = compute("air.walks", {use(SlotRef::own(Refs), Write)}, {}, U(n.inputs[Walks].size()));
    add_bodies(walks, n, Walks);
    f.passes.push_back(std::move(walks));
    add(pixels, {SlotRef::own(Refs)});
    add_bodies(pixels, n, Walks);
  }
  f.passes.push_back(std::move(pixels));
  return f;
}
Sizes sizes_before(const SizeContext& c) {
  Sizes s;
  const auto& n = *c.nodes.front();
  const auto& d = *regions::FrameContext::from(c.frame).description;
  if (n.inputs[Walks].size() != body_count(*d.scene3) * scene::scene3_steps(d)) s.error = "the air before a picture takes the walks of every step";
  if (!n.inputs[Walks].empty()) s.slots = {n.inputs[Walks].size() * kBodyAt};
  s.counts = {{"pixels", Address(c.width) * c.height, std::nullopt}};
  return s;
}
void record_before(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const Node& n = *c.nodes.front();
  const bool walks = !n.inputs[Walks].empty();
  if (walks && !c.template_index) record_bodies(n, c.pipelines[0], *e, by, Walks, by.address(SlotRef::own(Refs)));
  else {
    BeforePush p;
    p.air = by.address(SlotRef::input(InAir, 0, AirBlock)) + kParams;
    if (walks) p.bodies = by.address(SlotRef::own(Refs));
    p.quarters = by.handle(picture(kLinePictures)), p.shown = n.params[2].u, p.pictures = kLinePictures;
    for (U k = 0; k < p.pictures; ++k) p.from[k] = by.handle(picture(k)), p.to[k] = by.handle(seen(k));
    e->dispatch(c.pipelines[walks ? 2 : 1], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  }
  e->end();
}
}  // namespace

void ensure_air_forms(Registry& r) {
  if (r.form(kAirTilesForm)) return;
  std::string error;
  const auto bytes = [](const char* name, U record, const char* defined_by = "") { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record, gpu::Memory::Scratch, defined_by}; };
  if (!r.add_form({kAirTilesForm, {bytes("asks", 4), bytes("words", 4), bytes("air", 16)}, ""}, &error) ||
      !r.add_form({kAirOverForm, {bytes("words", 4), bytes("knots", U(kRecord), "words")}, ""}, &error))
    throw std::logic_error("ensure_air_forms: " + error);
  ensure_lines_drawn_form(r);
  auto pictures = r.form(kLinesDrawnForm)->components;
  for (U q = 0; q < kLineParts; ++q) pictures[q].format = gpu::Format::RGBA32Uint, pictures[q].defined_by = "more";
  if (!r.add_form({kAirBeforeForm, std::move(pictures), ""}, &error)) throw std::logic_error("ensure_air_forms: " + error);
}

void register_air_over(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_air_over: " + error); };
  if (!r.form(kSolidsForm) || !r.form(kBodiesForm)) throw std::logic_error("register_air_over: after register_solids and the bodies");
  const auto param = [](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    return p;
  };
  const auto port = [](const char* name, bool list, Structure of = Structure::PerPixel) {
    PortDecl p;
    p.name = name, p.structure = of, p.list = list;
    return p;
  };
  const auto module = regions::shaders::shutter_air_over();
  for (const bool pixels : {false, true}) {
    NodeKind k;
    k.id = pixels ? kAirOver : kAirTiles;
    k.stage = Stage::Data;
    k.inputs = {port("motion", true), port("tiles", false, Structure::Records)};
    if (pixels) k.inputs.insert(k.inputs.end(), {port("air", false, Structure::Records), port("solids", true, Structure::Records), port("light", false)});
    k.inputs.push_back(port(kBodiesPort, true));
    k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("steps", ParamType::U32), param("margin", ParamType::U32)};
    k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
    k.reuse = Reuse::Frame;
    const std::string id = k.id;
    require(r.add_kind(std::move(k), &error));
    Implementation i;
    i.kind = i.id = i.group = id;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {pixels ? kAirOverForm : kAirTilesForm, "", {{kShutterForm}, {kSolidTilesForm}}};
    if (pixels) i.forms.inputs.insert(i.forms.inputs.end(), {{kAirTilesForm}, {kSolidsForm}, {kStoredView}});
    i.forms.inputs.push_back({kBodiesForm});
    i.exec.modules = {module};
    for (const char* entry : pixels ? std::vector{"csRefs", "csOverlays", "csAirPlace", "csAirOver"} : std::vector{"csRefs", "csOverlays", "csAirTiles"})
      i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("air.") + entry});
    i.exec.plan = [pixels](std::span<const NodeShape> nodes, const PlanContext&) { return pixels ? plan(nodes.front()) : plan_tiles(nodes.front()); };
    i.exec.sizes = pixels ? sizes : sizes_tiles;
    i.exec.outputs = pixels ? outputs : outputs_tiles;
    if (pixels) i.exec.judge = judge;
    else i.exec.cpu = upload;
    i.exec.record = pixels ? record : record_tiles;
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
  }
  NodeKind k;
  k.id = kAirBefore;
  k.stage = Stage::Data;
  k.inputs = {port("picture", false), port("air", false, Structure::Records), port(kBodiesPort, true)};
  k.params = r.kind(kLinesDrawn)->params;
  k.output = r.kind(kLinesDrawn)->output;
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = i.id = i.group = kAirBefore;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kAirBeforeForm, "", {{kLinesToAirForm}, {kAirTilesForm}, {kBodiesForm}}};
  const auto before = shaders::air_before();
  i.exec.modules = {module, before};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csOverlays", "air.csOverlays"}};
  for (bool bodies : {false, true}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{before, "csBefore", bodies ? "air.before.bodies" : "air.before", false, {{"kAirBodies", bodies}}});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan_before(nodes.front()); };
  i.exec.sizes = sizes_before;
  i.exec.record = record_before;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kAirBefore, gpu::DeviceClass::VulkanCore, {kAirBefore}, &error));
}

}  // namespace palladion::render::view3d
