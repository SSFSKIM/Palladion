// engine.lens (lens.h).
#include "palladion/render/view3d/lens.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "light_step.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Seen, Light, Behind, BehindLight, Glass, Need, Open, Mirrored, PaneMirrored };  // engine.lens.mirrors' of the view, and of the layer before it, or nothing
enum Param : U { Background, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's

// lens.slang's.
inline constexpr U kLensPlaces = 8, kLevels = 7, kOwnPoses = 16, kFew = 32;
inline constexpr U kClasses = 4;  // of tiles: by how often what is soft there is asked for: nowhere, at each pixel, at every second one and at every fourth
inline constexpr U kSmall = 64;
struct Numbers {  // Lens
  U size[2], picture[2];
  U margin, drawn, records, pad0 = 0;
  float kr, focus, depth[2];
  float open[2], middle[2], close[2];
  U room[2];
  float background[4];
  std::array<std::array<float, 4>, kSmall> small;
  std::array<std::array<std::array<std::array<float, 4>, 16 * kLensPlaces>, 3>, 3> where;
  std::array<U, 4> count{2, 4, 8, 0};
};
inline constexpr Address kGo = 64, kOwnBytes = 48 + kOwnPoses * kGo, kBlockBytes = 32, kCome = 4 + 24 * kFew, kTileBytes = 32, kState = 32;
inline constexpr Address kLampHead = 64, kLamp = 64 + 32 /* the lamp, and what it has of those beside it */, kLampsFirst = 8192, kLampTilesHead = 16, kLampEntriesFirst = 262144;
inline constexpr Address kLists = 2 * kClasses /* the classes, in the place of the first what is in focus; and once more: what is in focus and goes far, and those under something transparent */, kQueueHead = 16 * kLists, kRecord = 64;  // kRecord: of a stored view

enum Slot : U { Values, Posed_, Chunks, Table, Near, Far, Disc, Sets, Bounds, Own, Come, First, Tiles, Queue, State,
                Near0, Far0, None0, Near1, Far1, None1, Near2, Far2, None2, Focus, FocusMore,
                Pane, PaneDiscs, PaneSets, PaneBounds, PaneOwn, PaneCome, PaneFirst, PaneFocus, Shine, Lamps, LampTiles, Glow, Report, kSlots };
struct Refs {
  Address lens = 0, posed = 0, chunks = 0, rest = 0, store = 0, own = 0, come = 0, first = 0, tiles = 0, queue = 0, state = 0, ways = 0;
  Address pane_own = 0, pane_come = 0, pane_first = 0, edges = 0, panes = 0, shines = 0, pane_shines = 0;
  Address k = 0, s = 0, more = 0, light = 0, light_ow = 0, edge = 0, k2 = 0, s2 = 0, light2 = 0, light2_ow = 0;
  Address near = 0, far = 0, discs = 0, sets = 0, bounds = 0;
  Address near0 = 0, far0 = 0, none0 = 0, near1 = 0, far1 = 0, none1 = 0, near2 = 0, far2 = 0, none2 = 0, focus = 0, focus_more = 0, focus_pane = 0;
  Address out_ow = 0, out_s = 0, out_edge = 0;
  Address glass = 0, glass_display = 0, glass_near = 0, whole_ow = 0, whole_s = 0, pane = 0, pane_discs = 0, pane_sets = 0, pane_bounds = 0;
  Address tint = 0, turn0 = 0, turn1 = 0, pane_tint = 0, pane_turn0 = 0, pane_turn1 = 0, when = 0, pane_when = 0, motion = 0;
  Address between = 0, glow = 0, shine = 0, lamps = 0, lamp_tiles = 0, shown = 0, out_store = 0;
};
struct Push { Address refs = 0; U which = 0, pane = 0; };
static_assert(sizeof(Push) == shaders::push::lens::g::size);

// In program order; Less once for each level; and of what is transparent before the view, where there is something (`pane`), the same of it.
enum class Pass : U { ClearState, ClearQueue, ClearStore, ClearLamps, ClearLampTiles, Open, Take, TakeRest, Shine, Lamps, Lead, Join, LampTiles, TakePane, Less, LessPane, Own, Goes, Blocks, Reach, Class, Focus, Each, Half, Quarter, Along, Glow, Together, Keep, KeepTiles };
struct Step { Pass pass; U which = 0; bool pane = false; };
const std::vector<Step>& order(bool panes) {
  static const auto make = [](bool with) {
    std::vector<Step> out{{Pass::ClearState}, {Pass::ClearQueue}, {Pass::ClearStore}, {Pass::ClearLamps}, {Pass::ClearLampTiles}, {Pass::Open}, {Pass::Take}, {Pass::TakeRest}, {Pass::Shine}, {Pass::Lamps}};
    if (with) out.push_back({Pass::TakePane, 0, true});
    for (U l = 1; l < kLevels; ++l) {
      out.push_back({Pass::Less, l});
      if (with) out.push_back({Pass::LessPane, l, true});
    }
    for (const Pass p : {Pass::Own, Pass::Goes, Pass::Blocks, Pass::Reach}) {
      out.push_back({p});
      if (with) out.push_back({p, 0, true});
    }
    for (const Pass p : {Pass::Class, Pass::Focus, Pass::Each, Pass::Half, Pass::Quarter, Pass::Along, Pass::Lead, Pass::Join, Pass::LampTiles, Pass::Glow, Pass::Together, Pass::Keep, Pass::KeepTiles}) out.push_back({p});
    return out;
  };
  static const std::vector<Step> without = make(false), all = make(true);
  return panes ? all : without;
}
constexpr const char* kNames[] = {"clear.state", "clear.tiles", "store", "clear.lamps", "clear.lamps.tiles", "open", "take", "take.rest", "shine", "lamps", "lamps.lead", "lamps.join", "lamps.tiles", "take", "less", "less", "own", "goes", "blocks", "reach", "classes", "focus", "each", "half", "quarter", "along", "glow", "together", "report", "report.tiles"};
// Of each pass, and then the places' by what they look at: in fours of Asked, each at every pixel, every second and every fourth one.
constexpr const char* kEntries[] = {"csOpen", "csTake", "csTakeRest", "csTakePane", "csLess", "csLessPane", "csOwn", "csGoes", "csBlocks", "csReach", "csClass", "csFocus", "csAlong", "csTogether", "csShine", "csLamps", "csLampTiles", "csGlow", "csLead", "csJoin", "csTakeDrawn", "csTakeRestDrawn", "csFocusDrawn", "csAlongDrawn",
                                    "csAsk0", "csAsk1", "csAsk2", "csAsk0Pane", "csAsk1Pane", "csAsk2Pane", "csAsk0Drawn", "csAsk1Drawn", "csAsk2Drawn"};
constexpr U kDrawnEntries = 20, kAsks = 24, kDrawnAsks = 6;
U pipeline(Pass p, bool drawn) {
  static constexpr Pass kIn[] = {Pass::Open, Pass::Take, Pass::TakeRest, Pass::TakePane, Pass::Less, Pass::LessPane, Pass::Own, Pass::Goes, Pass::Blocks, Pass::Reach, Pass::Class, Pass::Focus, Pass::Along, Pass::Together, Pass::Shine, Pass::Lamps, Pass::LampTiles, Pass::Glow, Pass::Lead, Pass::Join};
  if (drawn && (p == Pass::Take || p == Pass::TakeRest || p == Pass::Focus || p == Pass::Along)) return kDrawnEntries + (p == Pass::Take ? 0 : p == Pass::TakeRest ? 1 : p == Pass::Focus ? 2 : 3);
  return U(std::ranges::find(kIn, p) - std::begin(kIn));
}
// Whether something in the frame shows a colour as it is, by no light.
bool drawn(const void* frame) { return lights_of(frame) != Lights::Lit; }

SlotRef in(U port, U component) { return SlotRef::input(port, 0, component); }
SlotRef own(U slot) { return SlotRef::own(slot); }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* role, gpu::Format format = gpu::Format::RGBA16Float) { return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
  f.slots = {{"values", Bytes, Stream}, {"poses", Bytes, Stream}, {"chunks", Bytes, Stream}, {"table", Bytes, Stream},
             texture("near"), texture("far"), texture("discs"), texture("sets", gpu::Format::RG32Uint), texture("bounds"),
             {"own"}, {"come"}, {"first"}, {"tiles"}, {"queue"}, {"state"},
             texture("near.0"), texture("far.0"), texture("none.0"),
             texture("near.1"), texture("far.1"), texture("none.1"), texture("near.2"), texture("far.2"), texture("none.2"), texture("focus"), texture("focus.more"),
             texture("pane"), texture("pane.discs"), texture("pane.sets", gpu::Format::RG32Uint), texture("pane.bounds"), {"pane.own"}, {"pane.come"}, {"pane.first"}, texture("pane.focus"), {"shine"}, {"lamps"}, {"lamps.tiles"}, texture("glow"), {"report", Bytes, Readback}};
  f.capacities = {"lamps", "lamps.tiles"};
  f.judged = {{"lens", {Report}}};
  const bool behind = !nodes.front().inputs[Behind].empty(), panes = !nodes.front().inputs[Glass].empty();
  const bool mirrors = !nodes.front().inputs[Mirrored].empty(), pane_mirrors = !nodes.front().inputs[PaneMirrored].empty();
  const auto reads = [](PassTemplate& p, std::initializer_list<SlotRef> slots, U stages = cs) { for (const SlotRef& s : slots) p.uses.push_back({s, Read, stages}); };
  const auto writes = [](PassTemplate& p, std::initializer_list<SlotRef> slots, gpu::Access as = Write) { for (const SlotRef& s : slots) p.uses.push_back({s, as, cs}); };
  for (const Step& step : order(panes)) {
    PassTemplate p;
    p.name = std::string(step.pane ? "lens.pane." : "lens.") + kNames[U(step.pass)] + (step.which ? std::to_string(step.which) : "");
    if (step.pass < Pass::Open) {
      p.kind = gpu::PassKind::Fill;
      p.uses.push_back({step.pass == Pass::ClearState ? own(State) : step.pass == Pass::ClearQueue ? own(Queue) : step.pass == Pass::ClearLamps ? own(Lamps) : step.pass == Pass::ClearLampTiles ? own(LampTiles) : SlotRef::output(graph::Port::Main, Store), Write, gpu::kStageCopy});
      f.passes.push_back(std::move(p));
      continue;
    }
    if (step.pass >= Pass::Keep) {
      p.kind = gpu::PassKind::Copy;
      p.uses = {{own(step.pass == Pass::Keep ? Lamps : LampTiles), Read, gpu::kStageCopy}, {own(Report), Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(p));
      continue;
    }
    p.table = Table;
    reads(p, {own(Table), own(Values)});
    Address pixel = 20'000;  // fs, guesses
    const auto view = [&] { reads(p, {own(Near), own(Far), own(Disc), own(Sets), own(Bounds)}); };
    switch (step.pass) {
      case Pass::Open: reads(p, {in(Seen, SurfacesK)}), writes(p, {own(State)}, ReadWrite); break;
      case Pass::Take:
      case Pass::TakeRest:
        if (step.pass == Pass::Take) writes(p, {own(State)}, ReadWrite); else reads(p, {own(State)}, indirect);
        reads(p, {own(Posed_), own(Chunks), in(Seen, SurfacesK), in(Seen, SurfacesS), in(Seen, SurfacesMore), in(Seen, SurfacesRest), in(Light, Ow), in(Light, S), in(Light, Edge), in(Light, Store), in(Need, ViewMotion)});
        if (behind) reads(p, {in(Behind, SurfacesK), in(Behind, SurfacesS), in(BehindLight, Ow), in(BehindLight, S)});
        if (panes) reads(p, {in(Glass, GlassNear), in(Glass, GlassOw), in(Glass, GlassS)});
        writes(p, {own(Near), own(Far), own(Disc), own(Sets)});
        if (mirrors) reads(p, {in(Mirrored, MirrorsTint), in(Mirrored, MirrorsTurn0), in(Mirrored, MirrorsTurn1), in(Mirrored, MirrorsWhen), in(Mirrored, MirrorsTiles)});
        pixel = 100'000;
        break;
      case Pass::Shine: reads(p, {own(Near), own(Far), own(Disc)}), writes(p, {own(Shine)}), pixel = 30'000; break;
      case Pass::Lamps: reads(p, {own(Posed_), own(Disc), own(Sets), in(Need, ViewLists), in(Need, ViewNear)}), writes(p, {own(Near), own(Far), own(Shine), own(Lamps)}, ReadWrite), pixel = 40'000; break;
      case Pass::Lead:
      case Pass::Join: writes(p, {own(Lamps)}, ReadWrite), reads(p, {own(Shine)}, indirect); break;
      case Pass::LampTiles: 
        reads(p, {own(Shine)}, indirect), writes(p, {own(Lamps), own(LampTiles)}, ReadWrite);
        break;
      case Pass::Less:
        if (step.which == 1) writes(p, {own(Near), own(Far), own(Disc), own(Sets)}, ReadWrite), writes(p, {own(Bounds)});
        else writes(p, {own(Near), own(Far), own(Disc), own(Sets), own(Bounds)}, ReadWrite);
        pixel = 100'000 >> (2 * step.which);
        break;
      case Pass::TakePane:
        reads(p, {own(Posed_), in(Glass, GlassLight), in(Glass, GlassDisplay), in(Glass, GlassNear)}), writes(p, {own(Pane), own(PaneDiscs), own(PaneSets)});
        if (pane_mirrors) reads(p, {in(PaneMirrored, MirrorsTint), in(PaneMirrored, MirrorsTurn0), in(PaneMirrored, MirrorsTurn1), in(PaneMirrored, MirrorsWhen), in(PaneMirrored, MirrorsTiles)});
        pixel = 50'000;
        break;
      case Pass::LessPane:
        writes(p, {own(Pane), own(PaneDiscs), own(PaneSets)}, ReadWrite), writes(p, {own(PaneBounds)}, step.which == 1 ? Write : ReadWrite);
        pixel = 50'000 >> (2 * step.which);
        break;
      case Pass::Own: reads(p, {own(step.pane ? PaneDiscs : Disc), own(step.pane ? PaneSets : Sets), own(step.pane ? PaneBounds : Bounds)}), writes(p, {own(step.pane ? PaneOwn : Own)});
        break;
      case Pass::Goes:
        reads(p, {own(Posed_), in(Need, ViewLists), in(Need, ViewNear), own(step.pane ? PaneDiscs : Disc), own(step.pane ? PaneSets : Sets), own(step.pane ? Pane : Near)});
        if (!step.pane) reads(p, {own(Far)});
        writes(p, {own(step.pane ? PaneOwn : Own), own(State)}, ReadWrite);
        break;
      case Pass::Blocks: writes(p, {own(step.pane ? PaneOwn : Own)}, ReadWrite); break;
      case Pass::Reach: reads(p, {in(Open, LensEdges), own(State), own(Posed_), own(step.pane ? PaneOwn : Own)}), writes(p, {own(step.pane ? PaneFirst : First), own(step.pane ? PaneCome : Come)}), pixel = 200'000; break;
      case Pass::Class:
        reads(p, {own(First)}), writes(p, {own(Tiles)}), writes(p, {own(Queue)}, ReadWrite);
        if (panes) reads(p, {own(PaneFirst), own(PaneCome)});
        break;
      case Pass::Focus:
      case Pass::Along:
        reads(p, {own(Queue)}, indirect), reads(p, {own(Posed_), own(Tiles), own(Come), own(Near), own(Far), own(Disc), own(Sets), in(Need, ViewMotion)});
        if (panes) reads(p, {own(PaneCome), own(Pane), own(PaneDiscs), own(PaneSets)}), writes(p, {own(PaneFocus)}, step.pass == Pass::Along ? ReadWrite : Write);
        writes(p, {own(Focus), own(FocusMore)}, step.pass == Pass::Along ? ReadWrite : Write);
        if (step.pass == Pass::Along) reads(p, {own(Own), in(Need, ViewLists), in(Need, ViewNear)});
        break;
      case Pass::Each:
      case Pass::Half:
      case Pass::Quarter:
        reads(p, {own(Queue)}, indirect), reads(p, {own(Posed_), own(Tiles), own(Come), own(Own), in(Need, ViewLists), in(Need, ViewNear)}), view();
        if (panes) reads(p, {own(PaneCome), own(PaneOwn), own(Pane), own(PaneDiscs), own(PaneSets), own(PaneBounds)});
        if (mirrors) reads(p, {in(Mirrored, MirrorsTint), in(Mirrored, MirrorsTurn0), in(Mirrored, MirrorsTurn1), in(Mirrored, MirrorsWhen), in(Mirrored, MirrorsTiles)});
        if (pane_mirrors) reads(p, {in(PaneMirrored, MirrorsTint), in(PaneMirrored, MirrorsTurn0), in(PaneMirrored, MirrorsTurn1), in(PaneMirrored, MirrorsWhen), in(PaneMirrored, MirrorsTiles)});
        if (std::getenv("PLD_TALLY")) writes(p, {own(State)}, ReadWrite);  // trial
        if (step.pass == Pass::Each) writes(p, {own(Near0), own(Far0), own(None0)});
        else if (step.pass == Pass::Half) writes(p, {own(Near1), own(Far1), own(None1)});
        else writes(p, {own(Near2), own(Far2), own(None2)});
        pixel = 1'000'000;
        break;
      case Pass::Glow:
        reads(p, {own(LampTiles)}, indirect), reads(p, {own(Lamps), own(Posed_), own(Come), own(Own), in(Need, ViewLists), in(Need, ViewNear)}), view(), writes(p, {own(Glow)});
        if (panes) reads(p, {own(PaneCome), own(PaneOwn), own(Pane), own(PaneDiscs), own(PaneSets), own(PaneBounds)});
        if (pane_mirrors) reads(p, {in(PaneMirrored, MirrorsTint), in(PaneMirrored, MirrorsTurn0), in(PaneMirrored, MirrorsTurn1), in(PaneMirrored, MirrorsWhen), in(PaneMirrored, MirrorsTiles)});
        break;
      case Pass::Together:
        reads(p, {own(LampTiles), own(Glow), own(Tiles), own(State), own(Disc), own(Near), own(Far), own(Sets), own(Come), in(Light, Ow), in(Light, S), in(Light, Edge), in(Light, Store), in(Need, ViewMotion)});
        if (panes) reads(p, {in(Glass, GlassNear), in(Glass, GlassOw), in(Glass, GlassS), own(PaneFocus), own(PaneCome)});
        for (U s = Near0; s <= FocusMore; ++s) reads(p, {own(s)});
        writes(p, {SlotRef::output(graph::Port::Main, Ow), SlotRef::output(graph::Port::Main, S), SlotRef::output(graph::Port::Main, Edge)}), p.uses.push_back(light_step::raised(gpu::kStageCompute, Store));
        pixel = 200'000;
        break;
      default: throw std::logic_error("lens: no such pass");
    }
    // What is asked for under something transparent has tiles, and a dispatch, of its own.
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel)}}, panes && step.pass >= Pass::Each && step.pass <= Pass::Quarter ? 2u : 1u};
    f.passes.push_back(std::move(p));
  }
  return f;
}

const ShutterData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shutter; }
U whole(U pixels) { return (pixels + 63) / 64 * 64; }

std::string mismatch(const SizeContext& c) {
  const auto& n = *c.nodes.front();
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || !f.producers.shutter || f.producers.shutter->view != view || view->source != f.description || view->width != c.width || view->height != c.height)
    return "the lens has no prepared data, or another frame's";
  if (n.params[View].hash != f.description->view->hash || n.params[Scene].hash != f.description->scene3->hash || n.params[Steps].u != view->view3d.steps3d)
    return "the lens does not match the prepared description";
  if (n.params[Steps].u != 3) return "the lens takes a frame that is described with the middle of its shutter";
  if (n.inputs[Mirrored].size() > 1 || n.inputs[PaneMirrored].size() > 1) return "the lens takes what one view mirrors, and what one layer does, or nothing";
  if (n.inputs[Glass].size() > 1) return "the lens takes one layer of what is transparent, or none";
  if (n.inputs[Behind].size() > 1 || n.inputs[Behind].size() != n.inputs[BehindLight].size()) return "the lens takes one layer behind the view's nearest surfaces, with its light, or none";
  if (!discs_of(camera_of(c.frame, 1), c.height)) return "the lens is closed in the middle of the shutter";
  const scene::EyeBetween eye(f.description->view->steps);
  for (const double at : {0., 8., 16.})
    if (const auto depth = raster_depth(eye.lens(at)); !std::isfinite(depth[0] / depth[1])) return "the camera's range of depths closes while the shutter is open";
  return "";
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& data = data_of(c.frame);
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin, wide = whole(width), high = whole(height);
  const Address picture = Address(tiles(c.width)) * tiles(c.height), view = Address(tiles(width)) * tiles(height);
  s.slots.assign(kSlots, 0), s.extents.assign(kSlots, {0, 0});
  s.slots[Values] = sizeof(Numbers) + (std::getenv("PLD_PUT") ? Address(c.width) * c.height * 16 : 0), s.slots[Posed_] = motion_bytes(data, 0), s.slots[Chunks] = (2 + Address(data.view->triangle_ids().chunks)) * 4;
  s.slots[Table] = sizeof(Refs);
  for (U k : {Near, Far, Disc, Sets}) s.extents[k] = {wide + wide / 2, high};
  s.extents[Bounds] = {wide / 2, high};
  s.slots[Own] = view * kOwnBytes + Address((tiles(width) + 3) / 4) * ((tiles(height) + 3) / 4) * kBlockBytes, s.slots[Come] = picture * kCome, s.slots[First] = s.slots[Tiles] = picture * kTileBytes;
  s.slots[Shine] = view * 16 + 16, s.slots[Lamps] = kLampHead + c.learned[0].value_or(kLampsFirst) * kLamp, s.slots[LampTiles] = kLampTilesHead + 8 * picture + c.learned[1].value_or(kLampEntriesFirst) * 8, s.slots[Report] = kLampHead + kLampTilesHead, s.extents[Glow] = {c.width, c.height};
  s.slots[Queue] = kQueueHead + kLists * picture * 4, s.slots[State] = kState + Address(wide) * high * 4;
  for (U k : {Near0, Far0, None0, Focus, FocusMore}) s.extents[k] = {c.width, c.height};
  for (U k = Near1; k <= None1; ++k) s.extents[k] = {(c.width + 1) / 2, (c.height + 1) / 2};
  for (U k = Near2; k <= None2; ++k) s.extents[k] = {(c.width + 3) / 4, (c.height + 3) / 4};
  if (c.nodes.front()->inputs[Glass].empty()) {
    for (U k = Pane; k <= PaneFocus; ++k) s.absent.push_back(k);
  } else {
    for (U k : {Pane, PaneDiscs, PaneSets}) s.extents[k] = s.extents[Near];
    s.extents[PaneBounds] = s.extents[Bounds], s.extents[PaneFocus] = {c.width, c.height};
    s.slots[PaneOwn] = s.slots[Own], s.slots[PaneCome] = s.slots[Come], s.slots[PaneFirst] = s.slots[First];
  }
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (drawn(c.frame))  // lens.slang's `below`
    for (U k : {Near, Far, Near0, Far0, Near1, Far1, Near2, Far2, Focus, Pane, PaneFocus})
      if (!std::ranges::contains(s.absent, k)) s.extents[k][1] *= 2;
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the lens's lists exceed the contiguous byte limit";
  return s;
}

#include "lens_places.inc"

// The places of 4 x 4 pixels, by how far apart those stand that ask (one, two or four pixels) and by how many each has (2, 4 or 8). All of the 16
// are one set, whose mean over any window of 4 x 4 is even at every disc and every way: shaders/view3d/lens_places/anneal.cpp says how so.
using Places = std::array<std::array<std::array<std::array<float, 4>, 16 * kLensPlaces>, 3>, 3>;
const Places& tables() {
  static const Places all = [] {
    Places out{};
    for (U k = 0; k < 3; ++k)
      for (U l = 0; l < 3; ++l)
        for (U i = 0; i < 16 * kLensPlaces; ++i)
          for (U a = 0; a < 4; ++a) out[k][l][i][a] = float(kLensTables[k][l][i][a]) * (a < 3 ? 1e-4f : 1.f);
    return out;
  }();
  return all;
}

// Small discs over the pixels, and short ways, up to those of lens.slang's kSmallMost and kWayMost: what is as wide there, by the mean of its
// square, as the disc or the way itself. A pixel d away from the middle of a disc has as much of it as r + .5 - d says, from 0 to 1; of a way, by
// how far it is from the way.
const std::array<std::array<float, 4>, kSmall>& small() {
  static const auto all = [] {
    constexpr double kMost = 2.5, kWay = 4;
    const auto wide = [](double r, double way, bool flat, double* sum) {
      double have = 0, square = 0;
      for (int y = flat ? 0 : -5; y <= (flat ? 0 : 5); ++y)
        for (int x = -5; x <= 5; ++x) {
          const double k = std::clamp(r + .5 - std::hypot(x - std::clamp(double(x), -way / 2, way / 2), y), 0., 1.);
          have += k, square += k * x * x;
        }
      if (sum) *sum = have;
      return square / have;
    };
    const auto find = [](auto&& of, double want) {  // the largest that is no wider
      double lo = 0, hi = 6;
      for (int k = 0; k < 50; ++k) (of(.5 * (lo + hi)) <= want ? lo : hi) = .5 * (lo + hi);
      return lo;
    };
    std::array<std::array<float, 4>, kSmall> out{};
    for (U k = 0; k < kSmall; ++k) {
      const double c = kMost * k / (kSmall - 1), way = kWay * k / (kSmall - 1);
      const double r = find([&](double x) { return wide(x, 0, false, nullptr); }, c * c / 4);
      double sum = 0;
      wide(r, 0, false, &sum);
      out[k] = {float(r), float(1 / sum), float(find([&](double x) { return wide(0, x, true, nullptr); }, way * way / 12)), 0};
    }
    return out;
  }();
  return all;
}

void upload(const CpuContext& c) {
  const auto& data = data_of(c.frame);
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& steps = f.description->view->steps;
  Numbers n{};
  const U width = f.width() + 2 * data.margin, height = f.height() + 2 * data.margin;
  n.size[0] = width, n.size[1] = height, n.picture[0] = f.width(), n.picture[1] = f.height(), n.margin = data.margin;
  n.drawn = drawn(c.frame);
  n.records = UINT32_MAX;  // of a store that its view has written: an edge names one of its records
  const Discs lens = *discs_of(camera_of(c.frame, 1), f.height());
  n.kr = float(lens.kr), n.focus = float(lens.focus);
  std::ranges::copy(raster_depth(camera_of(c.frame, 1)), n.depth);
  // The disc as the raster's depth tells it: when the shutter opens, in its middle and when it closes.
  const scene::EyeBetween eye(steps);
  float* const then[] = {n.open, n.middle, n.close};
  for (U k = 0; k < 3; ++k) {
    const scene::CameraStep at = eye.lens(8. * k);
    const auto depth = raster_depth(at);
    const Discs d = discs_of(at, f.height()).value_or(Discs{});
    then[k][0] = float(d.kr / depth[1]), then[k][1] = float(-d.kr * (depth[0] / depth[1] + d.focus));
  }
  for (U k = 0; k < 3; ++k) {  // as engine.composite has it
    const double v = c.nodes.front()->params[Background].f[k], a = std::abs(v);
    n.background[k] = float(std::copysign(std::min(a <= .04045 ? a / 12.92 : std::pow((a + .055) / 1.055, 2.4), 65504.), v));
  }
  n.room[0] = U((c.sizes.slots[Lamps] - kLampHead) / kLamp), n.room[1] = U((c.sizes.slots[LampTiles] - kLampTilesHead - 8 * Address(tiles(c.width)) * tiles(c.height)) / 8);
  n.small = small();
  n.where = tables();
  if (const char* put = std::getenv("PLD_PUT")) {  // trial: the light in place of what the lens makes of it
    if (auto* from = std::fopen(put, "rb")) n.pad0 = 40, (void)std::fread(c.stream[Values].data() + sizeof n, 16, std::size_t(f.width()) * f.height(), from), std::fclose(from);
  }
  if (const char* debug = std::getenv("PLD_DBG")) n.pad0 = U(std::atoi(debug));  // trial
  std::memcpy(c.stream[Values].data(), &n, sizeof n);
  put_motions(data, 0, {width, height}, c.stream[Posed_]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, 20> head{};  // Lamps' and then LampTiles'
  if (!words.empty() && words[0].size() >= sizeof head) std::memcpy(head.data(), words[0].data(), sizeof head);
  const auto hold = [&](U capacity, U demand, U room) { if (demand > room) j.overflowed(capacity, demand); else j.needed(capacity, demand); };
  if (!head[2]) j.exceeded("invalid report of a lens's lamps", 0, 1);
  if (std::getenv("PLD_LAMPS")) std::fprintf(stderr, "lamps %u of %u, %u after joining; tiles %u, entries %u of %u\n", head[0], head[2], head[4], head[16], head[19], head[3]);  // trial
  if (head[2]) hold(0, head[0], head[2]), hold(1, head[19], head[3]);
  return j;
}

void record(RecordContext& c) {
  const bool panes = !c.nodes.front()->inputs[Glass].empty();
  const bool mirrors = !c.nodes.front()->inputs[Mirrored].empty(), pane_mirrors = !c.nodes.front()->inputs[PaneMirrored].empty();
  const auto [pass, which, pane] = order(panes)[c.template_index];
  if (pass == Pass::ClearState) return void(c.list.fill(c.pass, 0, kState, 0));
  if (pass == Pass::ClearQueue) return void(c.list.fill(c.pass, 0, kQueueHead, 0));
  if (pass == Pass::ClearLamps) return void(c.list.fill(c.pass, 0, kLampHead, 0));
  if (pass == Pass::ClearLampTiles) return void(c.list.fill(c.pass, 0, kLampTilesHead + 4 * Address(tiles(c.width)) * tiles(c.height), 0));
  if (pass == Pass::Keep) return void(c.list.copy(c.pass, 0, 0, kLampHead));
  if (pass == Pass::KeepTiles) return void(c.list.copy(c.pass, 0, kLampHead, kLampTilesHead));
  if (pass == Pass::ClearStore) return light_step::record_clear(c, c.width, c.height);  // no pixel has samples of its own
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const auto address = [&](SlotRef s) { return by.if_named(s); };
  const auto handle = [&](SlotRef s) { return c.names(s) ? by.handle(s) : 0; };
  const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
  Refs r{address(own(Values)), address(own(Posed_)), address(own(Chunks)), address(in(Seen, SurfacesRest)), address(in(Light, Store)),
               address(own(Own)), address(own(Come)), address(own(First)), address(own(Tiles)), address(own(Queue)), address(own(State)), 0,
               address(own(PaneOwn)), address(own(PaneCome)), address(own(PaneFirst)), address(in(Open, LensEdges)), (panes ? 1u | (display_glass(c.frame) ? 2u : 0u) : 0u) | (mirrors ? 4u : 0u) | (pane_mirrors ? 8u : 0u),
               address(in(Mirrored, MirrorsTiles)), address(in(PaneMirrored, MirrorsTiles)),
               handle(in(Seen, SurfacesK)), handle(in(Seen, SurfacesS)), handle(in(Seen, SurfacesMore)), handle(in(Light, S)), handle(in(Light, Ow)), handle(in(Light, Edge)),
               handle(in(Behind, SurfacesK)), handle(in(Behind, SurfacesS)), handle(in(BehindLight, S)), handle(in(BehindLight, Ow)),
               handle(own(Near)), handle(own(Far)), handle(own(Disc)), handle(own(Sets)), handle(own(Bounds)),
               handle(own(Near0)), handle(own(Far0)), handle(own(None0)),
               handle(own(Near1)), handle(own(Far1)), handle(own(None1)), handle(own(Near2)), handle(own(Far2)), handle(own(None2)), handle(own(Focus)), handle(own(FocusMore)), handle(own(PaneFocus)),
               handle(out(Ow)), handle(out(S)), handle(out(Edge)),
               handle(in(Glass, GlassLight)), handle(in(Glass, GlassDisplay)), handle(in(Glass, GlassNear)), handle(in(Glass, GlassOw)), handle(in(Glass, GlassS)),
               handle(own(Pane)), handle(own(PaneDiscs)), handle(own(PaneSets)), handle(own(PaneBounds)),
               handle(in(Mirrored, MirrorsTint)), handle(in(Mirrored, MirrorsTurn0)), handle(in(Mirrored, MirrorsTurn1)), handle(in(PaneMirrored, MirrorsTint)), handle(in(PaneMirrored, MirrorsTurn0)), handle(in(PaneMirrored, MirrorsTurn1)), handle(in(Mirrored, MirrorsWhen)), handle(in(PaneMirrored, MirrorsWhen)), handle(in(Need, ViewMotion)), c.device.samplerHandle({}), handle(own(Glow)), address(own(Shine)), address(own(Lamps)), address(own(LampTiles)), handle(in(Need, ViewNear)), address(out(Store))};
  const U around = data_of(c.frame).margin;
  if (const Address lists = address(in(Need, ViewLists))) r.ways = lists + kAllThings * Address(tiles(c.width + 2 * around)) * tiles(c.height + 2 * around);
  if (pane) r.discs = r.pane_discs, r.sets = r.pane_sets, r.bounds = r.pane_bounds, r.own = r.pane_own, r.come = r.pane_come, r.first = r.pane_first;
  const TableRow row = c.table(*e);
  if (row.bytes.size() >= sizeof r) std::memcpy(row.bytes.data(), &r, sizeof r);
  const Push p{row.address, pass == Pass::Take || pass == Pass::TakeRest ? U(!c.nodes.front()->inputs[Behind].empty()) : which, U(pane)};
  auto* const run = pass >= Pass::Each && pass <= Pass::Quarter ? nullptr : c.pipelines[pipeline(pass, drawn(c.frame))];
  const U margin = data_of(c.frame).margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  const auto over = [&](U across, U down, U side) { e->dispatch(run, &p, sizeof p, (across + side - 1) / side, (down + side - 1) / side); };
  switch (pass) {
    case Pass::Open: over(width, height, 8); break;
    case Pass::TakeRest: e->dispatchIndirect(run, &p, sizeof p, by.use(own(State)), 16); break;
    case Pass::Take:
    case Pass::TakePane: over(whole(width), whole(height), 8); break;
    case Pass::Less:
    case Pass::LessPane: over(whole(width) >> which, whole(height) >> which, 8); break;
    case Pass::Shine:
    case Pass::Lamps:
    case Pass::Own: over(width, height, kTile); break;
    case Pass::Lead:
    case Pass::Join:
    case Pass::LampTiles: e->dispatchIndirect(run, &p, sizeof p, by.use(own(Shine)), 16 * Address(tiles(width)) * tiles(height)); break;
    case Pass::Glow: e->dispatchIndirect(run, &p, sizeof p, by.use(own(LampTiles)), 0); break;
    case Pass::Goes: over(tiles(width), tiles(height), 8); break;
    case Pass::Blocks: over((tiles(width) + 3) / 4, (tiles(height) + 3) / 4, 8); break;
    case Pass::Reach:
    case Pass::Class: over(tiles(c.width), tiles(c.height), 8); break;
    case Pass::Together: over(c.width, c.height, 8); break;
    case Pass::Each:
    case Pass::Half:
    case Pass::Quarter:
      for (U under = 0; under < (panes ? 2 : 1); ++under) {
        const bool shown = drawn(c.frame);
        const U kernels = shown ? kDrawnAsks : 3 * under;
        const Push asked{row.address, under, 0};
        e->dispatchIndirect(c.pipelines[kAsks + kernels + U(pass) - U(Pass::Each)], &asked, sizeof asked, by.use(own(Queue)), 16 * (kClasses * under + 1 + U(pass) - U(Pass::Each)));
      }
      break;
    default: e->dispatchIndirect(run, &p, sizeof p, by.use(own(Queue)), 16 * (U(pass) - U(Pass::Focus)));
  }
  e->end();
}

}  // namespace

std::array<std::array<float, 2>, 8> lens_points() {
  return {{{.0078f, -.0156f}, {-.3798f, -.6659f}, {-.7107f, .2696f}, {.4079f, -.5562f}, {-.0043f, .5868f}, {-.1688f, -.1349f}, {.0607f, .3062f}, {.6519f, .0657f}}};
}

std::optional<Discs> discs_of(const scene::CameraStep& c, std::uint32_t height) {
  if (c.projection != schema::Projection::Perspective || !(c.aperture > 0) || !(c.focus > 0)) return {};
  return Discs{height / 2. / std::tan(double(c.vertical_fov) / 2) * double(c.aperture) / 2, 1 / double(c.focus)};
}
double lens_reach(const scene::View& v, std::uint32_t height) {
  double most = 0;
  for (const scene::CameraStep& c : v.steps)
    if (const auto d = discs_of(c, height)) most = std::max(most, d->kr * d->focus);
  return most;
}
float lens_apart(const scene::View& v, std::uint32_t height) {
  float most = 0;
  for (const scene::CameraStep& c : v.steps)
    if (const auto d = discs_of(c, height)) most = std::max(most, float(raster_depth(c)[1] / d->kr));  // a px between their discs
  return most;
}
bool lens_shows(const scene::View& v, std::uint32_t height) {
  // What is infinitely far away; and what is as near as the camera draws.
  return std::ranges::any_of(v.steps, [&](const scene::CameraStep& c) {
    const auto d = discs_of(c, height);
    return d && std::max(d->kr * d->focus, d->kr * (1 / double(c.near) - d->focus)) >= .5;
  });
}

void register_lens(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lens: " + error); };
  const NodeKind *view = r.kind("engine.view3d"), *composite = r.kind("engine.composite");
  if (!view || !composite || !r.kind(kWideLit)) throw std::logic_error("register_lens: after register_lit");
  NodeKind k;
  k.id = kLens;
  k.stage = view->stage, k.conversion = view->conversion, k.output = view->output;
  k.reuse = Reuse::Frame;
  PortDecl seen, light, behind, behind_light, glass, need, open, mirrored, pane_mirrored;
  seen.name = "seen", light.name = "light";
  behind.name = "behind", behind.list = true, behind_light.name = "behind_light", behind_light.list = true;
  glass.name = "glass", glass.list = true, need.name = "need", open.name = "open";
  mirrored.name = "mirrored", mirrored.list = true, pane_mirrored.name = "pane_mirrored", pane_mirrored.list = true;
  k.inputs = {seen, light, behind, behind_light, glass, need, open, mirrored, pane_mirrored};
  register_lens_open(r), register_lens_mirrors(r);
  k.params = {composite->params.at(0), view->params.at(0), view->params.at(1), view->params.at(2)};
  k.params[Steps].name = "steps";
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = i.id = i.group = kLens;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kStoredView, "", {{kSurfacesForm, kDrawnForm}, {kStoredView}, {kSurfacesForm}, {kStoredView}, {kGlassForm}, {kShutterForm}, {kLensOpenForm}, {kLensMirrorsForm}, {kLensMirrorsForm}}};
  auto& x = i.exec;
  const auto module = shaders::lens();
  x.modules = {module};
  for (const char* entry : kEntries) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, "lens." + std::string(entry)});
  x.plan = plan;
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<Address>>{{0, 0, 0, light_records(c.width, c.height) * kRecord}}; };
  x.sizes = sizes;
  x.cpu = upload;
  x.judge = judge;
  x.record = record;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kLens, gpu::DeviceClass::VulkanCore, {kLens}, &error));
}

}  // namespace palladion::render::view3d
