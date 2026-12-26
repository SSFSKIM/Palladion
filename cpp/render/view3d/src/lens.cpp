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
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Seen, Light, Behind, BehindLight, Glass, Need, Open, Mirrored, PaneMirrored };  // the last two: engine.lens.mirrors' of the view, and of the layer before it, or nothing
enum Param : U { Background, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's

// lens.slang's.
inline constexpr U kLensPlaces = 8, kLevels = 7, kOwnPoses = 8, kFew = 32;
inline constexpr U kClasses = 4;  // of tiles: by how often what is soft there is asked for: nowhere, at each pixel, at every second one and at every fourth
inline constexpr U kSmall = 64;
struct Numbers {  // Lens
  U size[2], picture[2];
  U margin, drawn, records, pad0 = 0;
  float kr, focus, depth[2];
  float open[2], middle[2], close[2], pad1[2]{};
  float background[4];
  std::array<std::array<float, 4>, kSmall> small;
  std::array<std::array<std::array<std::array<float, 4>, 16 * kLensPlaces>, 3>, 3> where;
  std::array<U, 4> count{2, 4, 8, 0};
  std::array<float, 4> levels{.085f, .18f, 8, 256};
};
inline constexpr Address kGo = 48, kOwnBytes = 48 + kOwnPoses * kGo, kBlockBytes = 32, kCome = 4 + 20 * kFew, kTileBytes = 32, kState = 32;
inline constexpr Address kLists = 2 * kClasses /* the classes, in the place of the first what is in focus; and once more: what is in focus and goes far, and those under something transparent */, kQueueHead = 16 * kLists, kRecord = 64;  // kRecord: of a stored view

enum Slot : U { Values, Posed_, Chunks, Table, Near, Far, Disc, Sets, Bounds, Own, Come, First, Tiles, Queue, State,
                Near0, Far0, None0, Near1, Far1, None1, Near2, Far2, None2, Focus, FocusMore,
                Pane, PaneDiscs, PaneSets, PaneBounds, PaneOwn, PaneCome, PaneFirst, PaneFocus, Apart, Glow, Over, kSlots };
struct Refs {
  Address lens = 0, posed = 0, chunks = 0, rest = 0, store = 0, own = 0, come = 0, first = 0, tiles = 0, queue = 0, state = 0, ways = 0;
  Address pane_own = 0, pane_come = 0, pane_first = 0, edges = 0, panes = 0, shines = 0, pane_shines = 0;
  Address k = 0, s = 0, more = 0, light = 0, light_ow = 0, edge = 0, k2 = 0, s2 = 0, light2 = 0, light2_ow = 0;
  Address near = 0, far = 0, discs = 0, sets = 0, bounds = 0;
  Address near0 = 0, far0 = 0, none0 = 0, near1 = 0, far1 = 0, none1 = 0, near2 = 0, far2 = 0, none2 = 0, focus = 0, focus_more = 0, focus_pane = 0;
  Address out_ow = 0, out_s = 0, out_edge = 0;
  Address glass = 0, glass_display = 0, glass_near = 0, whole_ow = 0, whole_s = 0, pane = 0, pane_discs = 0, pane_sets = 0, pane_bounds = 0;
  Address mirrored = 0, place = 0, whose = 0, pane_place = 0, pane_whose = 0, apart = 0, glow = 0, over = 0;
  Address tint = 0, turn0 = 0, turn1 = 0, pane_tint = 0, pane_turn0 = 0, pane_turn1 = 0, when = 0, pane_when = 0, motion = 0;
  Address between = 0;
};
struct Push { Address refs = 0; U which = 0, pane = 0; };
static_assert(sizeof(Push) == shaders::push::lens::g::size);

// In program order; Less once for each level; and of what is transparent before the view, where there is something (`pane`), the same of it.
enum class Pass : U { ClearState, ClearQueue, ClearStore, Open, Take, TakeRest, TakePane, Less, LessPane, Own, Goes, Blocks, Reach, Class, Focus, Each, Half, Quarter, Along, Together };
struct Step { Pass pass; U which = 0; bool pane = false; };
const std::vector<Step>& order(bool panes) {
  static const auto make = [](bool with) {
    std::vector<Step> out{{Pass::ClearState}, {Pass::ClearQueue}, {Pass::ClearStore}, {Pass::Open}, {Pass::Take}, {Pass::TakeRest}};
    if (with) out.push_back({Pass::TakePane, 0, true});
    for (U l = 1; l < kLevels; ++l) {
      out.push_back({Pass::Less, l});
      if (with) out.push_back({Pass::LessPane, l, true});
    }
    for (const Pass p : {Pass::Own, Pass::Goes, Pass::Blocks, Pass::Reach}) {
      out.push_back({p});
      if (with) out.push_back({p, 0, true});
    }
    for (const Pass p : {Pass::Class, Pass::Focus, Pass::Each, Pass::Half, Pass::Quarter, Pass::Along, Pass::Together}) out.push_back({p});
    return out;
  };
  static const std::vector<Step> without = make(false), all = make(true);
  return panes ? all : without;
}
constexpr const char* kNames[] = {"clear.state", "clear.tiles", "store", "open", "take", "take.rest", "take", "less", "less", "own", "goes", "blocks", "reach", "classes", "focus", "each", "half", "quarter", "along", "together"};
// Of each pass, and then the places' by what they look at: in fours of Asked, each at every pixel, every second and every fourth one.
constexpr const char* kEntries[] = {"csOpen", "csTake", "csTakeRest", "csTakePane", "csLess", "csLessPane", "csOwn", "csGoes", "csBlocks", "csReach", "csClass", "csFocus", "csAlong", "csTogether", "csTakeDrawn", "csTakeRestDrawn", "csFocusDrawn", "csAlongDrawn",
                                    "csAsk0", "csAsk1", "csAsk2", "csAsk0Pane", "csAsk1Pane", "csAsk2Pane", "csAsk0Things", "csAsk1Things", "csAsk2Things", "csAsk0PaneThings", "csAsk1PaneThings", "csAsk2PaneThings", "csAsk0Drawn", "csAsk1Drawn", "csAsk2Drawn"};
constexpr U kDrawnEntries = 14, kAsks = 18, kThingsAsks = 6, kDrawnAsks = 12;
U pipeline(Pass p, bool drawn) {
  static constexpr Pass kIn[] = {Pass::Open, Pass::Take, Pass::TakeRest, Pass::TakePane, Pass::Less, Pass::LessPane, Pass::Own, Pass::Goes, Pass::Blocks, Pass::Reach, Pass::Class, Pass::Focus, Pass::Along, Pass::Together};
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
             texture("pane"), texture("pane.discs"), texture("pane.sets", gpu::Format::RG32Uint), texture("pane.bounds"), {"pane.own"}, {"pane.come"}, {"pane.first"}, texture("pane.focus"),
             texture("apart"), texture("glow"), texture("over")};
  const bool behind = !nodes.front().inputs[Behind].empty(), panes = !nodes.front().inputs[Glass].empty();
  const bool mirrors = !nodes.front().inputs[Mirrored].empty(), pane_mirrors = !nodes.front().inputs[PaneMirrored].empty(), things = mirrors && lens_things(), pane_things = pane_mirrors && lens_things();
  const auto reads = [](PassTemplate& p, std::initializer_list<SlotRef> slots, U stages = cs) { for (const SlotRef& s : slots) p.uses.push_back({s, Read, stages}); };
  const auto writes = [](PassTemplate& p, std::initializer_list<SlotRef> slots, gpu::Access as = Write) { for (const SlotRef& s : slots) p.uses.push_back({s, as, cs}); };
  for (const Step& step : order(panes)) {
    PassTemplate p;
    p.name = std::string(step.pane ? "lens.pane." : "lens.") + kNames[U(step.pass)] + (step.which ? std::to_string(step.which) : "");
    if (step.pass < Pass::Open) {
      p.kind = gpu::PassKind::Fill;
      p.uses.push_back({step.pass == Pass::ClearState ? own(State) : step.pass == Pass::ClearQueue ? own(Queue) : SlotRef::output(graph::Port::Main, Store), Write, gpu::kStageCopy});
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
        reads(p, {own(Posed_), own(Chunks), in(Seen, SurfacesK), in(Seen, SurfacesS), in(Seen, SurfacesMore), in(Seen, SurfacesRest), in(Light, Ow), in(Light, S), in(Light, Edge), in(Light, Store)});
        if (behind) reads(p, {in(Behind, SurfacesK), in(Behind, SurfacesS), in(BehindLight, Ow), in(BehindLight, S)});
        writes(p, {own(Near), own(Far), own(Disc), own(Sets)});
        if (things) reads(p, {in(Mirrored, MirrorsLight)}), writes(p, {own(Apart)});
        if (mirrors) reads(p, {in(Mirrored, MirrorsTint), in(Mirrored, MirrorsTurn0), in(Mirrored, MirrorsTurn1), in(Mirrored, MirrorsWhen), in(Mirrored, MirrorsTiles)});
        pixel = 100'000;
        break;
      case Pass::Less:
        if (step.which == 1) writes(p, {own(Near), own(Far), own(Disc), own(Sets)}, ReadWrite), writes(p, {own(Bounds)});
        else writes(p, {own(Near), own(Far), own(Disc), own(Sets), own(Bounds)}, ReadWrite);
        if (things) writes(p, {own(Apart)}, ReadWrite);
        pixel = 100'000 >> (2 * step.which);
        break;
      case Pass::TakePane:
        reads(p, {own(Posed_), in(Glass, GlassLight), in(Glass, GlassDisplay), in(Glass, GlassNear)}), writes(p, {own(Pane), own(PaneDiscs), own(PaneSets)});
        if (pane_things) reads(p, {in(PaneMirrored, MirrorsWhose)});
        if (pane_mirrors) reads(p, {in(PaneMirrored, MirrorsTint), in(PaneMirrored, MirrorsTurn0), in(PaneMirrored, MirrorsTurn1), in(PaneMirrored, MirrorsWhen), in(PaneMirrored, MirrorsTiles)});
        pixel = 50'000;
        break;
      case Pass::LessPane:
        writes(p, {own(Pane), own(PaneDiscs), own(PaneSets)}, ReadWrite), writes(p, {own(PaneBounds)}, step.which == 1 ? Write : ReadWrite);
        pixel = 50'000 >> (2 * step.which);
        break;
      case Pass::Own: reads(p, {own(step.pane ? PaneDiscs : Disc), own(step.pane ? PaneBounds : Bounds)}), writes(p, {own(step.pane ? PaneOwn : Own)});
        if (step.pane ? pane_things : things) reads(p, {in(step.pane ? PaneMirrored : Mirrored, MirrorsPlace)});
        break;
      case Pass::Goes:
        reads(p, {own(Posed_), in(Need, ViewLists), own(step.pane ? PaneDiscs : Disc), own(step.pane ? PaneSets : Sets), own(step.pane ? Pane : Near)});
        if (!step.pane) reads(p, {own(Far)});
        writes(p, {own(step.pane ? PaneOwn : Own), own(State)}, ReadWrite);
        break;
      case Pass::Blocks: writes(p, {own(step.pane ? PaneOwn : Own)}, ReadWrite); break;
      case Pass::Reach: reads(p, {in(Open, LensEdges), own(State), own(step.pane ? PaneOwn : Own)}), writes(p, {own(step.pane ? PaneFirst : First), own(step.pane ? PaneCome : Come)}), pixel = 200'000; break;
      case Pass::Class:
        reads(p, {own(First)}), writes(p, {own(Tiles)}), writes(p, {own(Queue)}, ReadWrite);
        if (panes) reads(p, {own(PaneFirst), own(PaneCome)});
        break;
      case Pass::Focus:
      case Pass::Along:
        reads(p, {own(Queue)}, indirect), reads(p, {own(Posed_), own(Tiles), own(Come), own(Near), own(Far), own(Disc), own(Sets), in(Need, ViewMotion)});
        if (panes) reads(p, {own(PaneCome), own(Pane), own(PaneDiscs), own(PaneSets)}), writes(p, {own(PaneFocus)}, step.pass == Pass::Along ? ReadWrite : Write);
        writes(p, {own(Focus), own(FocusMore)}, step.pass == Pass::Along ? ReadWrite : Write);
        if (step.pass == Pass::Along) reads(p, {own(Own), in(Need, ViewLists)});
        break;
      case Pass::Each:
      case Pass::Half:
      case Pass::Quarter:
        reads(p, {own(Queue)}, indirect), reads(p, {own(Posed_), own(Tiles), own(Come), own(Own), in(Need, ViewLists)}), view();
        if (panes) reads(p, {own(PaneCome), own(PaneOwn), own(Pane), own(PaneDiscs), own(PaneSets), own(PaneBounds)});
        if (things) reads(p, {own(Apart), in(Mirrored, MirrorsPlace), in(Mirrored, MirrorsWhose)});
        if (mirrors) reads(p, {in(Mirrored, MirrorsTint), in(Mirrored, MirrorsTurn0), in(Mirrored, MirrorsTurn1), in(Mirrored, MirrorsWhen), in(Mirrored, MirrorsTiles)});
        if (pane_things) reads(p, {in(PaneMirrored, MirrorsPlace), in(PaneMirrored, MirrorsWhose)});
        if (pane_mirrors) reads(p, {in(PaneMirrored, MirrorsTint), in(PaneMirrored, MirrorsTurn0), in(PaneMirrored, MirrorsTurn1), in(PaneMirrored, MirrorsWhen), in(PaneMirrored, MirrorsTiles)});
        if ((things || pane_things) && step.pass == Pass::Each) writes(p, {own(Glow), own(Over)});
        if (step.pass == Pass::Each) writes(p, {own(Near0), own(Far0), own(None0)});
        else if (step.pass == Pass::Half) writes(p, {own(Near1), own(Far1), own(None1)});
        else writes(p, {own(Near2), own(Far2), own(None2)});
        pixel = 1'000'000;
        break;
      case Pass::Together:
        reads(p, {own(Tiles), own(State), own(Disc), own(Near), own(Far), own(Sets), own(Come), in(Light, Ow), in(Light, S), in(Light, Edge), in(Light, Store), in(Need, ViewMotion)});
        if (panes) reads(p, {in(Glass, GlassNear), in(Glass, GlassOw), in(Glass, GlassS), own(PaneFocus), own(PaneCome)});
        for (U s = Near0; s <= FocusMore; ++s) reads(p, {own(s)});
        if (things || pane_things) reads(p, {own(Glow), own(Over)});
        if (things) reads(p, {own(Apart), in(Mirrored, MirrorsWhose)});
        writes(p, {SlotRef::output(graph::Port::Main, Ow), SlotRef::output(graph::Port::Main, S), SlotRef::output(graph::Port::Main, Edge)});
        pixel = 200'000;
        break;
      default: throw std::logic_error("lens: no such pass");
    }
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel)}}, 1};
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
  const auto& mirrors = c.nodes.front()->inputs;
  if (mirrors[Mirrored].empty() || !lens_things()) s.absent.push_back(Apart); else s.extents[Apart] = s.extents[Near];
  if ((mirrors[Mirrored].empty() && mirrors[PaneMirrored].empty()) || !lens_things()) s.absent.push_back(Glow), s.absent.push_back(Over); else s.extents[Glow] = s.extents[Over] = {c.width, c.height};
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (drawn(c.frame))  // lens.slang's `below`
    for (U k : {Near, Far, Near0, Far0, Near1, Far1, Near2, Far2, Focus, Pane, PaneFocus})
      if (!std::ranges::contains(s.absent, k)) s.extents[k][1] *= 2;
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the lens's lists exceed the contiguous byte limit";
  return s;
}

// The places of 4 x 4 pixels, kLensPlaces of each: of the lens one run of an even sequence, and moments. The k-th points of all 16 lie near
// each other, so that threads side by side read side by side. A pixel's own moments are spread evenly over the shutter and have nothing
// to do with where its points lie.
std::array<std::array<float, 4>, 16 * kLensPlaces> places(U n) {
  constexpr double kPi = std::numbers::pi;
  std::array<std::array<float, 4>, 16 * kLensPlaces> out{};
  std::uint64_t seed = 12345;
  const auto below = [&](std::size_t m) { return seed = seed * 6364136223846793005ull + 1442695040888963407ull, std::size_t((seed >> 33) % m); };
  for (U turn = 0; turn < 16; ++turn) {
    std::vector<std::array<double, 2>> mine;
    for (U k = 0; k < n; ++k) {
      const double i = turn * n + k, x = 2 * std::fmod(.5 + i * .7548776662466927, 1.) - 1, y = 2 * std::fmod(.5 + i * .5698402909980532, 1.) - 1;
      const bool wide = std::abs(x) > std::abs(y);
      const double r = wide ? x : y, a = r == 0 ? 0 : wide ? kPi / 4 * (y / x) : kPi / 2 - kPi / 4 * (x / y);
      mine.push_back({r * std::cos(a), r * std::sin(a)});
    }
    const std::span at(out.data() + turn * n, n);
    for (U k = 0; k < n; ++k) {  // each takes, of those left, the one nearest to the first pixel's
      const auto far = [&](const std::array<double, 2>& p) { return turn ? std::hypot(p[0] - out[k][0], p[1] - out[k][1]) : 0; };
      const auto best = turn ? std::ranges::min_element(mine, {}, far) : mine.begin();
      at[k] = {float((*best)[0]), float((*best)[1]), 0, 0};
      mine.erase(best);
    }
    std::array<U, kLensPlaces> now{}, kept{};
    for (U k = 0; k < n; ++k) now[k] = k;
    double least = 1e9;
    for (U t = 0; t < 4000; ++t) {
      for (std::size_t k = n; k > 1; --k) std::swap(now[k - 1], now[below(k)]);
      double sx = 0, sy = 0, sr = 0, s2 = 0;
      for (U k = 0; k < n; ++k) {
        const double w = (now[k] + .5) / n - .5, x = at[k][0], y = at[k][1];
        sx += w * x, sy += w * y, sr += w * (x * x + y * y), s2 += (w * w - 1. / 12) * (x + y);
      }
      if (const double bad = std::abs(sx) + std::abs(sy) + .5 * std::abs(sr) + .5 * std::abs(s2); bad < least) least = bad, kept = now;
    }
    for (U k = 0; k < n; ++k) at[k][2] = float((kept[k] + ((turn % 4) * 4 + turn / 4 + .5) / 16) / n);
  }
  return out;
}

const std::array<std::array<float, 4>, 16 * kLensPlaces>& where(U n) {  // for n of them: kLensPlaces or half as many
  const auto of = [](U n) {
    auto out = places(n);
    const auto points = lens_points();
    for (auto& at : out) at[3] = float(std::ranges::min_element(points, {}, [&](const auto& p) { return std::hypot(p[0] - at[0], p[1] - at[1]); }) - points.begin());
    return out;
  };
  static const auto all = of(kLensPlaces), half = of(kLensPlaces / 2);
  return n == kLensPlaces ? all : half;
}

// Trial: PLD_TABLES=directory: the tables of files k0.2 to k2.8 there, by the pixel.
const std::array<std::array<std::array<std::array<float, 4>, 16 * kLensPlaces>, 3>, 3>& tables() {
  static const auto all = [] {
    std::array<std::array<std::array<std::array<float, 4>, 16 * kLensPlaces>, 3>, 3> out{};
    const char* said = std::getenv("PLD_TABLES");
    const auto points = lens_points();
    for (U k = 0; k < 3; ++k) for (U l = 0; l < 3; ++l) {
      const U n = 2u << l;
      std::vector<std::array<float, 4>> at(16 * n);
      FILE* in = std::fopen((std::string(said ? said : "t2") + "/k" + std::to_string(k) + "." + std::to_string(n)).c_str(), "r");
      if (!in) throw std::runtime_error("no table");
      for (auto& p : at) if (std::fscanf(in, "%f %f %f", &p[0], &p[1], &p[2]) != 3) throw std::runtime_error("a short table");
      std::fclose(in);
      // As many of them to each of engine.lens.mirrors' points.
      const auto far = [&](U i, U j) { return std::pow(at[i][0] - points[j][0], 2) + std::pow(at[i][1] - points[j][1], 2); };
      std::vector<U> whose(16 * n);
      for (U i = 0; i < 16 * n; ++i) whose[i] = i % 8;
      for (bool better = true; better;) {
        better = false;
        for (U a = 0; a < 16 * n; ++a) for (U b = 0; b < a; ++b) if (far(a, whose[b]) + far(b, whose[a]) < far(a, whose[a]) + far(b, whose[b]) - 1e-9) std::swap(whose[a], whose[b]), better = true;
      }
      for (U i = 0; i < 16 * n; ++i) at[i][3] = float(whose[i]);
      for (U y = 0; y < 4; ++y) for (U x = 0; x < 4; ++x) {
        const U ex = (x ^ y) & 3, turn = (ex & 1) | (y & 1) << 1 | (ex & 2) << 1 | (y & 2) << 2;
        std::vector<std::array<float, 4>> mine(at.begin() + (y * 4 + x) * n, at.begin() + (y * 4 + x + 1) * n);
        std::ranges::sort(mine, {}, [](const auto& p) { return p[3]; });
        std::ranges::copy(mine, out[k][l].begin() + turn * n);
      }
    }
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
  n.small = small();
  n.where = tables();
  if (const char* said = std::getenv("PLD_LEVELS")) std::sscanf(said, "%f,%f,%f,%f", &n.levels[0], &n.levels[1], &n.levels[2], &n.levels[3]);  // trial
  if (const char* put = std::getenv("PLD_PUT")) {  // trial: the light in place of what the lens makes of it
    if (auto* from = std::fopen(put, "rb")) n.pad0 = 40, (void)std::fread(c.stream[Values].data() + sizeof n, 16, std::size_t(f.width()) * f.height(), from), std::fclose(from);
  }
  if (const char* debug = std::getenv("PLD_DBG")) n.pad0 = U(std::atoi(debug));  // trial
  std::memcpy(c.stream[Values].data(), &n, sizeof n);
  put_motions(data, 0, {width, height}, c.stream[Posed_]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c) {
  const bool panes = !c.nodes.front()->inputs[Glass].empty();
  const bool mirrors = !c.nodes.front()->inputs[Mirrored].empty(), pane_mirrors = !c.nodes.front()->inputs[PaneMirrored].empty();
  const auto [pass, which, pane] = order(panes)[c.template_index];
  if (pass == Pass::ClearState) return void(c.list.fill(c.pass, 0, kState, 0));
  if (pass == Pass::ClearQueue) return void(c.list.fill(c.pass, 0, kQueueHead, 0));
  if (pass == Pass::ClearStore) return void(c.list.fill(c.pass, 0, kRecord, 0));  // no pixel has samples of its own
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const auto address = [&](SlotRef s) { return by.if_named(s); };
  const auto handle = [&](SlotRef s) { return c.names(s) ? by.handle(s) : 0; };
  const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
  Refs r{address(own(Values)), address(own(Posed_)), address(own(Chunks)), address(in(Seen, SurfacesRest)), address(in(Light, Store)),
               address(own(Own)), address(own(Come)), address(own(First)), address(own(Tiles)), address(own(Queue)), address(own(State)), 0,
               address(own(PaneOwn)), address(own(PaneCome)), address(own(PaneFirst)), address(in(Open, LensEdges)), (panes ? 1u | (display_glass(c.frame) ? 2u : 0u) : 0u) | (mirrors ? 4u : 0u) | (pane_mirrors ? 8u : 0u) | (mirrors && lens_things() ? 16u : 0u) | (pane_mirrors && lens_things() ? 32u : 0u),
               address(in(Mirrored, MirrorsTiles)), address(in(PaneMirrored, MirrorsTiles)),
               handle(in(Seen, SurfacesK)), handle(in(Seen, SurfacesS)), handle(in(Seen, SurfacesMore)), handle(in(Light, S)), handle(in(Light, Ow)), handle(in(Light, Edge)),
               handle(in(Behind, SurfacesK)), handle(in(Behind, SurfacesS)), handle(in(BehindLight, S)), handle(in(BehindLight, Ow)),
               handle(own(Near)), handle(own(Far)), handle(own(Disc)), handle(own(Sets)), handle(own(Bounds)),
               handle(own(Near0)), handle(own(Far0)), handle(own(None0)),
               handle(own(Near1)), handle(own(Far1)), handle(own(None1)), handle(own(Near2)), handle(own(Far2)), handle(own(None2)), handle(own(Focus)), handle(own(FocusMore)), handle(own(PaneFocus)),
               handle(out(Ow)), handle(out(S)), handle(out(Edge)),
               handle(in(Glass, GlassLight)), handle(in(Glass, GlassDisplay)), handle(in(Glass, GlassNear)), handle(in(Glass, GlassOw)), handle(in(Glass, GlassS)),
               handle(own(Pane)), handle(own(PaneDiscs)), handle(own(PaneSets)), handle(own(PaneBounds)),
               handle(in(Mirrored, MirrorsLight)), handle(in(Mirrored, MirrorsPlace)), handle(in(Mirrored, MirrorsWhose)), handle(in(PaneMirrored, MirrorsPlace)), handle(in(PaneMirrored, MirrorsWhose)),
               handle(own(Apart)), handle(own(Glow)), handle(own(Over)),
               handle(in(Mirrored, MirrorsTint)), handle(in(Mirrored, MirrorsTurn0)), handle(in(Mirrored, MirrorsTurn1)), handle(in(PaneMirrored, MirrorsTint)), handle(in(PaneMirrored, MirrorsTurn0)), handle(in(PaneMirrored, MirrorsTurn1)), handle(in(Mirrored, MirrorsWhen)), handle(in(PaneMirrored, MirrorsWhen)), handle(in(Need, ViewMotion)), c.device.samplerHandle({})};
  const U around = data_of(c.frame).margin;
  if (const Address lists = address(in(Need, ViewLists))) r.ways = lists + kAllThings * Address(tiles(c.width + 2 * around)) * tiles(c.height + 2 * around);
  if (pane) r.place = r.pane_place, r.discs = r.pane_discs, r.sets = r.pane_sets, r.bounds = r.pane_bounds, r.own = r.pane_own, r.come = r.pane_come, r.first = r.pane_first;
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
    case Pass::Own: over(width, height, kTile); break;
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
        const U kernels = shown ? kDrawnAsks : (lens_things() && (mirrors || pane_mirrors) ? kThingsAsks : 0) + 3 * under;
        const Push asked{row.address, under, 0};
        e->dispatchIndirect(c.pipelines[kAsks + kernels + U(pass) - U(Pass::Each)], &asked, sizeof asked, by.use(own(Queue)), 16 * (kClasses * under + 1 + U(pass) - U(Pass::Each)));
      }
      break;
    default: e->dispatchIndirect(run, &p, sizeof p, by.use(own(Queue)), 16 * (U(pass) - U(Pass::Focus)));
  }
  e->end();
}

}  // namespace

bool lens_things() {
  static const bool on = std::getenv("PLD_THINGS") != nullptr;
  return on;
}
std::array<std::array<float, 2>, 8> lens_points() {
  static_assert(kLensPlaces == 8);
  static const auto all = places(kLensPlaces);
  std::array<std::array<float, 2>, 8> out{};
  for (U turn = 0; turn < 16; ++turn)
    for (U k = 0; k < kLensPlaces; ++k)
      for (U a = 0; a < 2; ++a) out[k][a] += all[turn * kLensPlaces + k][a] / 16;
  return out;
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
  static const double least = std::getenv("PLD_APART") ? std::atof(std::getenv("PLD_APART")) : 1;  // px between their discs
  float most = 0;
  for (const scene::CameraStep& c : v.steps)
    if (const auto d = discs_of(c, height)) most = std::max(most, float(least * raster_depth(c)[1] / d->kr));
  return most;
}
bool lens_shows(const scene::View& v, std::uint32_t height) {
  static const bool forced = std::getenv("PLD_ALWAYS") != nullptr;  // trial
  if (forced && discs_of(v.steps.front(), height)) return true;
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
  x.outputs = [](const SizeContext&) { return std::vector<std::vector<Address>>{{0, 0, 0, kRecord}}; };
  x.sizes = sizes;
  x.cpu = upload;
  x.record = record;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kLens, gpu::DeviceClass::VulkanCore, {kLens}, &error));
}

}  // namespace palladion::render::view3d
