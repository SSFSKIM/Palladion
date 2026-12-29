// engine.shutter.lookup (shutter.h).
#include <array>
#include <bit>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/air_over.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "codes_step.h"
#include "moment_step.h"
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(FinishGivenPush) == shaders::push::view_motion::given::size);
enum Port : U { Formulas, Motion, Lit, Below, Overlay, Layer, Seen, Pictures, Lines, SheetLight /* shadows::add_swept_light's */, Air };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
// In the member for draws that change their shape, last, what draws the motion of those in the layer under the nearest.
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, Queue, FinishedOw, FinishedS, kPlain, Shapes = kPlain, ShapeDepth, ShapeMeshes, kShaped };
enum Pass : U { ShapesBelow, MoveBelow, Finish, Views, ClearQueue, File, ClearVaried, Shade, ShadeOver, Codes,
                // The cards read as pictures (moment_step.h).
                CardAddresses, ClearBins, CardBins, CardRanks, ClearRanks, CardRanksLater, CardRanksUnder, ClearCards, CardTiles, CardLight };
constexpr const char* kNames[] = {"shapes.under", "moved.under", "finish", "views.given", "clear.queue", "tiles", "clear.varied", "picture", "overlays", "codes",
                                  "cards.addresses", "cards.clear", "cards.bins", "cards.ranks0", "cards.clear.ranks1", "cards.ranks1", "cards.ranks.under", "cards.clear.tiles", "cards.tiles", "cards.light"};
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsFinish, CsFinishOne, Tiles, Kernels = Tiles + tile_sort::kPipelines /* one for each kind, by the lights and then for bare tiles */,
                    CsOver = Kernels + 4 * tile_sort::kBoth, CsOverGlass, CsPlaces, CsPlacesGlass, CsOverOne, CsOverGlassOne, CsPlacesOne, CsPlacesGlassOne, DrawShape, DrawShapeCopies, kPipelines };
// Behind all others, where a frame's cards are read as pictures: moment_step's, then these, whose kernels are of two modules
// for each light, the one's for frames in which some card leans.
enum CardPipeline : U { CsCards = moment_step::kPipelines, CsCovered, CsAmong, CsAmongStill, CsOverCards, kOneCards = CsOverCards + 1 - CsCovered };
// And behind all of those the same and AskLight's for a frame some of whose cards stand in the scene's light.
constexpr U kLitCards = CsCovered + 4 * kOneCards, kLitLight = kLitCards + 4 * kOneCards;
constexpr const char* kCardKernels[] = {"csCovered", "csAmong", "csAmongStill", "csOverCards"};
static_assert(std::size(kCardKernels) == kOneCards && CsAmong - CsCovered == tile_sort::kAmongCards - tile_sort::kCovered && CsAmongStill - CsCovered == tile_sort::kAmongStill - tile_sort::kCovered);

struct Member {
  bool shapes = false;  // for the frames with a surface that changes its shape
  U bits = 0;           // of an encoder's samples, which its form writes in the picture's place (codes_step.h); 0 for the node itself
  U codes_slots() const { return shapes ? kShaped : kPlain; }
  U codes_pipelines() const { return shapes ? kPipelines : DrawShape; }
  // The cards' own slots, moment_step's and then the tiles' kinds with them; and their pipelines.
  U cards_slots() const { return codes_slots() + (bits ? codes_step::kSlots : 0); }
  U kinds_slot() const { return cards_slots() + moment_step::kSlots; }
  U cards_pipelines() const { return codes_pipelines() + (bits ? codes_step::pipelines(2) : 0); }
};
struct Asked {
  bool below, glass, shapes, codes, cards, air;
  U lines;  // how many pictures of lines
  template <class N>
  Asked(const N& n, const Member& m) : below(!n.inputs[Below].empty()), glass(!n.inputs[Layer].empty()), shapes(m.shapes), codes(m.bits > 0), cards(!n.inputs[Pictures].empty()), air(!n.inputs[Air].empty()), lines(U(n.inputs[Lines].size())) {}
};
std::vector<Pass> order(const Asked& a) {
  std::vector<Pass> out;
  if (a.cards)
    for (Pass p : {CardAddresses, ClearBins, CardBins, CardRanks, ClearRanks, CardRanksLater}) out.push_back(p);
  if (a.below && a.shapes) out.push_back(ShapesBelow);
  if (a.below) out.push_back(MoveBelow);
  if (a.below && a.cards) out.push_back(CardRanksUnder);
  if (a.glass) out.push_back(Finish);
  out.push_back(Views);
  if (a.cards)
    for (Pass p : {ClearCards, CardTiles, CardLight}) out.push_back(p);
  for (Pass p : {ClearQueue, File}) out.push_back(p);
  for (Pass p : {ClearVaried, Shade, ShadeOver}) out.push_back(p);
  if (a.codes) out.push_back(Codes);
  return out;
}

SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef motion(U component) { return moved(1, component); }  // engine.shutter.motion's
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }
// The tiles once more, now that the overlay is known; their kinds are the motion's.
tile_sort::Where tiles_at(const Member& m, bool cards, bool air) {
  tile_sort::Where at = {.values = SlotRef::own(Values), .own = {}, .lists = {}, .counts = {}, .given = {}, .over = {}, .kinds = motion(ViewKinds),
                                 .queue = SlotRef::own(Queue), .second = {}, .finished = {}, .overlays = SlotRef::own(Refs), .cards = {}, .kept = {}, .air = {}};
  if (air) at.air = SlotRef::input(Air, 0, AirWords);
  if (cards) at.cards = SlotRef::own(m.cards_slots() + moment_step::Tiles), at.kept = SlotRef::own(m.kinds_slot());
  return at;
}
SlotRef seen_of(U view, U component) { return SlotRef::input(Seen, std::int32_t(view), component); }
// The tiles' kinds, as the picture's kernels have them.
SlotRef kinds_of(const Member& m, bool cards) { return cards ? SlotRef::own(m.kinds_slot()) : motion(ViewKinds); }
constexpr Address kCardsAt = (kViews + 1) * kGivenRef + kRefsEnd;

// The lines' pictures (LinedRef), behind the cards' records in Refs.
constexpr Address kLinedAt = kCardsAt + kCardsRef;
static_assert(sizeof(LinedRef) % kOverlayRef == 0);
constexpr Address kAiredAt = kLinedAt + sizeof(LinedRef);  // and the air's, a pair of addresses

Fragment plan(std::span<const NodeShape> nodes, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const bool shapes = member.shapes;
  const Asked asked(nodes.front(), member);
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* role, gpu::Format format) { return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
  f.slots = {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"motions", Bytes, Stream}, {"chunks", Bytes, Stream},
             texture("under.motion", gpu::Format::RG16Float), texture("under.near", gpu::Format::RG32Uint), {"varied"}, {"queue"},
             texture("finished", gpu::Format::RGBA16Float), texture("finished.s", gpu::Format::RGBA16Float)};
  if (shapes)
    f.slots.insert(f.slots.end(), {{"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}, {"shapes.meshes", Bytes, Stream}});
  const U codes = member.codes_slots();
  if (member.bits) codes_step::add_slots(f);
  const U cards = member.cards_slots();
  if (asked.cards) std::ranges::copy(moment_step::slots(), std::back_inserter(f.slots)), f.slots.push_back({"kinds"});
  const auto& pictures = nodes.front().inputs[Pictures];
  const auto each_picture = [&](PassTemplate& p) {
    for (U e = 0; e < pictures.size(); ++e)
      if (pictures[e].first_same == e) p.uses.push_back({SlotRef::input(Pictures, std::int32_t(e)), Read, cs});
  };
  const auto card = [&](U s, gpu::Access a, U stage = cs) { return UseTemplate{SlotRef::own(cards + s), a, stage}; };
  const auto fill_card = [&](U s) { return PassTemplate{"", gpu::PassKind::Fill, 0, Axis::None, {card(s, Write, copy)}, {}, {}}; };
  // What a kernel reads the cards themselves by.
  const auto card_uses = [&](PassTemplate& p) {
    for (U s : {moment_step::Stream, moment_step::Ref, moment_step::Bins}) p.uses.push_back(card(s, Read));
    each_picture(p);
    for (U e = 0; e < nodes.front().inputs[SheetLight].size(); ++e) p.uses.push_back({SlotRef::input(SheetLight, std::int32_t(e)), Read, cs});
  };
  const SlotRef drawn = member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output();
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto compute = [](std::vector<UseTemplate> uses, U dispatches, Address pixel_fs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  const auto& overlays = nodes.front().inputs[Overlay];
  const U views = asked.below ? kViews + 1 : kViews;
  const auto over = [&](PassTemplate& p) {
    for (U k = 0; k < overlays.size(); ++k) {
      p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels), Read, cs});
      if (overlays[k].form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles), Read, cs});
    }
  };
  const auto seen = [&](PassTemplate& p) {
    for (U v = 0; v < kViews; ++v)
      for (U k : {ViewNear, ViewMotion}) p.uses.push_back({moved(v, k), Read, cs});
    for (U v = 0; v < views; ++v)
      for (U k : {Ow, S, Edge, Store}) p.uses.push_back({lit(v, k), Read, cs});
    for (U v = 0; asked.glass && v < kViews; ++v) {
      p.uses.push_back({moved(v, ViewGlass), Read, cs});
      for (U k : {GlassLight, GlassDisplay, GlassNear, GlassOw, GlassS, GlassEdge, GlassStore}) p.uses.push_back({layer(v, k), Read, cs});
    }
    if (asked.glass) p.uses.push_back(own(FinishedOw, Read, cs)), p.uses.push_back(own(FinishedS, Read, cs));
    if (asked.below) p.uses.push_back(own(BelowMotion, Read, cs)), p.uses.push_back(own(BelowNear, Read, cs));
    for (U e = 0; e < asked.lines; ++e)
      for (U k = 0; k < line_pictures(nodes.front().inputs[Lines][e].form); ++k) p.uses.push_back({SlotRef::input(Lines, std::int32_t(e), k), Read, cs});
    if (asked.cards) {
      for (U v = 0; v < kViews; ++v)
        for (U s : {moment_step::ranks(v), moment_step::front(v), moment_step::behind(v)}) p.uses.push_back(card(s, Read));
      if (asked.below) for (U s : {moment_step::RanksUnder, moment_step::BehindUnder}) p.uses.push_back(card(s, Read));
      p.uses.push_back({seen_of(0, DrawnDepth), Read, cs});
    }
    if (asked.air) for (U k : {AirWords, AirKnots}) p.uses.push_back({SlotRef::input(Air, 0, k), Read, cs});
    over(p);
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), {motion(ViewLists), Read, cs}, {kinds_of(member, asked.cards), Read, cs}, own(Queue, Read, indirect), {drawn, to, cs}}, shades, 1'000'000);
    seen(p);
    if (asked.cards) card_uses(p), p.uses.push_back(card(moment_step::Tiles, Read)), p.uses.push_back(card(moment_step::Light, Read));
    return p;
  };
  const auto ranks = [&](U v) {
    auto p = compute({card(moment_step::Ref, Read), card(moment_step::Stream, Read), card(moment_step::Spans, v ? ReadWrite : Write), {seen_of(v, DrawnDepth), Read, cs},
                      card(moment_step::ranks(v), v ? ReadWrite : Write), card(moment_step::front(v), Write), card(moment_step::behind(v), Write)}, 1, v ? 10'000 : 50'000);
    for (U k : {Ow, S, Edge, Store}) p.uses.push_back({lit(v, k), Read, cs});
    if (v) p.uses.push_back({moved(0, ViewTiles), Read, indirect});
    if (asked.glass) p.uses.push_back({layer(v, GlassNear), Read, cs});
    return p;
  };
  const auto fill = [&](U s) { return PassTemplate{"", gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}}; };
  const auto pass = [&](Pass which) -> PassTemplate {
    switch (which) {
      case ShapesBelow: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(Shapes, Write, gpu::kStageColorTarget), own(ShapeDepth, Write, gpu::kStageDepthTarget), own(Motions, Read, gpu::kStageVertex), own(ShapeMeshes, Read, gpu::kStageVertex)}, {}, {}, ShapeMeshes};
        shape_uses(p, nodes.front());
        p.uses.push_back({moved(0, ViewNear), Read, gpu::kStageFragment});
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case MoveBelow: {
        auto p = compute({own(Motions, Read, cs), own(Chunks, Read, cs), {motion(ViewTiles), Read, indirect}, own(BelowMotion, Write, cs), own(BelowNear, Write, cs)}, 1, 50'000);
        shape_uses(p, nodes.front(), cs);
        if (shapes) p.uses.push_back(own(Shapes, Read, cs));
        for (U k : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Below, 0, k), Read, cs});
        return p;
      }
      case Finish: {
        auto p = compute({{moved(0, ViewQueue), Read, indirect}, own(FinishedOw, Write, cs), own(FinishedS, Write, cs)}, 1, 50'000);
        for (U k : {Ow, S}) p.uses.push_back({lit(0, k), Read, cs});
        for (U k : {GlassNear, GlassOw, GlassS}) p.uses.push_back({layer(0, k), Read, cs});
        return p;
      }
      case Views: {
        auto p = compute({own(Refs, Write, cs)}, 2 * views + 1 + U(overlays.size()) + (asked.lines ? U(sizeof(LinedRef) / kOverlayRef) : 0) + U(asked.air) + (asked.cards ? 1 + 2 * views : 0), 0);
        seen(p);
        if (asked.cards) p.uses.push_back(card(moment_step::Ref, Read));
        // The surfaces given as a formula are in the views already. A form has to name what it is given (graph::FusedForm).
        const auto& surfaces = nodes.front().inputs[Formulas];
        for (U k = 0; member.bits && k < surfaces.size(); ++k)
          if (surfaces[k].first_same == k) p.uses.push_back({SlotRef::input(Formulas, std::int32_t(k)), Read, cs});
        return p;
      }
      case ClearVaried: return fill(Varied);
      case ClearQueue: return fill(Queue);
      case File: {
        auto p = tile_sort::uses(tile_sort::Pass::File, tiles_at(member, asked.cards, asked.air), 1, false);
        over(p);
        return p;
      }
      case Shade: {
        auto p = picture(tile_sort::lists(tile_sort::with_overlays({asked.glass, asked.cards}, overlays)), Write);
        p.uses.push_back(own(Varied, ReadWrite, cs));
        if (member.bits) codes_step::add_uses(p, codes, Write);
        return p;
      }
      case ShadeOver: {
        auto p = picture(overlays.size() > 1 ? 2 : 1, ReadWrite);
        p.uses.push_back(own(Varied, Read, indirect));
        return p;
      }
      case Codes: return codes_step::pass(codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {asked.glass, asked.cards, !overlays.empty()});
      case CardAddresses: {
        // Those that later passes fill are written as far as the graph is told: from here on they have to stay where they are.
        auto p = compute({card(moment_step::Stream, Read)}, 1, 0);
        for (U s : {moment_step::Ref, moment_step::Bins, moment_step::Tiles, moment_step::Light, moment_step::Spans}) p.uses.push_back(card(s, Write));
        each_picture(p);
        for (U e = 0; e < nodes.front().inputs[SheetLight].size(); ++e) p.uses.push_back({SlotRef::input(SheetLight, std::int32_t(e)), Read, cs});
        p.uses.push_back(card(moment_step::Table, Read));
        p.table = cards + moment_step::Table;
        return p;
      }
      case ClearBins: return fill_card(moment_step::Bins);
      case CardBins: {
        auto p = compute({}, moment_step::kMostSorts, 0);
        card_uses(p), p.uses[2].access = ReadWrite;
        p.cost->counts = {{"card tiles", Cost::Fs::fs(400'000)}};
        return p;
      }
      case ClearRanks: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {card(moment_step::ranks(1), Write, gpu::kStageColorTarget)}, {}, {}};
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {}};
        return p;
      }
      case CardRanks: return ranks(0);
      case CardRanksLater: return ranks(1);
      case CardRanksUnder:
        return compute({card(moment_step::Ref, Read), card(moment_step::Stream, Read), {motion(ViewTiles), Read, indirect}, own(BelowNear, Read, cs),
                        card(moment_step::RanksUnder, Write), card(moment_step::BehindUnder, Write)}, 1, 10'000);
      case ClearCards: return fill_card(moment_step::Tiles);
      case CardTiles: {
        auto p = compute({own(Values, Read, cs), own(Refs, Read, cs), {motion(ViewLists), Read, cs}, {motion(ViewKinds), Read, cs}, card(moment_step::Tiles, ReadWrite), card(moment_step::Spans, Read)}, 1, 10'000);
        card_uses(p);
        return p;
      }
      case CardLight: {
        auto p = compute({card(moment_step::Tiles, Read, indirect), card(moment_step::Light, Write)}, 1, 300'000);
        card_uses(p);
        if (!nodes.front().inputs[SheetLight].empty())  // the picture's push, for its look
          for (U s : {Tables, Values, Refs}) p.uses.push_back(own(s, Read, cs));
        return p;
      }
    }
    throw std::logic_error("shutter lookup: no such pass");
  };
  for (const Pass which : order(asked)) {
    f.passes.push_back(pass(which));
    f.passes.back().name = "shutter." + std::string(kNames[which]);
  }
  return f;
}

std::string mismatch(const SizeContext& c) {
  const auto& n = *c.nodes.front();
  const auto& p = n.params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || !f.producers.shutter || f.producers.shutter->view != view || view->source != f.description || view->width != c.width || view->height != c.height)
    return "the shutter's lookup has no prepared data, or another frame's";
  if (p[View].hash != f.description->view->hash || p[Scene].hash != f.description->scene3->hash || p[Steps].u != view->view3d.steps3d)
    return "the shutter does not match the prepared description";
  if (const std::size_t k = n.inputs[Overlay].size(); !overlays_fit(k)) return "the shutter takes one overlay, or two, four or eight";
  if (n.inputs[Motion].size() != kViews) return "the shutter takes the motion of each of its views";
  if (n.inputs[Below].size() > 1 || n.inputs[Lit].size() != kViews + n.inputs[Below].size()) return "the shutter takes two lit views, and one of the layer under the first with its surfaces";
  if (n.inputs[Layer].size() != (has_layer(c.frame) ? kViews : 0)) return "the shutter takes a transparent layer for each of its views where the frame has any";
  if ((pictures_of(c.frame) != nullptr) != !n.inputs[Pictures].empty() || n.inputs[Seen].size() != (n.inputs[Pictures].empty() ? 0 : kViews)) return "the shutter takes its views' raster where cards are read as pictures";
  if (const CardPictures* all = pictures_of(c.frame); n.inputs[SheetLight].size() != (all && !all->swept.empty() ? 3 : 0)) return "the shutter takes the light on the cards that stand in the scene's, where some do";
  if (n.inputs[Formulas].size() != view->view3d.products()) return "the shutter's surfaces do not match the prepared description";
  if (n.inputs[Air].size() != (f.description->scene3->densities.empty() ? 0 : 1)) return "the shutter takes what the air makes of its light where the frame has something in its air";
  if (!n.inputs[Air].empty() && !n.inputs[Pictures].empty()) return "cards are read as pictures where nothing is in the air";
  if (n.inputs[Lines].size() != std::size_t(std::popcount(lined_of(*f.description)))) return "the shutter takes a picture of each kind of lines that the frame has";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  const bool shapes = member.shapes;
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const Asked asked(*c.nodes.front(), member);
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  s.slots.assign(member.codes_slots() + (member.bits ? codes_step::kSlots : 0), 0);
  s.extents.assign(s.slots.size(), {0, 0});
  if (member.bits) codes_step::sizes(c, member.bits, member.codes_slots(), s);
  if (!s.error.empty()) return s;
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params) + (member.bits ? codes_step::kCoding : 0);
  s.slots[Refs] = kAiredAt + kOverlayRef;
  if (asked.cards) {
    const auto& pictures = *pictures_of(c.frame);
    moment_step::sizes(pictures, {c.width, c.height, margin, width, height}, member.cards_slots(), s);
    s.slots.push_back(Address(tiles(width)) * tiles(height) * 4), s.extents.push_back({0, 0});
    s.counts.push_back({"card tiles", pictures.tiles, std::nullopt});
  }
  s.slots[Motions] = asked.below ? motion_bytes(*f.producers.shutter, 0) : 4;
  s.slots[Chunks] = asked.below ? (2 + Address(f.producers.view->triangle_ids().chunks)) * 4 : 4;
  s.extents[BelowMotion] = s.extents[BelowNear] = asked.below ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.extents[FinishedS] = asked.glass ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.extents[FinishedOw] = asked.glass && !one_light(c.frame) ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.slots[Queue] = tile_sort::queue_bytes(Address(tiles(width)) * tiles(height));
  s.slots[Varied] = pixels_bytes(c.width, c.height, Address(tiles(width)) * tiles(height));
  if (shapes) {
    s.slots[ShapeMeshes] = shape_meshes(*f.producers.view);
    s.extents[Shapes] = s.extents[ShapeDepth] = {width, height};
    Address corners = 0;
    for (U draw : f.producers.shutter->changing) corners += f.producers.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c, const ShutterOptions& with, const Member& member) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  regions::composite_step::upload(c, Tables);
  const Asked asked(*c.nodes.front(), member);
  const U steps = c.nodes.front()->params[Steps].u, width = f.width() + 2 * data.margin, height = f.height() + 2 * data.margin;
  Params p = params_of(c.frame, width, height, steps, with);
  // The nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (asked.glass) p.flags |= kLayered;
  else p.far = 0;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (member.bits) codes_step::put(f.width(), f.height(), member.bits, c.stream[Values].subspan(sizeof p));
  if (asked.cards) moment_step::upload(*pictures_of(c.frame), {f.width(), f.height(), data.margin}, c.stream[member.cards_slots() + moment_step::Stream]);
  if (!asked.below) return;
  put_motions(data, 0, {width, height}, c.stream[Motions]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c, const Member& member) {
  const bool shapes = member.shapes;
  const auto& node = *c.nodes.front();
  const Asked asked(node, member);
  const Pass pass = order(asked)[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin;
  const CardPictures* pictures = asked.cards ? pictures_of(c.frame) : nullptr;
  const U cards = member.cards_slots();
  const moment_step::Shape cards_shape{c.width, c.height, data.margin, width, height};
  const auto card = [&](U s) { return SlotRef::own(cards + s); };
  const auto kernel = [&](U k) { return c.pipelines[k + (asked.lines ? c.pipelines.size() / 2 : 0)]; };  // with_lines()
  const auto card_step = [&](U k) { return kernel(member.cards_pipelines() + k); };
  switch (pass) {
    case ClearBins: c.list.fill(c.pass, 0, moment_step::bin_bytes(*pictures, cards_shape), 0); return;
    case ClearCards: c.list.fill(c.pass, cards_shape.tiles() * sizeof(U), 16, 0); return;
    case ClearRanks: {  // nothing there: behind all of the cards
      gpu::Attachment target{.use = 0};
      target.clear[0] = float(moment_step::rank_of_nothing(*pictures));
      if (auto* e = c.list.render(c.pass, {&target, 1}, {})) e->end();
      return;
    }
    case ClearVaried: c.list.fill(c.pass, 0, kPixelHead, 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, tile_sort::kHead, 0); return;
    case ShapesBelow: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], 0, steps, width, height, false, 2);
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == CardAddresses) {
    std::vector<Address> slots;
    for (U s = 0; s <= moment_step::Spans; ++s) slots.push_back(by.address(card(s)));
    const float ranges[] = {depth_range(c.frame, part(0, steps).step), depth_range(c.frame, part(1, steps).step)};
    moment_step::record_addresses(*e, card_step(moment_step::WriteAddresses), c.table(*e), *pictures, cards_shape, slots, moment_step::products(*pictures, by, Pictures), ranges, moment_step::sheet_light(by, SheetLight));
    e->end();
    return;
  }
  if (pass == CardBins) {
    moment_step::record_bins(*e, card_step(moment_step::SortBins), *pictures, by.address(card(moment_step::Ref)));
    e->end();
    return;
  }
  const auto records = [&](SlotRef store) { return U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + by.use(store)].slot].bytes / 64)); };
  if (pass == CardRanks || pass == CardRanksLater) {
    const U v = pass == CardRanks ? 0 : 1;
    const bool one = one_light(c.frame);
    moment_step::GivenRankPush p{by.address(card(moment_step::Ref)), 0, by.address(lit(v, Store)), width, height, v, records(lit(v, Store)), asked.glass, one,
                                 by.handle(seen_of(v, DrawnDepth)), one ? 0 : by.handle(lit(v, Ow)), by.handle(lit(v, S)), by.handle(lit(v, Edge)), asked.glass ? by.handle(layer(v, GlassNear)) : 0,
                                 by.handle(card(moment_step::ranks(v))), by.handle(card(moment_step::front(v))), by.handle(card(moment_step::behind(v)))};
    if (!v) e->dispatch(card_step(moment_step::RankPixels), &p, sizeof p, tiles(width), tiles(height));
    else {
      p.tiles = by.address(moved(0, ViewTiles)) + kOpenWords * sizeof(U);
      e->dispatchIndirect(card_step(moment_step::RankPixels), &p, sizeof p, by.use(moved(0, ViewTiles)), 16);
    }
    e->end();
    return;
  }
  if (pass == CardRanksUnder) {
    const auto depth = raster_depth(camera_of(c.frame, part(0, steps).step));
    const moment_step::GivenUnderPush p{by.address(card(moment_step::Ref)), by.address(motion(ViewTiles)) + kOpenWords * sizeof(U), width, height, {depth[0], depth[1]},
                                        by.handle(SlotRef::own(BelowNear)), by.handle(card(moment_step::RanksUnder)), by.handle(card(moment_step::BehindUnder))};
    e->dispatchIndirect(card_step(moment_step::RankUnder), &p, sizeof p, by.use(motion(ViewTiles)), 16);
    e->end();
    return;
  }
  if (pass == CardTiles) {
    Push p;
    p.flags = asked.lines && !node.inputs[SheetLight].empty();  // LIT_OVER_LINES
    p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs)), p.lists = by.address(motion(ViewLists)), p.kinds = by.address(motion(ViewKinds));
    e->dispatch(card_step(CsCards), &p, sizeof p, (tiles(width) * tiles(height) + 63) / 64);
    e->end();
    return;
  }
  const bool in_light = !node.inputs[SheetLight].empty();
  if (pass == CardLight && in_light) {
    Push p;
    p.flags = f.look() << 8 | 1, p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs));
    e->dispatchIndirect(card_step(kLitLight), &p, sizeof p, by.use(card(moment_step::Tiles)), cards_shape.tiles() * sizeof(U));
    e->end();
    return;
  }
  if (pass == CardLight) {
    const Address words = cards_shape.tiles() * sizeof(U);
    const moment_step::LightPush p{by.address(card(moment_step::Ref)), by.address(card(moment_step::Tiles)) + words, tiles(width), tiles(height), data.margin, 0};
    e->dispatchIndirect(card_step(moment_step::AskLight), &p, sizeof p, by.use(card(moment_step::Tiles)), words);
    e->end();
    return;
  }
  if (pass == MoveBelow) {
    const auto seen = [&](U component) { return SlotRef::input(Below, 0, component); };
    const Part q = part(0, steps);
    const auto& eye = camera_of(c.frame, q.step);
    const auto depth = raster_depth(eye);
    const CopiedChunks copied = copied_chunks(c, *e);
    const Moved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), 0,
                  width, height, q.scale, tolerance(c.height), {depth[0], depth[1]}, (eye.projection == schema::Projection::Perspective ? 1u : 0u) | 1u << 1, copied.count, by.address(motion(ViewTiles)), copied.chunks,
                  by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(SlotRef::own(BelowNear)), by.handle(SlotRef::own(BelowMotion)),
                  shapes ? by.handle(SlotRef::own(Shapes)) : 0};
    e->dispatchIndirect(c.pipelines[CsMovedUnder], &p, sizeof p, by.use(motion(ViewTiles)), 16);
    e->end();
    return;
  }
  if (pass == Finish) {
    const FinishGivenPush p{by.address(moved(0, ViewQueue)), width, height, by.handle(layer(0, GlassNear)), by.handle(lit(0, Ow)), by.handle(lit(0, S)),
                            by.handle(layer(0, GlassOw)), by.handle(layer(0, GlassS)), by.handle(SlotRef::own(FinishedOw)), by.handle(SlotRef::own(FinishedS))};
    e->dispatchIndirect(c.pipelines[one_light(c.frame) ? CsFinishOne : CsFinish], &p, sizeof p, by.use(moved(0, ViewQueue)), 0);
    e->end();
    return;
  }
  const U codes = member.codes_slots();
  if (pass == Codes) {
    codes_step::record(by, kernel(member.codes_pipelines() + codes_step::pipelines(2) - 1), codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {asked.glass, asked.cards, overlays > 0});
    e->end();
    return;
  }
  const Address refs = by.address(SlotRef::own(Refs));
  if (pass == Views) {
    for (U v = 0; v < (asked.below ? kViews + 1 : kViews); ++v) {
      const bool below = v == kViews;
      const Part q = part(below ? 0 : v, steps);
      GivenRef p;
      p.at = q.at, p.from = q.begin, p.until = q.end, p.index = below ? 0 : v;
      p.samples = by.address(lit(v, Store)), p.records = records(lit(v, Store));
      if (asked.glass && !below) {
        p.layered = 1, p.whole_samples = by.address(layer(v, GlassStore)), p.whole_records = records(layer(v, GlassStore));
        p.glass_motion = by.handle(moved(v, ViewGlass)), p.glass_near = by.handle(layer(v, GlassNear));
        p.glass = by.handle(layer(v, GlassLight)), p.display = by.handle(layer(v, GlassDisplay));
        p.whole_ow = by.handle(layer(v, GlassOw)), p.whole_s = by.handle(layer(v, GlassS)), p.whole_edge = by.handle(layer(v, GlassEdge));
      }
      if (asked.glass && !v) p.sharp_ow = by.handle(SlotRef::own(FinishedOw)), p.sharp_s = by.handle(SlotRef::own(FinishedS));
      p.ow = by.handle(lit(v, Ow)), p.s = by.handle(lit(v, S)), p.edge = by.handle(lit(v, Edge));
      p.motion = by.handle(below ? SlotRef::own(BelowMotion) : moved(v, ViewMotion));
      p.near = by.handle(below ? SlotRef::own(BelowNear) : moved(v, ViewNear));
      put_record(*e, c.pipelines[CsRefs], refs + v * kGivenRef, p);
    }
    if (asked.cards) {  // shutter.slang's CardsRef, in pairs of addresses or handles
      const auto put = [&](U pair, Address first, Address second) {
        const OverlayPush p{refs + kCardsAt + pair * kOverlayRef, first, second};
        e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
      };
      put(0, by.address(card(moment_step::Ref)), by.handle(seen_of(0, DrawnDepth)));
      for (U v = 0; v < (asked.below ? kViews + 1 : kViews); ++v) {
        const bool below = v == kViews;
        put(1 + v, by.handle(card(below ? moment_step::RanksUnder : moment_step::ranks(v))), below ? 0 : by.handle(card(moment_step::front(v))));
        put(1 + kViews + 1 + v, by.handle(card(moment_step::behind(v))), 0);
      }
    }
    const OverlayPush between{refs + (kViews + 1) * kGivenRef + kOverlays * kOverlayRef, c.device.samplerHandle({})};
    e->dispatch(c.pipelines[CsOverlays], &between, sizeof between, 1);
    if (asked.lines) {
      LinedRef lined = lined_ref(lined_of(*f.description), halos_of(*f.description), [&](U k, U component) { return by.handle(SlotRef::input(Lines, std::int32_t(k), component)); });
      lined.flags = (f.description->view->steps[0].projection == schema::Projection::Perspective ? 0 : kLinedParallel) | (asked.cards ? kLinedCards : 0);
      for (std::size_t at = 0; at < sizeof lined; at += kOverlayRef) {
        OverlayPush p{refs + kLinedAt + at};
        std::memcpy(&p.pixels, reinterpret_cast<const std::byte*>(&lined) + at, kOverlayRef);
        e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
      }
    }
    if (asked.air) {
      const OverlayPush p{refs + kAiredAt, by.address(SlotRef::input(Air, 0, AirWords)), by.address(SlotRef::input(Air, 0, AirKnots))};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    for (U k = 0; k < overlays; ++k) {
      const OverlayPush p{refs + (kViews + 1) * kGivenRef + k * kOverlayRef, by.overlay(Overlay, k, regions::OverlayPixels),
                          by.overlay(Overlay, k, regions::OverlayTiles)};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  const Address overlay_refs = (kViews + 1) * kGivenRef;
  if (pass == File) {
    tile_sort::record(by, c.pipelines.subspan(Tiles, tile_sort::kPipelines), tile_sort::Pass::File, tiles_at(member, asked.cards, asked.air), {.tiles = tiles(width) * tiles(height), .moments = overlays, .overlays = overlay_refs});
    e->end();
    return;
  }
  Push p;
  p.flags = f.look() << 8 | 1 | (asked.below ? kUnder : 0) | overlays << 16;
  p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = refs, p.overlays = refs + overlay_refs;
  p.lists = by.address(motion(ViewLists)), p.kinds = by.address(kinds_of(member, asked.cards)), p.queue = by.address(SlotRef::own(Queue));
  if (asked.glass) p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
  p.varied = by.address(SlotRef::own(Varied));
  if (overlays <= 1) {
    p.overlay = by.overlay(Overlay, 0, regions::OverlayPixels);
    p.over = by.overlay(Overlay, 0, regions::OverlayTiles);
  }
  p.picture = by.handle(member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output());
  const bool one = one_light(c.frame);
  const auto card_pipeline = [&](U k) { return card_step((in_light ? kLitCards - CsCovered : 0) + k + kOneCards * (U(one) + 2 * U(moment_step::leans(*pictures)))); };
  if (pass == ShadeOver) {
    const auto pixels = [&](gpu::Pipeline* kernel, Address at) { e->dispatchIndirect(kernel, &p, sizeof p, by.use(SlotRef::own(Varied)), at); };
    const auto by_lights = [&](Pipeline k) { return kernel(k + (asked.glass ? 1 : 0) + (one ? CsOverOne - CsOver : 0)); };
    if (overlays > 1) pixels(asked.cards ? card_pipeline(CsOverCards) : by_lights(CsOver), 0);
    pixels(by_lights(CsPlaces), kPlaces);
  } else {
    Push coded;
    if (member.bits) coded = codes_step::at_once(by, codes, p);
    const auto drawn = tile_sort::with_overlays({asked.glass, asked.cards}, by, Overlay, overlays);
    for (U k = 0; k < tile_sort::kKinds; ++k)
      for (const bool bare : {false, true}) {
        if (!tile_sort::listed(k, bare, drawn)) continue;
        const bool codes_too = member.bits && codes_step::at_once(k, bare);
        Push& q = codes_too ? coded : p;
        q.which = bare ? tile_sort::kKinds + k : k;
        e->dispatchIndirect(k >= tile_sort::kBoth ? card_pipeline(CsCovered + k - tile_sort::kCovered) : kernel(codes_too ? member.codes_pipelines() + codes_step::pipeline(k, one) : Kernels + tile_sort::picture(k, one, bare, 2)),
                            &q, sizeof q, by.use(SlotRef::own(Queue)), regions::tile_list::arguments(q.which));
      }
  }
  e->end();
}

// All pipelines once more, for the frames with lines in space: of the kernels that lay those over what they look up, made so that they do.
void with_lines(Executable& x) {
  constexpr const char* kLines = "kLines";  // shutter.slang
  constexpr std::string_view kNone[] = {"csRefs", "csOverlays", "csCards", "csCardLightLit"};
  const std::size_t own = x.pipelines.size();
  for (std::size_t i = 0; i < own; ++i) {
    auto with = x.pipelines[i];
    if (auto* d = std::get_if<gpu::ComputePipelineDesc>(&with); d && std::ranges::contains(d->module->constants, kLines, &gpu::ShaderConstant::name) && !std::ranges::contains(kNone, d->entry))
      d->constants = {{kLines, true}}, d->label += ".lines";
    x.pipelines.push_back(std::move(with));
  }
}

}  // namespace

Executable lookup_executable(bool shapes, const ShutterOptions& options, U bits, bool aired) {
  ShutterOptions with = options;
  if (aired) with.cards = false;
  const auto moves = shaders::view_moved(), finish = shaders::view_motion(), lookup = aired ? regions::shaders::shutter_aired() : regions::shaders::shutter_given(), lookup_one = aired ? lookup : regions::shaders::shutter_given_one();
  const std::string two = aired ? "shutter.aired." : "shutter.given.", one = aired ? two : "shutter.given.one.";
  Executable x;
  const Member member{shapes, bits};
  const auto bare = aired ? regions::shaders::shutter_aired_bare() : regions::shaders::shutter_given_bare(), bare_one = aired ? bare : regions::shaders::shutter_given_one_bare();
  x.modules = {moves, finish, lookup, lookup_one, bare, bare_one, tile_sort::module()};
  x.pipelines = {gpu::ComputePipelineDesc{lookup, "csRefs", "shutter.given.csRefs"}, gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.given.csOverlays"},
                 gpu::ComputePipelineDesc{moves, shapes ? "csMovedUnderShapes" : "csMovedUnder", "shutter.moved.under"},
                 gpu::ComputePipelineDesc{finish, "csFinishGiven", "shutter.given.csFinish"}, gpu::ComputePipelineDesc{finish, "csFinishGivenOne", "shutter.given.csFinishOne"}};
  std::ranges::copy(tile_sort::pipelines(), std::back_inserter(x.pipelines));
  for (const auto& [module, of] : {std::pair{lookup, two}, {lookup_one, one}, {bare, two + "bare."}, {bare_one, one + "bare."}})
    for (const char* entry : std::span(tile_sort::kPictures).first(tile_sort::kBoth)) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(of) + entry});
  for (const auto& [module, of] : {std::pair{lookup, two}, {lookup_one, one}})
    for (const char* entry : {"csOver", "csOverGlass", "csPlaces", "csPlacesGlass"}) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(of) + entry});
  if (shapes) x.modules.push_back(shaders::view_shape()), x.modules.push_back(shaders::view_shape_copies()), x.pipelines.push_back(shape_pipeline()), x.pipelines.push_back(shape_copies_pipeline());
  if (bits) {
    if (x.pipelines.size() != member.codes_pipelines()) throw std::logic_error("shutter lookup: the pipelines' numbers");
    codes_step::add_pipelines(x, bits, true, aired);
    x.judge = loop::judge_row_cells;
  }
  if (with.cards) {
    if (x.pipelines.size() != member.cards_pipelines()) throw std::logic_error("shutter lookup: the cards' pipelines");
    std::ranges::copy(moment_step::modules(), std::back_inserter(x.modules));
    std::ranges::copy(moment_step::pipelines(true), std::back_inserter(x.pipelines));
    x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, "csCards", "shutter.given.csCards"});
    const auto upright = regions::shaders::shutter_given_upright(), upright_one = regions::shaders::shutter_given_one_upright();
    x.modules.insert(x.modules.end(), {upright, upright_one});
    for (const auto& [module, of] : {std::pair{upright, "shutter.given."}, {upright_one, "shutter.given.one."}, {lookup, "shutter.given.leaning."}, {lookup_one, "shutter.given.one.leaning."}})
      for (const char* entry : kCardKernels) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(of) + entry});
    const std::shared_ptr<const gpu::ShaderModule> lit[] = {regions::shaders::shutter_given_lit_upright(), regions::shaders::shutter_given_one_lit_upright(), regions::shaders::shutter_given_lit(), regions::shaders::shutter_given_one_lit()};
    x.modules.insert(x.modules.end(), std::begin(lit), std::end(lit));
    for (const auto& module : lit)
      for (const char* entry : kCardKernels) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("shutter.given.lit.") + entry});
    x.pipelines.push_back(gpu::ComputePipelineDesc{lit[2], "csCardLightLit", "shutter.given.lit.cards.light"});
  }
  with_lines(x);
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [with, member](const CpuContext& c) { upload(c, with, member); };
  x.record = [member](RecordContext& c) { record(c, member); };
  x.fits = [shapes, aired, cards = with.cards](const FitContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    if (aired == (!f.description->scene3 || f.description->scene3->densities.empty())) return c.within(aired ? "a frame with nothing in its air" : "light or mist in the air", 1, 0);
    if (!cards && pictures_of(c.frame)) return c.within("cards read as pictures", 1, 0);
    return c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
           (shapes || c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0));
  };
  return x;
}

void register_shutter_lookup(Registry& r, const ShutterOptions& with) {
  register_shutter_glass(r), register_shutter_motion(r, with);
  register_under_surfaces_kind(r), register_under_surfaces(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *whole = r.kind(kShutter);
  if (!whole || !r.kind(kWideLit)) throw std::logic_error("register_shutter_lookup: after register_shutter and register_lit");
  NodeKind k = *whole;
  k.id = kShutterLookup;
  PortDecl moved, light, below, glass, lines, air;
  moved.name = "motion", moved.list = true;
  light.name = "light", light.list = true;
  below.name = "under", below.list = true;
  glass.name = "glass", glass.list = true;
  PortDecl seen;
  seen.name = "seen", seen.list = true;  // the views' own surfaces with their raster, where cards are read as pictures
  lines.name = "lines", lines.list = true;
  PortDecl sheets;
  sheets.name = "sheets", sheets.structure = Structure::Records, sheets.list = true;
  air.name = "air", air.list = true, air.structure = Structure::Records;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1), glass, seen, whole->inputs.at(2), lines, sheets, air};
  require(r.add_kind(std::move(k), &error));
  ensure_lines_drawn_form(r), ensure_place_forms(r);
  ensure_air_forms(r);
  // Two members, the first for the frames without a surface that changes its shape; and the same two for those with something in their air.
  for (const auto& [shapes, aired] : {std::pair{false, false}, {false, true}, {true, false}, {true, true}}) {
    Implementation i;
    i.kind = kShutterLookup;
    i.id = std::string(shapes ? "shutter.given" : "shutter.given.rigid") + (aired ? ".aired" : "");
    i.group = "shutter.given";
    i.classes = {gpu::DeviceClass::VulkanCore};
    if (!aired) i.classes.push_back(gpu::DeviceClass::AppleTile);  // a frame with something in its air is drawn there in steps (source/package.cpp)
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {regions::kPackagePicture, "", {surface_forms(), {kShutterForm}, {kStoredView}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}, {kGlassForm}, {kDrawnForm}, {coverage2d::kLayerForm}, {kLinesDrawnForm, kLinesDrawnGlowForm, kAirBeforeForm}, {kSheetPaperForm, kLightPlacesForm}, {kAirOverForm}}};
    i.exec = lookup_executable(shapes, with, 0, aired);
    require(r.add_implementation(std::move(i), &error));
  }
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kShutterLookup, cls, {"shutter.given"}, &error));
  if (r.kind(view3d::kLines)) register_lines_tiles(r), register_air_over(r);
}

}  // namespace palladion::render::view3d
