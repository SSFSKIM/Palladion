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
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "codes_step.h"
#include "moment_step.h"
#include "lines_step.h"
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(FinishGivenPush) == shaders::push::view_motion::given::size);
namespace posed = shaders::push::view_moved_posed;
static_assert(sizeof(PosedMoved) == posed::g::size && offsetof(PosedMoved, tiles) == posed::g::offset::tiles && offsetof(PosedMoved, bent) == posed::g::offset::bent &&
              offsetof(PosedMoved, k) == posed::g::offset::k && offsetof(PosedMoved, motion) == posed::g::offset::motion);
enum Port : U { Formulas, Motion, Lit, Below, Overlay, Layer, Seen, Pictures, Copies, Slabs, Coarse, Hidden, Touched };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
// In the member for draws that change their shape, last, what draws the motion of those in the layer under the nearest.
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, Queue, FinishedOw, FinishedS, CrowdMarks, kPlain, Shapes = kPlain, ShapeDepth, ShapeMeshes, kShaped };
enum Pass : U { ShapesBelow, ClearBelow, MoveBelow, Finish, Views, MarkCrowd, ClearQueue, File, ClearVaried, Shade, ShadeOver, Codes,
                // The cards read as pictures (moment_step.h).
                CardAddresses, ClearBins, CardBins, CardRanks, ClearRanks, CardRanksLater, CardRanksUnder, ClearCards, CardTiles, CardLight,
                // The lines (lines_step.h).
                LinesLight, LinesShown, LinesRefs, LinesMean };
constexpr const char* kNames[] = {"shapes.under", "clear.under", "moved.under", "finish", "views.given", "crowd", "clear.queue", "tiles", "clear.varied", "picture", "overlays", "codes",
                                  "cards.addresses", "cards.clear", "cards.bins", "cards.ranks0", "cards.clear.ranks1", "cards.ranks1", "cards.ranks.under", "cards.clear.tiles", "cards.tiles", "cards.light",
                                  lines_step::kNames[0], lines_step::kNames[1], lines_step::kNames[2], lines_step::kNames[3]};
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsFinish, CsFinishOne, Tiles, Kernels = Tiles + tile_sort::kPipelines /* one for each kind, by the lights and then for bare tiles */,
                    CsOver = Kernels + 4 * tile_sort::kBoth, CsOverGlass, CsPlaces, CsPlacesGlass, CsOverOne, CsOverGlassOne, CsPlacesOne, CsPlacesGlassOne, DrawShape, DrawShapeCopies, kPipelines };
// Of one view in the middle, in the place of the last two: for the tiles with copies of flat pictures, by the lights.
enum CrowdPipeline : U { CsCrowdTiles = DrawShape, CrowdPictures, CrowdOver = CrowdPictures + tile_sort::kCrowdKinds, kCrowdEnd = CrowdPictures + 2 * (tile_sort::kCrowdKinds + 4) };
constexpr const char* kCrowdPictures[] = {"csStill", "csGeneral", "csGlass", "csOver", "csOverGlass", "csPlaces", "csPlacesGlass"};
constexpr U kCrowdForms = U(std::size(kCrowdPictures));
// Behind all others, where a frame's cards are read as pictures: moment_step's, then these, whose kernels are of two modules
// for each light, the one's for frames in which some card leans.
enum CardPipeline : U { CsCards = moment_step::kPipelines, CsCovered, CsAmong, CsAmongStill, CsOverCards, kOneCards = CsOverCards + 1 - CsCovered };
constexpr const char* kCardKernels[] = {"csCovered", "csAmong", "csAmongStill", "csOverCards"};
static_assert(std::size(kCardKernels) == kOneCards && CsAmong - CsCovered == tile_sort::kAmongCards - tile_sort::kCovered && CsAmongStill - CsCovered == tile_sort::kAmongStill - tile_sort::kCovered);

// shutter_crowd.slang's CrowdRef, and crowd_tiles.slang's push.
struct CrowdRef {
  Address head = 0;
  U flags = 0, pad = 0;
  Address low = 0, light = 0, second = 0, under = 0, under_second = 0, then = 0, cards = 0;
  U pad2[10]{};
};
static_assert(sizeof(CrowdRef) == 112);
struct CrowdTilesPush {
  Address head, marks;
  U across, margin, which, pad;
  Address light, under, low;
};
static_assert(sizeof(CrowdTilesPush) == shaders::push::crowd_tiles::gPush::size);

static_assert(kViews * kGivenRef + 2 * sizeof(PosedRef) <= (kViews + 2) * kGivenRef);  // Member::overlays_at

// Which parts a product of the copies' slabs has.
std::pair<bool, bool> slab_kinds(const std::string& form) {
  for (const bool more : {false, true})
    for (const bool parted : {false, true})
      if (form == crowd_form(more, parted)) return {more, parted};
  throw std::logic_error("shutter lookup: no such slabs as " + form);
}
inline constexpr U kCrowdLowThere = 1, kCrowdParted = 2, kCrowdTouched = 4;  // CrowdRef's flags

struct Member {
  bool shapes = false;  // for the frames with a surface that changes its shape
  bool middle = false;  // from one view in the middle of the shutter, and with what lies behind its nearest surfaces where a frame has that
  U views() const { return middle ? 1 : kViews; }  // the layer below comes after them
  U bits = 0;           // of an encoder's samples, which its form writes in the picture's place (codes_step.h); 0 for the node itself
  bool draws_shapes() const { return shapes && !middle; }  // of the layer below
  U codes_slots() const { return draws_shapes() ? kShaped : kPlain; }
  U codes_pipelines() const { return middle ? U(kCrowdEnd) : draws_shapes() ? kPipelines : DrawShape; }
  bool lined = false;   // kShutterLined's: the pictures of the lines are its product too, for a glow
  SlotRef product() const { return lined ? SlotRef::output(graph::Port::Main, 0) : SlotRef::output(); }  // the picture's
  // The cards' own slots, moment_step's and then the tiles' kinds with them; and their pipelines.
  U cards_slots() const { return codes_slots() + (bits ? codes_step::kSlots : 0); }
  U kinds_slot() const { return cards_slots() + moment_step::kSlots; }
  // And then lines_step's.
  U lines_slots(bool cards) const { return cards ? kinds_slot() + 1 : cards_slots(); }
  U cards_pipelines() const { return codes_pipelines() + (bits ? codes_step::pipelines(2) : 0); }
  // The overlays' records follow the views' and the layer's below, and with one view the two PosedRefs, which begin at the third.
  Address overlays_at() const { return (kViews + (middle ? 2 : 1)) * kGivenRef; }
};
struct Asked {
  bool below, glass, shapes, codes, cards, lines, lined, middle, crowd, low, hidden, touched;
  template <class N>
  Asked(const N& n, const Member& m, bool lines) : below(!n.inputs[Below].empty()), glass(!n.inputs[Layer].empty()), shapes(m.draws_shapes()), codes(m.bits > 0), cards(!n.inputs[Pictures].empty()), lines(lines), lined(m.lined), middle(m.middle),
                                                 crowd(!n.inputs[Copies].empty()), low(!n.inputs[Coarse].empty()), hidden(!n.inputs[Hidden].empty()), touched(!n.inputs[Touched].empty()) {}
};
std::vector<Pass> order(const Asked& a) {
  std::vector<Pass> out;
  if (a.cards)
    for (Pass p : {CardAddresses, ClearBins, CardBins, CardRanks, ClearRanks, CardRanksLater}) out.push_back(p);
  if (a.below && a.shapes) out.push_back(ShapesBelow);
  if (a.below && a.middle) out.push_back(ClearBelow);
  if (a.below) out.push_back(MoveBelow);
  if (a.below && a.cards) out.push_back(CardRanksUnder);
  if (a.glass) out.push_back(Finish);
  out.push_back(Views);
  if (a.crowd) out.push_back(MarkCrowd);
  if (a.cards)
    for (Pass p : {ClearCards, CardTiles, CardLight}) out.push_back(p);
  for (Pass p : {ClearQueue, File}) out.push_back(p);
  if (a.lines) for (Pass p : {LinesLight, LinesShown, LinesRefs}) out.push_back(p);
  if (a.lines && a.lined) out.push_back(LinesMean);
  for (Pass p : {ClearVaried, Shade, ShadeOver}) out.push_back(p);
  if (a.codes) out.push_back(Codes);
  return out;
}

SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }
// Of the last view: engine.shutter.motion's, and of one view engine.shutter.need's.
SlotRef last(const Member& m, U component) { return moved(m.views() - 1, component); }
// The tiles once more, now that the overlay is known; their kinds are the last view's.
tile_sort::Where tiles_at(const Member& m, bool cards, bool crowd) {
  tile_sort::Where at = {.values = SlotRef::own(Values), .own = {}, .lists = {}, .counts = {}, .given = {}, .over = {}, .kinds = last(m, ViewKinds),
                         .queue = SlotRef::own(Queue), .second = {}, .finished = {}, .posed = {}, .overlays = SlotRef::own(Refs), .cards = {}, .kept = {}, .crowd = {}};
  if (cards) at.cards = SlotRef::own(m.cards_slots() + moment_step::Tiles), at.kept = SlotRef::own(m.kinds_slot());
  if (crowd) at.crowd = SlotRef::own(CrowdMarks);
  return at;
}
SlotRef seen_of(U view, U component) { return SlotRef::input(Seen, std::int32_t(view), component); }
// The tiles' kinds, as the picture's kernels have them.
SlotRef kinds_of(const Member& m, bool cards) { return cards ? SlotRef::own(m.kinds_slot()) : last(m, ViewKinds); }
constexpr Address kCardsAt = (kViews + 1) * kGivenRef + kRefsEnd;

lines_step::Where lines_at(const Member& m, bool cards, U product) {
  const U first = m.lines_slots(cards), own = first + (m.lined ? 2 * lines_step::kParts : U(lines_step::kSlots));
  return {SlotRef::own(Tables), SlotRef::own(Values), SlotRef::own(Refs), last(m, ViewLists), kinds_of(m, cards), {SlotRef::own(own), SlotRef::own(own + 1)},
          std::nullopt, SlotRef::input(Formulas, std::int32_t(product)), first, m.lined};
}
bool lined(const void* frame) { return !regions::FrameContext::from(frame).description->scene3->lines.empty(); }

Fragment plan(std::span<const NodeShape> nodes, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const std::optional<U> line_product = lines_step::product_of(nodes.front(), Formulas);
  const Asked asked(nodes.front(), member, line_product.has_value());
  const auto lines = lines_at(member, asked.cards, line_product.value_or(0));
  // As many as the node has: a member that isn't for its frames is planned too, and then not picked (Executable::fits).
  const U own_views = std::min(member.views(), U(nodes.front().inputs[Motion].size()));
  const auto motion = [&](U component) { return moved(own_views - 1, component); };
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* role, gpu::Format format) { return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexColorTarget}; };
  f.slots = {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"motions", Bytes, Stream}, {"chunks", Bytes, Stream},
             texture("under.motion", gpu::Format::RG16Float), texture("under.near", gpu::Format::RG32Uint), {"varied"}, {"queue"},
             texture("finished", gpu::Format::RGBA16Float), texture("finished.s", gpu::Format::RGBA16Float), {"crowd.tiles"}};
  if (member.draws_shapes())
    f.slots.insert(f.slots.end(), {{"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}, {"shapes.meshes", Bytes, Stream}});
  const U codes = member.codes_slots();
  if (member.bits) codes_step::add_slots(f);
  const U cards = member.cards_slots();
  if (asked.cards) std::ranges::copy(moment_step::slots(), std::back_inserter(f.slots)), f.slots.push_back({"kinds"});
  if (asked.lines) lines_step::add_slots(f, lines, true);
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
  };
  const SlotRef drawn = member.bits ? SlotRef::own(codes + codes_step::kPicture) : member.product();
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto compute = [](std::vector<UseTemplate> uses, U dispatches, Address pixel_fs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  const auto& overlays = nodes.front().inputs[Overlay];
  const U views = own_views + (asked.below && nodes.front().inputs[Lit].size() > own_views);
  const auto over = [&](PassTemplate& p) {
    for (U k = 0; k < overlays.size(); ++k) {
      p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels), Read, cs});
      if (overlays[k].form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles), Read, cs});
    }
  };
  // The copies' slabs, all of them or what tells where some are.
  const auto crowd = [&](PassTemplate& p, bool all) {
    if (!asked.crowd) return;
    p.uses.push_back({SlotRef::input(Copies, 0, CrowdListHead), Read, cs});
    const auto& slabs = nodes.front().inputs[Slabs];
    const auto [more, parted] = slab_kinds(slabs[0].form);
    for (U k = 0; k < (1u + more) * (1u + parted); ++k)
      if (all || k % (1u + more) == 0) p.uses.push_back({SlotRef::input(Slabs, 0, k), Read, cs});
    if (asked.low) p.uses.push_back({SlotRef::input(Coarse), Read, cs});
    if (all && asked.hidden) p.uses.push_back({SlotRef::input(Hidden, 0, HidesThen), Read, cs});
    if (all && asked.touched) p.uses.push_back({SlotRef::input(Touched, 0, CardsAbout), Read, cs});
  };
  const auto seen = [&](PassTemplate& p) {
    crowd(p, true);
    for (U v = 0; v < own_views; ++v)
      for (U k : {ViewNear, ViewMotion}) p.uses.push_back({moved(v, k), Read, cs});
    if (member.middle) p.uses.push_back(own(Motions, Read, cs));
    for (U v = 0; v < views; ++v)
      for (U k : {Ow, S, Edge, Store}) p.uses.push_back({lit(v, k), Read, cs});
    for (U v = 0; asked.glass && v < own_views; ++v) {
      p.uses.push_back({moved(v, ViewGlass), Read, cs});
      for (U k : {GlassLight, GlassDisplay, GlassNear, GlassOw, GlassS, GlassEdge, GlassStore}) p.uses.push_back({layer(v, k), Read, cs});
    }
    if (asked.below && !member.middle) p.uses.push_back(own(BelowMotion, Read, cs));
    if (asked.below) p.uses.push_back(own(BelowNear, Read, cs));
    // The middle's form is planned for a frame of two views too, and then not picked; it names all that such a node is given.
    for (U v = own_views; member.bits && v < nodes.front().inputs[Motion].size(); ++v) p.uses.push_back({moved(v, ViewNear), Read, cs});
    for (U v = views; member.bits && v < nodes.front().inputs[Lit].size(); ++v) p.uses.push_back({lit(v, S), Read, cs});
    for (U v = own_views; member.bits && asked.glass && v < nodes.front().inputs[Layer].size(); ++v) p.uses.push_back({layer(v, GlassNear), Read, cs});
    if (asked.glass) p.uses.push_back(own(FinishedOw, Read, cs)), p.uses.push_back(own(FinishedS, Read, cs));
    if (asked.cards) {
      for (U v = 0; v < kViews; ++v)
        for (U s : {moment_step::ranks(v), moment_step::front(v), moment_step::behind(v)}) p.uses.push_back(card(s, Read));
      if (asked.below) for (U s : {moment_step::RanksUnder, moment_step::BehindUnder}) p.uses.push_back(card(s, Read));
      p.uses.push_back({seen_of(0, DrawnDepth), Read, cs});
    }
    over(p);
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), {motion(ViewLists), Read, cs}, {asked.cards ? kinds_of(member, true) : motion(ViewKinds), Read, cs}, own(Queue, Read, indirect), {drawn, to, cs}}, shades, 1'000'000);
    seen(p);
    if (asked.cards) card_uses(p), p.uses.push_back(card(moment_step::Tiles, Read)), p.uses.push_back(card(moment_step::Light, Read));
    if (asked.lines) lines_step::picture_uses(p, lines);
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
      case ClearBelow: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {own(BelowNear, Write, gpu::kStageColorTarget)}, {}, {}};
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {}};
        return p;
      }
      case MoveBelow: {
        auto p = compute({own(Motions, Read, cs), own(Chunks, Read, cs), {motion(ViewTiles), Read, indirect}, own(BelowNear, member.middle ? ReadWrite : Write, cs)}, 1, 50'000);
        if (!member.middle) p.uses.push_back(own(BelowMotion, Write, cs));
        shape_uses(p, nodes.front(), cs);
        if (member.draws_shapes()) p.uses.push_back(own(Shapes, Read, cs));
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
        auto p = compute({own(Refs, Write, cs)}, 2 * views + 1 + U(overlays.size()) + 2 * U(member.middle) + U(asked.crowd) + (asked.cards ? 1 + 2 * views : 0), 0);
        seen(p);
        if (member.middle) p.uses.push_back({motion(ViewLists), Read, cs});
        if (asked.cards) p.uses.push_back(card(moment_step::Ref, Read));
        // The surfaces given as a formula are in the views already. A form has to name what it is given (graph::FusedForm).
        const auto& surfaces = nodes.front().inputs[Formulas];
        for (U k = 0; member.bits && k < surfaces.size(); ++k)
          if (surfaces[k].first_same == k) p.uses.push_back({SlotRef::input(Formulas, std::int32_t(k)), Read, cs});
        return p;
      }
      case MarkCrowd: {
        auto p = compute({own(CrowdMarks, Write, cs)}, 1, 30'000);
        crowd(p, false);
        return p;
      }
      case ClearVaried: return fill(Varied);
      case ClearQueue: return fill(Queue);
      case File: {
        auto at = tiles_at(member, asked.cards, asked.crowd);
        at.kinds = motion(ViewKinds);
        auto p = tile_sort::uses(tile_sort::Pass::File, at, 1, false);
        over(p);
        return p;
      }
      case Shade: {
        auto p = picture(tile_sort::lists(tile_sort::with_overlays({.glass = asked.glass, .cards = asked.cards, .crowd = asked.crowd}, overlays)), Write);
        p.uses.push_back(own(Varied, ReadWrite, cs));
        if (member.bits) codes_step::add_uses(p, codes, Write);
        return p;
      }
      case ShadeOver: {
        auto p = picture(overlays.size() > 1 ? 2 : 1, ReadWrite);
        p.uses.push_back(own(Varied, Read, indirect));
        return p;
      }
      case Codes: return codes_step::pass(codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {.glass = asked.glass, .cards = asked.cards, .laden = !overlays.empty(), .crowd = asked.crowd});
      case CardAddresses: {
        // Those that later passes fill are written as far as the graph is told: from here on they have to stay where they are.
        auto p = compute({card(moment_step::Stream, Read)}, 1, 0);
        for (U s : {moment_step::Ref, moment_step::Bins, moment_step::Tiles, moment_step::Light, moment_step::Spans}) p.uses.push_back(card(s, Write));
        each_picture(p);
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
        return p;
      }
      case LinesLight:
      case LinesShown:
      case LinesMean:
      case LinesRefs: {
        PassTemplate reads;
        seen(reads);
        if (asked.cards) card_uses(reads), reads.uses.push_back(card(moment_step::Tiles, Read));
        return lines_step::pass(lines_step::Which(which - LinesLight), lines, std::move(reads.uses));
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

std::string mismatch(const SizeContext& c, const Member& member) {
  const auto& n = *c.nodes.front();
  const auto& p = n.params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || !f.producers.shutter || f.producers.shutter->view != view || view->source != f.description || view->width != c.width || view->height != c.height)
    return "the shutter's lookup has no prepared data, or another frame's";
  if (p[View].hash != f.description->view->hash || p[Scene].hash != f.description->scene3->hash || p[Steps].u != view->view3d.steps3d)
    return "the shutter does not match the prepared description";
  if (const std::size_t k = n.inputs[Overlay].size(); !overlays_fit(k)) return "the shutter takes one overlay, or two, four or eight";
  const U views = member.views();
  if (n.inputs[Motion].size() != views) return "the shutter takes the motion of each of its views";
  if (n.inputs[Below].size() > 1 || n.inputs[Lit].size() != views + n.inputs[Below].size()) return "the shutter takes its views lit, and the layer under the first with its surfaces";
  if (n.inputs[Layer].size() != (has_layer(c.frame) ? views : 0)) return "the shutter takes a transparent layer for each of its views where the frame has any";
  if ((pictures_of(c.frame) != nullptr) != !n.inputs[Pictures].empty() || n.inputs[Seen].size() != (n.inputs[Pictures].empty() ? 0 : views)) return "the shutter takes its views' raster where cards are read as pictures";
  if (n.inputs[Formulas].size() != view->view3d.list->products()) return "the shutter's surfaces do not match the prepared description";
  const bool crowd = has_crowd(*f.description), low = crowd && f.producers.crowd && f.producers.crowd->head.coarse;
  if (crowd && (!member.middle || !f.producers.crowd || f.producers.crowd->view != view)) return "the shutter lays copies of flat pictures on one view alone, and takes what was prepared for them";
  if (n.inputs[Copies].size() != U(crowd) || n.inputs[Slabs].size() != U(crowd) || n.inputs[Coarse].size() != U(low)) return "the shutter takes a frame's copies of flat pictures, their slabs and their coarse layer where it has any";
  if (n.inputs[Hidden].size() != U(low && f.producers.crowd->head.slices > 1)) return "the shutter takes what hides the coarse layer of its copies where something moves";
  if (n.inputs[Touched].size() != U(crowd && CrowdPlan::of(*f.description, c.width, c.height).cards)) return "the shutter takes which places the opaque copies of flat pictures stand on where a frame has some";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  Sizes s;
  s.error = mismatch(c, member);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const Asked asked(*c.nodes.front(), member, lined(c.frame));
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  s.slots.assign(member.codes_slots() + (member.bits ? codes_step::kSlots : 0), 0);
  s.extents.assign(s.slots.size(), {0, 0});
  if (member.bits) codes_step::sizes(c, member.bits, member.codes_slots(), s);
  if (!s.error.empty()) return s;
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params) + (member.bits ? codes_step::kCoding : 0);
  s.slots[Refs] = member.overlays_at() + kRefsEnd + kCardsRef + lines_step::kRefBytes;
  if (asked.crowd) s.slots[Refs] = std::max<Address>(s.slots[Refs], member.overlays_at() + kRefsEnd + sizeof(CrowdRef));  // in the place of the cards'
  s.slots[CrowdMarks] = asked.crowd ? Address(tiles(width)) * tiles(height) * 4 : 4;
  if (asked.cards) {
    const auto& pictures = *pictures_of(c.frame);
    moment_step::sizes(pictures, {c.width, c.height, margin, width, height}, member.cards_slots(), s);
    s.slots.push_back(Address(tiles(width)) * tiles(height) * 4), s.extents.push_back({0, 0});
    s.counts.push_back({"card tiles", pictures.tiles, std::nullopt});
  }
  s.slots[Motions] = asked.below || member.middle ? motion_bytes(*f.producers.shutter, 0) : 4;
  s.slots[Chunks] = asked.below ? (2 + Address(f.producers.view->triangle_ids().chunks)) * 4 : 4;
  s.extents[BelowMotion] = s.extents[BelowNear] = asked.below ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  if (member.middle) s.extents[BelowMotion] = {1, 1};
  s.extents[FinishedS] = asked.glass ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.extents[FinishedOw] = asked.glass && !one_light(c.frame) ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.slots[Queue] = tile_sort::queue_bytes(Address(tiles(width)) * tiles(height));
  s.slots[Varied] = pixels_bytes(c.width, c.height, Address(tiles(width)) * tiles(height));
  if (member.draws_shapes()) {
    s.slots[ShapeMeshes] = shape_meshes(*f.producers.view);
    s.extents[Shapes] = s.extents[ShapeDepth] = {width, height};
    Address corners = 0;
    for (U draw : f.producers.shutter->changing) corners += f.producers.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  if (asked.lines) lines_step::sizes(c, lines_at(member, asked.cards, 0), true, s);
  if (!s.error.empty()) return s;
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c, const ShutterOptions& with, const Member& member) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  regions::composite_step::upload(c, Tables);
  const Asked asked(*c.nodes.front(), member, lined(c.frame));
  const U steps = c.nodes.front()->params[Steps].u, width = f.width() + 2 * data.margin, height = f.height() + 2 * data.margin;
  Params p = params_of(c.frame, width, height, steps, with);
  if (member.middle && asked.below) p.flags &= ~kFollows;  // as engine.shutter.need had it
  // The nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (asked.glass) p.flags |= kLayered;
  else p.far = 0;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (member.bits) codes_step::put(f.width(), f.height(), member.bits, c.stream[Values].subspan(sizeof p));
  if (asked.below || member.middle) put_motions(data, 0, {width, height}, c.stream[Motions]);
  if (asked.cards) moment_step::upload(*pictures_of(c.frame), {f.width(), f.height(), data.margin}, c.stream[member.cards_slots() + moment_step::Stream]);
  if (asked.lines) lines_step::upload(c, lines_at(member, asked.cards, 0));
  if (!asked.below) return;
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c, const Member& member, U lines_first) {
  const bool shapes = member.shapes;
  const auto& node = *c.nodes.front();
  const Asked asked(node, member, lined(c.frame));
  const auto motion = [&](U component) { return last(member, component); };
  const Pass pass = order(asked)[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin;
  const CardPictures* pictures = asked.cards ? pictures_of(c.frame) : nullptr;
  const U cards = member.cards_slots();
  const moment_step::Shape cards_shape{c.width, c.height, data.margin, width, height};
  const auto card = [&](U s) { return SlotRef::own(cards + s); };
  const auto card_step = [&](U k) { return c.pipelines[member.cards_pipelines() + k]; };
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
    case ClearBelow: {
      const gpu::Attachment target{.use = 0};
      if (auto* e = c.list.render(c.pass, {&target, 1}, {})) e->end();
      return;
    }
    case ShapesBelow: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], 0, steps, width, height, false, 2);
    case LinesLight:
    case LinesShown:
    case LinesMean:
    case LinesRefs: {
      const auto which = lines_step::Which(pass - LinesLight);
      return lines_step::record(c, which, lines_at(member, asked.cards, data.view->view3d.list->surface_groups), which == lines_step::Refs ? c.pipelines[CsOverlays] : c.pipelines[lines_first + (which == lines_step::Mean ? 2 : U(one_light(c.frame)))],
                                kKept | (asked.glass && display_glass(c.frame) ? kDisplayGlass : 0) | (asked.cards ? lines_step::kCarded : 0));
    }
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == CardAddresses) {
    std::vector<Address> slots;
    for (U s = 0; s <= moment_step::Spans; ++s) slots.push_back(by.address(card(s)));
    const float ranges[] = {depth_range(c.frame, part(0, steps).step), depth_range(c.frame, part(1, steps).step)};
    moment_step::record_addresses(*e, card_step(moment_step::WriteAddresses), c.table(*e), *pictures, cards_shape, slots, moment_step::products(*pictures, by, Pictures), ranges);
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
    p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs)), p.lists = by.address(motion(ViewLists)), p.kinds = by.address(motion(ViewKinds));
    e->dispatch(card_step(CsCards), &p, sizeof p, (tiles(width) * tiles(height) + 63) / 64);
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
  if (pass == MoveBelow && member.middle) {
    const auto seen = [&](U component) { return SlotRef::input(Below, 0, component); };
    const auto& eye = camera_of(c.frame, part(0, steps).step);
    const auto depth = raster_depth(eye);
    const CopiedChunks copied = copied_chunks(c, *e);
    const PosedMoved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), 0, 0,
                       {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective ? 1u : 0u, copied.count ? copied.count : ~0u, by.address(motion(ViewTiles)), copied.chunks, 0,
                       by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(SlotRef::own(BelowNear)), 0};
    e->dispatchIndirect(c.pipelines[CsMovedUnder], &p, sizeof p, by.use(motion(ViewTiles)), 16);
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
    codes_step::record(by, c.pipelines[member.codes_pipelines() + codes_step::pipelines(2) - 1], codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {.glass = asked.glass, .cards = asked.cards, .laden = overlays > 0, .crowd = asked.crowd});
    e->end();
    return;
  }
  if (pass == MarkCrowd) {
    const U more = f.producers.crowd->head.holds & abi::kHoldsSecond ? 1 : 0;
    const CrowdTilesPush p{by.address(SlotRef::input(Copies, 0, CrowdListHead)), by.address(SlotRef::own(CrowdMarks)), tiles(width), data.margin / kTile, (asked.glass ? 1u : 0u) | (asked.low ? 2u : 0u), 0,
                           by.handle(SlotRef::input(Slabs, 0, 0)), asked.glass ? by.handle(SlotRef::input(Slabs, 0, 1 + more)) : 0, asked.low ? by.handle(SlotRef::input(Coarse)) : 0};
    e->dispatch(c.pipelines[CsCrowdTiles], &p, sizeof p, tiles(c.width), tiles(c.height));
    e->end();
    return;
  }
  const Address refs = by.address(SlotRef::own(Refs));
  if (pass == Views) {
    for (U v = 0; v < member.views() + U(asked.below); ++v) {
      const bool below = v == member.views();
      const U seen = below ? 0 : v;
      const Part q = part(seen, steps);
      GivenRef p;
      p.at = q.at, p.from = q.begin, p.until = q.end, p.index = seen;
      p.samples = by.address(lit(v, Store)), p.records = records(lit(v, Store));
      if (asked.glass && (!below || member.middle)) {  // what is transparent lies over the layer below as over the view
        p.layered = 1, p.whole_samples = by.address(layer(seen, GlassStore)), p.whole_records = records(layer(seen, GlassStore));
        p.glass_motion = by.handle(moved(seen, ViewGlass)), p.glass_near = by.handle(layer(seen, GlassNear));
        p.glass = by.handle(layer(seen, GlassLight)), p.display = by.handle(layer(seen, GlassDisplay));
        p.whole_ow = by.handle(layer(seen, GlassOw)), p.whole_s = by.handle(layer(seen, GlassS)), p.whole_edge = by.handle(layer(seen, GlassEdge));
      }
      if (asked.glass && !v) p.sharp_ow = by.handle(SlotRef::own(FinishedOw)), p.sharp_s = by.handle(SlotRef::own(FinishedS));
      p.ow = by.handle(lit(v, Ow)), p.s = by.handle(lit(v, S)), p.edge = by.handle(lit(v, Edge));
      if (!below || !member.middle) p.motion = by.handle(below ? SlotRef::own(BelowMotion) : moved(v, ViewMotion));
      p.near = by.handle(below ? SlotRef::own(BelowNear) : moved(v, ViewNear));
      put_record(*e, c.pipelines[CsRefs], refs + v * kGivenRef, p);
    }
    if (member.middle) {
      PosedRef p;
      const Address lists = by.address(moved(0, ViewLists)), all = Address(tiles(width)) * tiles(height);
      p.posed = by.address(SlotRef::own(Motions)), p.shown = by.handle(moved(0, ViewNear));
      p.blocks = lists + 5 * kThings * all;
      if (shapes) p.ways = lists + kAllThings * all;
      put_record(*e, c.pipelines[CsRefs], refs + kViews * kGivenRef, p);
      p.shown = asked.below ? by.handle(SlotRef::own(BelowNear)) : 0, p.ways = 0;
      put_record(*e, c.pipelines[CsRefs], refs + kViews * kGivenRef + sizeof p, p);
    }
    if (asked.crowd) {
      const U holds = f.producers.crowd->head.holds, more = holds & abi::kHoldsSecond ? 1 : 0;
      const auto slab = [&](U k) { return by.handle(SlotRef::input(Slabs, 0, k)); };
      CrowdRef p;
      p.head = by.address(SlotRef::input(Copies, 0, CrowdListHead));
      p.flags = (asked.low ? kCrowdLowThere : 0) | (asked.glass ? kCrowdParted : 0) | (asked.touched ? kCrowdTouched : 0);
      p.light = slab(0);
      if (more) p.second = slab(1);
      if (asked.glass) p.under = slab(1 + more);
      if (asked.glass && more) p.under_second = slab(3);
      if (asked.low) p.low = by.handle(SlotRef::input(Coarse));
      if (asked.hidden) p.then = by.handle(SlotRef::input(Hidden, 0, HidesThen));
      if (asked.touched) p.cards = by.address(SlotRef::input(Touched, 0, CardsAbout));
      put_record(*e, c.pipelines[CsRefs], refs + member.overlays_at() + kRefsEnd, p);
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
    const OverlayPush between{refs + member.overlays_at() + kOverlays * kOverlayRef, c.device.samplerHandle({})};
    e->dispatch(c.pipelines[CsOverlays], &between, sizeof between, 1);
    for (U k = 0; k < overlays; ++k) {
      const OverlayPush p{refs + member.overlays_at() + k * kOverlayRef, by.overlay(Overlay, k, regions::OverlayPixels),
                          by.overlay(Overlay, k, regions::OverlayTiles)};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  if (pass == File) {
    tile_sort::record(by, c.pipelines.subspan(Tiles, tile_sort::kPipelines), tile_sort::Pass::File, tiles_at(member, asked.cards, asked.crowd), {.tiles = tiles(width) * tiles(height), .moments = overlays, .overlays = member.overlays_at()});
    e->end();
    return;
  }
  Push p;
  p.flags = f.look() << 8 | 1 | (asked.below ? kUnder : 0) | overlays << 16;
  p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = refs, p.overlays = refs + member.overlays_at();
  p.lists = by.address(motion(ViewLists)), p.kinds = by.address(kinds_of(member, asked.cards)), p.queue = by.address(SlotRef::own(Queue));
  if (asked.lines) p.flags |= lines_step::kLined;
  if (asked.glass) p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
  p.varied = by.address(SlotRef::own(Varied));
  if (overlays <= 1) {
    p.overlay = by.overlay(Overlay, 0, regions::OverlayPixels);
    p.over = by.overlay(Overlay, 0, regions::OverlayTiles);
  }
  p.picture = by.handle(member.bits ? SlotRef::own(codes + codes_step::kPicture) : member.product());
  const bool one = one_light(c.frame);
  const U crowds = CrowdPictures + (one ? kCrowdForms : 0);
  const auto card_pipeline = [&](U k) { return card_step(k + kOneCards * (U(one) + 2 * U(moment_step::leans(*pictures)))); };
  if (pass == ShadeOver) {
    const auto pixels = [&](gpu::Pipeline* kernel, Address at) { e->dispatchIndirect(kernel, &p, sizeof p, by.use(SlotRef::own(Varied)), at); };
    const auto by_lights = [&](Pipeline k) { return c.pipelines[(asked.crowd ? crowds + tile_sort::kCrowdKinds + (k == CsPlaces ? 2 : 0) : k + (one ? CsOverOne - CsOver : 0)) + (asked.glass ? 1 : 0)]; };
    if (overlays > 1) pixels(asked.cards ? card_pipeline(CsOverCards) : by_lights(CsOver), 0);
    pixels(by_lights(CsPlaces), kPlaces);
  } else {
    Push coded;
    if (member.bits) coded = codes_step::at_once(by, codes, p);
    const auto drawn = tile_sort::with_overlays({.glass = asked.glass, .cards = asked.cards, .crowd = asked.crowd}, by, Overlay, overlays);
    for (U k = 0; k < drawn.crowds(); ++k) {
      p.which = tile_sort::kCrowdLists + k;
      e->dispatchIndirect(c.pipelines[crowds + k], &p, sizeof p, by.use(SlotRef::own(Queue)), regions::tile_list::arguments(p.which));
    }
    for (U k = 0; k < tile_sort::kKinds; ++k)
      for (const bool bare : {false, true}) {
        if (!tile_sort::listed(k, bare, drawn)) continue;
        const bool codes_too = member.bits && codes_step::at_once(k, bare);
        Push& q = codes_too ? coded : p;
        q.which = bare ? tile_sort::kKinds + k : k;
        e->dispatchIndirect(k >= tile_sort::kBoth ? card_pipeline(CsCovered + k - tile_sort::kCovered) : c.pipelines[codes_too ? member.codes_pipelines() + codes_step::pipeline(k, one) : Kernels + tile_sort::picture(k, one, bare, 2)],
                            &q, sizeof q, by.use(SlotRef::own(Queue)), regions::tile_list::arguments(q.which));
      }
  }
  e->end();
}

}  // namespace

Executable lookup_executable(bool shapes, bool middle, const ShutterOptions& options, U bits, bool lined) {
  ShutterOptions with = options;
  if (middle) with.cards = false;  // a frame whose cards are read as pictures has two views (fits)
  using namespace regions::shaders;
  const auto moves = middle ? shaders::view_moved_posed() : shaders::view_moved(), lookup = middle ? shutter_given_posed() : shutter_given(), lookup_one = middle ? shutter_given_posed_one() : shutter_given_one();
  const auto finish = shaders::view_motion();
  Executable x;
  const Member member{shapes, middle, bits, lined};
  const bool member_shapes = member.draws_shapes();
  const auto bare = middle ? shutter_given_posed_bare() : shutter_given_bare(), bare_one = middle ? shutter_given_posed_one_bare() : shutter_given_one_bare();
  const std::string named = middle ? "shutter.given.posed." : "shutter.given.";
  x.modules = {moves, finish, lookup, lookup_one, bare, bare_one, tile_sort::module()};
  x.pipelines = {gpu::ComputePipelineDesc{lookup, "csRefs", named + "csRefs"}, gpu::ComputePipelineDesc{lookup, "csOverlays", named + "csOverlays"},
                 gpu::ComputePipelineDesc{moves, member_shapes ? "csMovedUnderShapes" : "csMovedUnder", "shutter.moved.under"},
                 gpu::ComputePipelineDesc{finish, "csFinishGiven", "shutter.given.csFinish"}, gpu::ComputePipelineDesc{finish, "csFinishGivenOne", "shutter.given.csFinishOne"}};
  std::ranges::copy(tile_sort::pipelines(), std::back_inserter(x.pipelines));
  for (const auto& [module, of] : {std::pair{lookup, named}, {lookup_one, named + "one."}, {bare, named + "bare."}, {bare_one, named + "one.bare."}})
    for (const char* entry : std::span(tile_sort::kPictures).first(tile_sort::kBoth)) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, of + entry});
  for (const auto& [module, of] : {std::pair{lookup, named}, {lookup_one, named + "one."}})
    for (const char* entry : {"csOver", "csOverGlass", "csPlaces", "csPlacesGlass"}) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, of + entry});
  if (member.draws_shapes()) x.modules.push_back(shaders::view_shape()), x.modules.push_back(shaders::view_shape_copies()), x.pipelines.push_back(shape_pipeline()), x.pipelines.push_back(shape_copies_pipeline());
  if (middle) {
    const auto marks = shaders::crowd_tiles(), all = shutter_given_posed_crowd(), all_one = shutter_given_posed_one_crowd();
    for (const auto& m : {marks, all, all_one}) x.modules.push_back(m);
    x.pipelines.push_back(gpu::ComputePipelineDesc{marks, "crowdTiles", "shutter.crowdTiles"});
    for (const auto& [module, of] : {std::pair{all, named + "crowd."}, {all_one, named + "one.crowd."}})
      for (const char* entry : kCrowdPictures) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, of + entry});
  }
  if (bits) {
    if (x.pipelines.size() != member.codes_pipelines()) throw std::logic_error("shutter lookup: the pipelines' numbers");
    codes_step::add_pipelines(x, bits, true, middle);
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
  }
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [with, member](const CpuContext& c) { upload(c, with, member); };
  const U lines_first = U(x.pipelines.size());
  if (!middle) {  // no frame with lines is drawn from one view
    const std::shared_ptr<const gpu::ShaderModule> lines[] = {regions::shaders::shutter_given_lines(), regions::shaders::shutter_given_one_lines()};
    x.modules.insert(x.modules.end(), std::begin(lines), std::end(lines));
    std::ranges::copy(lines_step::pipelines(lines), std::back_inserter(x.pipelines));
  }
  if (lined) x.modules.push_back(shaders::lines_mean()), x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csLinesMean", "shutter.lines.mean"});
  x.record = [member, lines_first](RecordContext& c) { record(c, member, lines_first); };
  x.fits = [shapes, middle, cards = with.cards](const FitContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    if (!fits_views(c, middle)) return false;
    if (!cards && pictures_of(c.frame)) return c.within("cards read as pictures", 1, 0);
    return c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
           (shapes || c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0));
  };
  return x;
}

const char* lookup_id(bool shapes, bool middle, bool one) {
  if (!one && middle) return shapes ? "shutter.given.crowd" : "shutter.given.crowd.rigid";
  if (one && !middle) return shapes ? "shutter.given.middle.two" : "shutter.given.middle.two.rigid";
  return middle ? shapes ? "shutter.given.middle" : "shutter.given.middle.rigid" : shapes ? "shutter.given" : "shutter.given.rigid";
}

// The members of kShutterLookup, or of kShutterLined.
static void add_lookups(Registry& r, const ShutterOptions& with, bool lined) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const bool views = with.middle && !lined;  // whether one view in the middle has members too: no frame with lines is drawn from it
  // The first for the frames without a surface that changes its shape, and the same two for one view in the middle.
  // And of the frames with copies of flat pictures, which have one view whatever the preset names for the others.
  for (const bool one : {false, true}) for (const bool middle : {false, true}) for (const bool shapes : {false, true}) {
    if ((one && !views) || (middle && !one && (lined || !with.crowds))) break;
    Implementation i;
    i.kind = lined ? kShutterLined : kShutterLookup;
    i.id = lookup_id(shapes, middle, one);
    i.group = one ? kOneViewGiven : kTwoViewsGiven;
    i.classes = {gpu::DeviceClass::VulkanCore};
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {lined ? loop::kLinedPicture : regions::kPackagePicture, "", {surface_forms(), {kShutterForm}, {kStoredView}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}, {kGlassForm}, {kDrawnForm}, {coverage2d::kLayerForm}, {kCrowdListForm},
                {crowd_form(false, false), crowd_form(true, false), crowd_form(false, true), crowd_form(true, true)}, {kCrowdLowForm}, {kCrowdHidesForm}, {cards_form(false, false), cards_form(true, false), cards_form(false, true), cards_form(true, true)}}};
    i.exec = lookup_executable(shapes, middle, with, 0, lined);
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(lined ? kShutterLined : kShutterLookup, gpu::DeviceClass::VulkanCore, {views ? kOneViewGiven : kTwoViewsGiven}, &error));
}

void register_shutter_lookup(Registry& r, const ShutterOptions& with) {
  register_shutter_glass(r), register_shutter_motion(r, with);
  register_crowd_kinds(r);
  register_under_surfaces_kind(r), register_under_surfaces(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *whole = r.kind(kShutter);
  if (!whole || !r.kind(kWideLit)) throw std::logic_error("register_shutter_lookup: after register_shutter and register_lit");
  NodeKind k = *whole;
  k.id = kShutterLookup;
  PortDecl moved, light, below, glass;
  moved.name = "motion", moved.list = true;
  light.name = "light", light.list = true;
  below.name = "under", below.list = true;
  glass.name = "glass", glass.list = true;
  PortDecl seen, copies, slabs, coarse, hidden, touched;
  seen.name = "seen", seen.list = true;  // the views' own surfaces with their raster, where cards are read as pictures
  // The frame's copies of flat pictures, which stand in no view (crowd.h).
  copies.name = "copies", copies.structure = Structure::Records, copies.list = true;
  slabs.name = "slabs", slabs.list = true;
  coarse.name = "coarse", coarse.list = true;
  hidden.name = "hides", hidden.list = true;
  touched.name = "touched", touched.list = true;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1), glass, seen, whole->inputs.at(2), copies, slabs, coarse, hidden, touched};
  require(r.add_kind(std::move(k), &error));
  add_lookups(r, with, false);
}

void register_shutter_lined(Registry& r, const ShutterOptions& with) {
  std::string error;
  const NodeKind* plain = r.kind(kShutterLookup);
  if (!plain || !r.form(loop::kLinedPicture)) throw std::logic_error("register_shutter_lined: after register_shutter_lookup and register_finish");
  NodeKind k = *plain;
  k.id = kShutterLined;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("register_shutter_lined: " + error);
  add_lookups(r, with, true);
}

}  // namespace palladion::render::view3d
