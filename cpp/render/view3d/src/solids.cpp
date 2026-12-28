// engine.solids.tiles and engine.solids (solids.h). shaders/regions/solids.slang has the kernels, a part of the shutter's.
#include "palladion/render/view3d/solids.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Motion, Seen, Tiles, Layer, Readers };  // engine.solids.tiles has the first two alone
enum Param : U { View, Scene, Steps, Margin };
enum Slot : U { Refs, Moves, Spans, Queue = Moves, Report };  // of the one, and of the other
enum TilesPass : U { Copy, TilesViews, OfViews, Reach };
enum Pass : U { Views, ClearAsked, ClearQueue, Gather, Pixels, Keep };
enum Pipeline : U { CsRefs, CsSpans, CsReach, CsGather = CsSpans, CsSolids };

struct SolidsPush {  // shutter.slang's, with SOLIDS
  Address tables = 0, params = 0, views = 0, lists = 0, kinds = 0, draws[2]{}, chunks = 0;
  float scale = 0;
  U flags = 0;
  Address spans = 0, tiles = 0, asked = 0, reader = 0, queue = 0, solid = 0, veil = 0;
};
static_assert(sizeof(SolidsPush) == regions::shaders::push::shutter_solids::g::size && sizeof(SolidsPush) == regions::shaders::push::shutter_posed_solids::g::size && sizeof(SolidsPush) <= gpu::kPushBytes);
struct SolidTile { float least, most, farthest; U veiled; float lean; };
constexpr Address kPixels = Address(kSolidTile) * kSolidTile, kAskedBytes = 12, kSolidBytes = 32, kVeilBytes = 16;  // SolidAsked, SolidPixel, VeilPixel
constexpr U kRoomAt = 12;  // of the flags, from there on for how many tiles there is room
// A view's surfaces, behind the GivenRefs.
struct SolidsRef {
  Address rest = 0, pad = 0;
  SurfaceCamera camera{};
  Address k = 0, s = 0, more = 0, end = 0;
};
static_assert(sizeof(SolidsRef) == 112);
// Where they begin: behind the views' own, and with one view behind the PosedRefs too, as shutter.slang's kViewRefs.
constexpr Address solids_at(bool middle) { return (middle ? kViews + 2 : kViews) * kGivenRef; }
inline constexpr Address kRefs = solids_at(true) + kViews * sizeof(SolidsRef);
inline constexpr U kParallel = 256, kBehind = 512, kFirst = 2048;  // of the flags
inline constexpr Address kQueueHead = 16;  // a dispatch, and the room

// Of one view in the middle of the shutter, or of two; and how many surfaces the node is given: a view's each, and of the one what lies behind its nearest too.
bool middle_of(const Node& n) { return n.params[Steps].u == 3; }
U views_of(const Node& n) { return middle_of(n) ? 1 : kViews; }
SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef seen(U view, U component) { return SlotRef::input(Seen, std::int32_t(view), component); }
constexpr U kOfSurfaces[] = {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest};
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }

// The motions of the views' draws lie behind the Params, each view's at a place of its own, and then whose a triangle is.
constexpr Address aligned(Address n) { return (n + 255) / 256 * 256; }
struct Places { Address of[kViews], chunks, all; };
Places places_of(const ShutterData& data) {
  Places p{{aligned(sizeof(Params))}, 0, 0};
  p.of[1] = p.of[0] + aligned(motion_bytes(data, 0));
  p.chunks = p.of[1] + (data.view->view3d.steps3d == 3 ? 0 : aligned(motion_bytes(data, 1)));
  p.all = p.chunks + aligned((2 + Address(data.view->triangle_ids().chunks)) * 4);
  return p;
}
struct Size {
  U width, height, tiles;  // the picture's
  U wide, high;            // the views'
  explicit Size(const void* frame) {
    const auto& f = regions::FrameContext::from(frame);
    const U margin = f.producers.shutter ? f.producers.shutter->margin : 0;
    width = f.width(), height = f.height(), wide = width + 2 * margin, high = height + 2 * margin;
    const auto [across, down] = solid_tiles(width, height);
    tiles = across * down;
  }
};

std::string mismatch(const SizeContext& c) {
  const Node& n = *c.nodes.front();
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& p = n.params;
  if (!f.producers.shutter || f.producers.shutter->view != f.producers.view || f.producers.view->source != f.description || f.description->view->hash != p[View].hash || f.description->scene3->hash != p[Scene].hash)
    return "a frame's solid things have no prepared data, or another frame's";
  if (f.producers.shutter->margin != p[Margin].u || p[Margin].u % kSolidTile || p[Steps].u != f.producers.view->view3d.steps3d) return "a frame's solid things: the views are others than its data says";
  const U views = views_of(n);
  if (n.inputs[Motion].size() != views || n.inputs[Seen].size() < views || n.inputs[Seen].size() > kViews) return "a frame's solid things are looked up in each of its views";
  if (Size(c.frame).tiles >= 1u << (32 - kRoomAt)) return "a frame's solid things: the picture is too large";
  if (n.inputs.size() > Layer && n.inputs[Layer].size() != (has_layer(c.frame) ? views : 0)) return "a frame's solid things: a transparent layer for each of the views where the frame has any";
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

// ---- A tile's answer
Fragment plan_tiles(const NodeShape& node) {
  const U views_seen = U(node.inputs[Seen].size()), last = U(node.inputs[Motion].size()) - 1;
  Fragment f;
  f.cpu = true;
  f.slots = {{"views"}, {"moves", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"spans"}};
  const SlotRef moves = SlotRef::output(graph::Port::Main, SolidMoves), tiles = SlotRef::output(graph::Port::Main, SolidTilesOf), refs = SlotRef::own(Refs), spans = SlotRef::own(Spans);
  f.passes.push_back({"solids.moves", gpu::PassKind::Copy, 0, Axis::None, {use(SlotRef::own(Moves), Read, gpu::kStageCopy), use(moves, Write, gpu::kStageCopy)}, {}, {}});
  auto views = compute("solids.views", {use(refs, Write)}, {}, 3 * kViews);
  auto of = compute("solids.spans", {use(spans, Write)}, {{"view pixels", Cost::Fs::fs(20'000)}});  // provisional, as all of these
  auto reach = compute("solids.reach", {use(tiles, Write)}, {{"tiles", Cost::Fs::fs(20'000'000)}});
  for (PassTemplate* p : {&views, &of})
    for (U v = 0; v < views_seen; ++v)
      for (const U k : kOfSurfaces) add(*p, {seen(v, k)});
  for (PassTemplate* p : {&of, &reach}) add(*p, {moves, refs, moved(last, ViewKinds)});
  add(reach, {spans, moved(last, ViewLists)});
  f.passes.push_back(std::move(views)), f.passes.push_back(std::move(of)), f.passes.push_back(std::move(reach));
  return f;
}
Sizes sizes_tiles(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const Size size(c.frame);
  s.slots = {kRefs, places_of(*regions::FrameContext::from(c.frame).producers.shutter).all, Address(16) * c.nodes.front()->inputs[Seen].size() * tiles(size.wide) * tiles(size.high)};
  s.counts = {{"view pixels", Address(c.nodes.front()->inputs[Seen].size()) * size.wide * size.high, std::nullopt}, {"tiles", size.tiles, std::nullopt}};
  return s;
}
std::vector<std::vector<Address>> outputs_tiles(const SizeContext& c) {
  const auto& shutter = regions::FrameContext::from(c.frame).producers.shutter;
  return {{sizeof(SolidTile) * Address(Size(c.frame).tiles), shutter ? places_of(*shutter).all : 256}};
}
void upload(const CpuContext& c) {
  const ShutterData& data = *regions::FrameContext::from(c.frame).producers.shutter;
  const Size size(c.frame);
  const Places places = places_of(data);
  Params p = params_of(c.frame, size.wide, size.high, c.nodes.front()->params[Steps].u, {});
  // As the lookup has it: the nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (has_layer(c.frame)) p.flags |= kLayered;
  else p.far = 0;
  std::memcpy(c.stream[Moves].data(), &p, sizeof p);
  for (U v = 0; v < views_of(*c.nodes.front()); ++v) put_motions(data, v, {size.wide, size.high}, c.stream[Moves].subspan(places.of[v]));
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Moves].data() + places.chunks, chunks.data(), chunks.size() * sizeof(U));
}
// What all the kernels find where; `moves` the first node's.
SolidsPush push_of(const RecordContext& c, const Named& by, SlotRef moves) {
  SolidsPush p;
  const auto& f = regions::FrameContext::from(c.frame);
  const Places places = places_of(*f.producers.shutter);
  const Node& node = *c.nodes.front();
  const U views = views_of(node), last = views - 1;
  p.params = by.if_named(moves);
  for (U v = 0; p.params && v < views; ++v) p.draws[v] = p.params + places.of[v];
  if (p.params) p.chunks = p.params + places.chunks;
  p.views = by.if_named(SlotRef::own(Refs)), p.lists = by.if_named(moved(last, ViewLists)), p.kinds = by.if_named(moved(last, ViewKinds));
  p.scale = part(0, node.params[Steps].u).scale;  // both views'
  if (node.inputs[Seen].size() > views) p.flags |= kBehind;
  if (camera_of(c.frame, 0).projection != schema::Projection::Perspective) p.flags |= kParallel;
  if (has_layer(c.frame)) p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
  return p;
}
// The views' records, of which the first node reads no pictures of theirs.
void record_views(RecordContext& c, gpu::PassEncoder& e, const Named& by, bool pictures) {
  const Size size(c.frame);
  const Node& node = *c.nodes.front();
  const U steps = node.params[Steps].u, margin = regions::FrameContext::from(c.frame).producers.shutter->margin;
  const Address to = by.address(SlotRef::own(Refs));
  const U views = views_of(node);
  for (U v = 0; v < views; ++v) {
    const Part q = part(v, steps);
    GivenRef r;
    r.at = q.at, r.from = q.begin, r.until = q.end, r.index = v;
    if (pictures) r.near = by.handle(moved(v, ViewNear)), r.motion = by.handle(moved(v, ViewMotion));
    if (pictures && !node.inputs[Layer].empty())
      r.layered = 1, r.glass_motion = by.handle(moved(v, ViewGlass)), r.glass_near = by.handle(layer(v, GlassNear)), r.glass = by.handle(layer(v, GlassLight)), r.display = by.handle(layer(v, GlassDisplay));
    put_record(e, c.pipelines[CsRefs], to + v * kGivenRef, r);
  }
  if (pictures && middle_of(node)) {
    PosedRef r;
    const Address lists = by.address(moved(0, ViewLists)), all = Address(tiles(size.wide)) * tiles(size.high);
    r.posed = by.address(SlotRef::input(Tiles, 0, SolidMoves)) + places_of(*regions::FrameContext::from(c.frame).producers.shutter).of[0];
    r.shown = by.handle(moved(0, ViewNear)), r.blocks = lists + 5 * kThings * all;
    if (!regions::FrameContext::from(c.frame).producers.shutter->changing.empty()) r.ways = lists + kAllThings * all;
    put_record(e, c.pipelines[CsRefs], to + kViews * kGivenRef, r);
  }
  for (U v = 0; v < node.inputs[Seen].size(); ++v) {
    const Part q = part(v < views ? v : 0, steps);
    SolidsRef of;
    of.rest = by.address(seen(v, SurfacesRest)), of.camera = surface_camera(camera_of(c.frame, q.step), size.width, size.height, margin);
    of.k = by.handle(seen(v, SurfacesK)), of.s = by.handle(seen(v, SurfacesS)), of.more = by.handle(seen(v, SurfacesMore));
    put_record(e, c.pipelines[CsRefs], to + solids_at(middle_of(node)) + v * sizeof(SolidsRef), of);
  }
}
void record_tiles(RecordContext& c) {
  const Size size(c.frame);
  if (c.template_index == Copy) {
    c.list.copy(c.pass, 0, 0, c.sizes.slots[Moves]);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (c.template_index == TilesViews) {
    record_views(c, *e, by, false);
  } else {
    SolidsPush p = push_of(c, by, SlotRef::output(graph::Port::Main, SolidMoves));
    p.spans = by.address(SlotRef::own(Spans)), p.tiles = by.if_named(SlotRef::output(graph::Port::Main, SolidTilesOf));
    const auto [across, down] = solid_tiles(size.width, size.height);
    if (c.template_index == OfViews) e->dispatch(c.pipelines[CsSpans], &p, sizeof p, tiles(size.wide), tiles(size.high), U(c.nodes.front()->inputs[Seen].size()));
    else e->dispatch(c.pipelines[CsReach], &p, sizeof p, (across + 7) / 8, (down + 7) / 8);
  }
  e->end();
}

// ---- The pixels' own
// For how many of the picture's tiles there is room: as many as earlier frames asked for, or at first a quarter.
U room_of(const SizeContext& c) {
  const U tiles = Size(c.frame).tiles;
  return U(std::clamp<Address>(c.learned[0].value_or(std::max(tiles / 4, 48u)), 1, tiles));
}
Fragment plan(const NodeShape& node) {
  Fragment f;
  f.slots = {{"views"}, {"queue"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const SlotRef refs = SlotRef::own(Refs), queue = SlotRef::own(Queue), moves = SlotRef::input(Tiles, 0, SolidMoves), asked = SlotRef::output(graph::Port::Main, SolidsAsked);
  const U readers = U(node.inputs[Readers].size());
  const U motions = U(node.inputs[Motion].size()), layers = U(node.inputs[Layer].size());
  const auto pictures = [&](PassTemplate& p) {
    for (U v = 0; v < node.inputs[Seen].size(); ++v)
      for (const U k : kOfSurfaces) add(p, {seen(v, k)});
    for (U v = 0; v < motions; ++v) {
      add(p, {moved(v, ViewNear), moved(v, ViewMotion)});
      if (v < layers) add(p, {moved(v, ViewGlass), layer(v, GlassNear), layer(v, GlassLight), layer(v, GlassDisplay)});
    }
  };
  auto views = compute("solids.views", {use(refs, Write)}, {}, 3 * kViews);
  pictures(views);
  if (motions == 1) add(views, {moves, moved(0, ViewLists)});  // where the one's things are
  const auto fill = [](const char* name, SlotRef s) { return PassTemplate{name, gpu::PassKind::Fill, 0, Axis::None, {use(s, Write, gpu::kStageCopy)}, {}, {}}; };
  auto gather = compute("solids.gather", {use(asked, ReadWrite), use(queue, ReadWrite)}, {{"tiles", Cost::Fs::fs(1'000'000)}}, readers);
  add(gather, {moves, SlotRef::input(Tiles, 0, SolidTilesOf)});
  for (U k = 0; k < readers; ++k) add(gather, {SlotRef::input(Readers, std::int32_t(k), 0)});
  auto pixels = compute("solids.pixels", {use(queue, Read, gpu::kStageCompute | gpu::kStageIndirect), use(SlotRef::output(graph::Port::Main, SolidsSolid), Write), use(SlotRef::output(graph::Port::Main, SolidsVeil), Write)},
                        {{"pixels", Cost::Fs::fs(300'000)}});
  add(pixels, {asked, moves, refs, moved(motions - 1, ViewLists), moved(motions - 1, ViewKinds)});
  pictures(pixels);
  f.passes = {std::move(views), fill("solids.clear.asked", asked), fill("solids.clear.queue", queue), std::move(gather), std::move(pixels),
              {"solids.report", gpu::PassKind::Copy, 0, Axis::None, {use(queue, Read, gpu::kStageCopy), use(SlotRef::own(Report), Write, gpu::kStageCopy)}, {}, {}}};
  f.judged = {{"solids", {Report}}};
  f.capacities = {"tiles"};
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const Size size(c.frame);
  s.slots = {kRefs, kQueueHead + Address(4) * size.tiles, kQueueHead};
  if (const Address most = kPixels * kSolidBytes * room_of(c); c.slot_bytes_limit && most > c.slot_bytes_limit)
    s.error = "what stands at a frame's pixels needs " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  s.counts = {{"tiles", Address(size.tiles) * c.nodes.front()->inputs[Readers].size(), std::nullopt}, {"pixels", Address(size.width) * size.height, std::nullopt}};
  return s;
}
std::vector<std::vector<Address>> outputs(const SizeContext& c) {
  const Address pixels = kPixels * room_of(c);
  const auto& scene = regions::FrameContext::from(c.frame).description->scene3;
  return {{kAskedBytes * Size(c.frame).tiles, kSolidBytes * pixels, scene && has_layer(c.frame) ? kVeilBytes * pixels : kVeilBytes}};
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, 4> head{};
  if (!words.empty() && words[0].size() >= sizeof head) std::memcpy(head.data(), words[0].data(), sizeof head);
  if (!head[3]) j.exceeded("invalid report of what stands at a frame's pixels", 0, 1);
  else if (head[0] > head[3]) j.overflowed(0, head[0]);
  else j.needed(0, head[0]);
  return j;
}
void record(RecordContext& c) {
  const Pass pass = Pass(c.template_index);
  const Size size(c.frame);
  if (pass == ClearAsked || pass == ClearQueue) {
    c.list.fill(c.pass, 0, pass == ClearAsked ? c.sizes.output_bytes[0][SolidsAsked] : kQueueHead, 0);
    return;
  }
  if (pass == Keep) {
    c.list.copy(c.pass, 0, 0, kQueueHead);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const Node& node = *c.nodes.front();
  if (pass == Views) {
    record_views(c, *e, by, true);
    e->end();
    return;
  }
  const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
  SolidsPush p = push_of(c, by, SlotRef::input(Tiles, 0, SolidMoves));
  p.asked = by.address(out(SolidsAsked)), p.queue = by.address(SlotRef::own(Queue));
  p.flags |= U(c.sizes.output_bytes[0][SolidsSolid] / (kPixels * kSolidBytes)) << kRoomAt;  // what an attempt was given
  if (pass == Gather) {
    p.tiles = by.address(SlotRef::input(Tiles, 0, SolidTilesOf));
    for (U k = 0; k < node.inputs[Readers].size(); ++k) {
      p.reader = by.address(SlotRef::input(Readers, std::int32_t(k), 0));
      p.flags = k ? p.flags & ~kFirst : p.flags | kFirst;
      e->dispatch(c.pipelines[CsGather], &p, sizeof p, (size.tiles + 63) / 64);
    }
  } else {
    p.solid = by.address(out(SolidsSolid)), p.veil = by.address(out(SolidsVeil));
    e->dispatchIndirect(c.pipelines[CsSolids], &p, sizeof p, by.use(SlotRef::own(Queue)), 0);
  }
  e->end();
}
}  // namespace

void ensure_solids_forms(Registry& r) {
  if (r.form(kSolidsForm)) return;
  const auto bytes = [](const char* name, U record, const char* defined_by = "") { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record, gpu::Memory::Scratch, defined_by}; };
  std::string error;
  if (!r.add_form({kSolidTilesForm, {bytes("tiles", sizeof(SolidTile)), bytes("moves", 16)}, ""}, &error) ||
      !r.add_form({kSolidsForm, {bytes("asked", kAskedBytes), bytes("solid", kSolidBytes, "asked"), bytes("veil", kVeilBytes, "asked")}, ""}, &error))
    throw std::logic_error("the forms of what solid stands at a pixel: " + error);
}

void register_solids(Registry& r, std::vector<std::string> readers, bool middle) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_solids: " + error); };
  ensure_surface_forms(r), ensure_solids_forms(r);
  if (!r.form(kGlassForm)) throw std::logic_error("register_solids: after register_shutter_lookup");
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
  for (const bool pixels : {false, true}) {
    NodeKind k;
    k.id = pixels ? kSolids : kSolidTiles;
    k.stage = Stage::Data;
    k.inputs = {port("motion", true), port("seen", true)};
    k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("steps", ParamType::U32), param("margin", ParamType::U32)};
    k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
    if (pixels) k.inputs.insert(k.inputs.end(), {port("tiles", false, Structure::Records), port("glass", true), port("asked", true, Structure::Records)});
    k.reuse = Reuse::Frame;
    const std::string id = k.id;
    require(r.add_kind(std::move(k), &error));
    for (const bool one : {false, true}) {  // from one view in the middle of the shutter
      if (one && !middle) break;
      Implementation i;
      i.kind = i.group = id, i.id = id + (one ? ".middle" : "");
      i.classes = {gpu::DeviceClass::VulkanCore};
      i.forms = {pixels ? kSolidsForm : kSolidTilesForm, "", {{kShutterForm}, {kSurfacesForm, kDrawnForm}}};
      if (pixels) i.forms.inputs.insert(i.forms.inputs.end(), {{kSolidTilesForm}, {kGlassForm}, readers});
      const auto module = one ? regions::shaders::shutter_posed_solids() : regions::shaders::shutter_solids();
      i.exec.modules = {module};
      for (const char* entry : pixels ? std::vector{"csRefs", "csGather", "csSolids"} : std::vector{"csRefs", "csSpans", "csReach"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(one ? "solids.posed." : "solids.") + entry});
      i.exec.plan = [pixels](std::span<const NodeShape> nodes, const PlanContext&) { return pixels ? plan(nodes.front()) : plan_tiles(nodes.front()); };
      i.exec.sizes = pixels ? sizes : sizes_tiles;
      i.exec.outputs = pixels ? outputs : outputs_tiles;
      if (pixels) i.exec.judge = judge;
      else i.exec.cpu = upload;
      i.exec.record = pixels ? record : record_tiles;
      i.exec.fits = [one](const FitContext& c) { return fits_views(c, one); };
      require(r.add_implementation(std::move(i), &error));
    }
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
  }
}

}  // namespace palladion::render::view3d
