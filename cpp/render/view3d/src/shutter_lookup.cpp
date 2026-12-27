// engine.shutter.lookup (shutter.h).
#include <array>
#include <bit>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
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
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(FinishGivenPush) == shaders::push::view_motion::given::size);
enum Port : U { Formulas, Motion, Lit, Below, Overlay, Layer, Copies, Slabs, Coarse, Hidden, Cards };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
// In the member for draws that change their shape, last, what draws the motion of those in the layer under the nearest.
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, Queue, FinishedOw, FinishedS, CrowdMarks, kPlain, Shapes = kPlain, ShapeDepth, ShapeMeshes, kShaped };
enum Pass : U { ShapesBelow, ClearBelow, MoveBelow, Finish, Views, MarkCrowd, ClearQueue, File, ClearVaried, Shade, ShadeOver, Codes };
constexpr const char* kNames[] = {"shapes.under", "clear.under", "moved.under", "finish", "views.given", "crowd", "clear.queue", "tiles", "clear.varied", "picture", "overlays", "codes"};
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsFinish, CsFinishOne, Tiles, Pictures = Tiles + tile_sort::kPipelines /* one for each kind, by the lights and then for bare tiles */,
                    CsOver = Pictures + 4 * tile_sort::kBoth, CsOverGlass, CsPlaces, CsPlacesGlass, CsOverOne, CsOverGlassOne, CsPlacesOne, CsPlacesGlassOne, DrawShape, DrawShapeCopies, kPipelines };
// Of one view in the middle, in the place of the last two: for the tiles with copies of flat pictures, by the lights.
enum CrowdPipeline : U { CsCrowdTiles = DrawShape, CrowdPictures, CrowdOver = CrowdPictures + tile_sort::kCrowdKinds, kCrowdEnd = CrowdPictures + 2 * (tile_sort::kCrowdKinds + 4) };
constexpr const char* kCrowdPictures[] = {"csStill", "csGeneral", "csGlass", "csOver", "csOverGlass", "csPlaces", "csPlacesGlass"};
constexpr U kCrowdForms = U(std::size(kCrowdPictures));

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

// Where a pass's overlays are among the views' records: after two views', the layer's below, and two PosedRefs, which begin at the third.
constexpr Address kOverlaysAt = (kViews + 2) * kGivenRef;
static_assert(kViews * kGivenRef + 2 * sizeof(PosedRef) <= kOverlaysAt);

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
};
struct Asked {
  bool below, glass, shapes, codes, middle, crowd, low, hidden, cards;
  template <class N>
  Asked(const N& n, const Member& m) : below(!n.inputs[Below].empty()), glass(!n.inputs[Layer].empty()), shapes(m.draws_shapes()), codes(m.bits > 0), middle(m.middle),
                                     crowd(!n.inputs[Copies].empty()), low(!n.inputs[Coarse].empty()), hidden(!n.inputs[Hidden].empty()), cards(!n.inputs[Cards].empty()) {}
};
std::vector<Pass> order(const Asked& a) {
  std::vector<Pass> out;
  if (a.below && a.shapes) out.push_back(ShapesBelow);
  if (a.below && a.middle) out.push_back(ClearBelow);
  if (a.below) out.push_back(MoveBelow);
  if (a.glass) out.push_back(Finish);
  out.push_back(Views);
  if (a.crowd) out.push_back(MarkCrowd);
  for (Pass p : {ClearQueue, File, ClearVaried, Shade, ShadeOver}) out.push_back(p);
  if (a.codes) out.push_back(Codes);
  return out;
}

SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }
// Of the last view: engine.shutter.motion's, and of one view engine.shutter.need's.
SlotRef last(const Member& m, U component) { return moved(m.views() - 1, component); }
// The tiles once more, now that the overlay is known; their kinds are the last view's.
tile_sort::Where tiles_at(const Member& m, bool crowd) {
  return {.values = SlotRef::own(Values), .own = {}, .lists = {}, .counts = {}, .given = {}, .over = {}, .kinds = last(m, ViewKinds),
          .queue = SlotRef::own(Queue), .second = {}, .finished = {}, .posed = {}, .overlays = SlotRef::own(Refs), .crowd = crowd ? std::optional(SlotRef::own(CrowdMarks)) : std::nullopt, .cards = {}};
}

Fragment plan(std::span<const NodeShape> nodes, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const Asked asked(nodes.front(), member);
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
  const SlotRef drawn = member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output();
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
    if (all && asked.cards) p.uses.push_back({SlotRef::input(Cards, 0, CardsAbout), Read, cs});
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
    over(p);
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), {motion(ViewLists), Read, cs}, {motion(ViewKinds), Read, cs}, own(Queue, Read, indirect), {drawn, to, cs}}, shades, 1'000'000);
    seen(p);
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
        auto p = compute({own(Refs, Write, cs)}, 2 * views + 1 + U(overlays.size()) + 2 * U(member.middle) + U(asked.crowd), 0);
        seen(p);
        if (member.middle) p.uses.push_back({motion(ViewLists), Read, cs});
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
        auto at = tiles_at(member, asked.crowd);
        at.kinds = motion(ViewKinds);
        auto p = tile_sort::uses(tile_sort::Pass::File, at, 1, false);
        over(p);
        return p;
      }
      case Shade: {
        auto p = picture(tile_sort::lists(tile_sort::with_overlays({.glass = asked.glass, .crowd = asked.crowd}, overlays)), Write);
        p.uses.push_back(own(Varied, ReadWrite, cs));
        if (member.bits) codes_step::add_uses(p, codes, Write);
        return p;
      }
      case ShadeOver: {
        auto p = picture(overlays.size() > 1 ? 2 : 1, ReadWrite);
        p.uses.push_back(own(Varied, Read, indirect));
        return p;
      }
      case Codes: return codes_step::pass(codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {.glass = asked.glass, .laden = !overlays.empty(), .crowd = asked.crowd});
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
  if (n.inputs[Layer].size() != (has_layer(*f.description->scene3) ? views : 0)) return "the shutter takes a transparent layer for each of its views where the frame has any";
  if (n.inputs[Formulas].size() != view->view3d.list->products()) return "the shutter's surfaces do not match the prepared description";
  const bool crowd = has_crowd(*f.description), low = crowd && f.producers.crowd && f.producers.crowd->head.coarse;
  if (crowd && (!member.middle || !f.producers.crowd || f.producers.crowd->view != view)) return "the shutter lays copies of flat pictures on one view alone, and takes what was prepared for them";
  if (n.inputs[Copies].size() != U(crowd) || n.inputs[Slabs].size() != U(crowd) || n.inputs[Coarse].size() != U(low)) return "the shutter takes a frame's copies of flat pictures, their slabs and their coarse layer where it has any";
  if (n.inputs[Hidden].size() != U(low && f.producers.crowd->head.slices > 1)) return "the shutter takes what hides the coarse layer of its copies where something moves";
  if (n.inputs[Cards].size() != U(crowd && CrowdPlan::of(*f.description, c.width, c.height).cards)) return "the shutter takes which places the opaque copies of flat pictures stand on where a frame has some";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  Sizes s;
  s.error = mismatch(c, member);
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
  s.slots[Refs] = kOverlaysAt + kRefsEnd + (asked.crowd ? sizeof(CrowdRef) : 0);
  s.slots[CrowdMarks] = asked.crowd ? Address(tiles(width)) * tiles(height) * 4 : 4;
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
  if (member.middle && asked.below) p.flags &= ~kFollows;  // as engine.shutter.need had it
  // The nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (asked.glass) p.flags |= kLayered;
  else p.far = 0;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (member.bits) codes_step::put(f.width(), f.height(), member.bits, c.stream[Values].subspan(sizeof p));
  if (asked.below || member.middle) put_motions(data, 0, {width, height}, c.stream[Motions]);
  if (!asked.below) return;
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c, const Member& member) {
  const bool shapes = member.shapes;
  const auto& node = *c.nodes.front();
  const Asked asked(node, member);
  const auto motion = [&](U component) { return last(member, component); };
  const Pass pass = order(asked)[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin;
  switch (pass) {
    case ClearVaried: c.list.fill(c.pass, 0, kPixelHead, 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, tile_sort::kHead, 0); return;
    case ClearBelow: {
      const gpu::Attachment target{.use = 0};
      if (auto* e = c.list.render(c.pass, {&target, 1}, {})) e->end();
      return;
    }
    case ShapesBelow: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], 0, steps, width, height, false, 2);
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == MoveBelow && member.middle) {
    const auto seen = [&](U component) { return SlotRef::input(Below, 0, component); };
    const auto& eye = camera_of(c.frame, part(0, steps).step);
    const auto depth = raster_depth(eye);
    const CopiedChunks copied = copied_chunks(c, *e);
    const PosedMoved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), 0, 0,
                       {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective ? 1u : 0u, copied.count ? copied.count : ~0u, by.address(motion(ViewTiles)), copied.chunks,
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
    codes_step::record(by, c.pipelines[member.codes_pipelines() + codes_step::pipelines(2) - 1], codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {.glass = asked.glass, .laden = overlays > 0, .crowd = asked.crowd});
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
      const auto records = [&](U use) { return U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64)); };
      const U store = by.use(lit(v, Store));
      p.samples = e->address(store), p.records = records(store);
      if (asked.glass && (!below || member.middle)) {  // what is transparent lies over the layer below as over the view
        const U whole = by.use(layer(seen, GlassStore));
        p.layered = 1, p.whole_samples = e->address(whole), p.whole_records = records(whole);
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
      p.posed = by.address(SlotRef::own(Motions)), p.shown = by.handle(moved(0, ViewNear));
      if (shapes) p.ways = by.address(moved(0, ViewLists)) + kAllThings * Address(tiles(width)) * tiles(height);
      put_record(*e, c.pipelines[CsRefs], refs + kViews * kGivenRef, p);
      p.shown = asked.below ? by.handle(SlotRef::own(BelowNear)) : 0, p.ways = 0;
      put_record(*e, c.pipelines[CsRefs], refs + kViews * kGivenRef + sizeof p, p);
    }
    if (asked.crowd) {
      const U holds = f.producers.crowd->head.holds, more = holds & abi::kHoldsSecond ? 1 : 0;
      const auto slab = [&](U k) { return by.handle(SlotRef::input(Slabs, 0, k)); };
      CrowdRef p;
      p.head = by.address(SlotRef::input(Copies, 0, CrowdListHead));
      p.flags = (asked.low ? kCrowdLowThere : 0) | (asked.glass ? kCrowdParted : 0) | (asked.cards ? kCrowdTouched : 0);
      p.light = slab(0);
      if (more) p.second = slab(1);
      if (asked.glass) p.under = slab(1 + more);
      if (asked.glass && more) p.under_second = slab(3);
      if (asked.low) p.low = by.handle(SlotRef::input(Coarse));
      if (asked.hidden) p.then = by.handle(SlotRef::input(Hidden, 0, HidesThen));
      if (asked.cards) p.cards = by.address(SlotRef::input(Cards, 0, CardsAbout));
      put_record(*e, c.pipelines[CsRefs], refs + kOverlaysAt + kRefsEnd, p);
    }
    const OverlayPush between{refs + kOverlaysAt + kOverlays * kOverlayRef, c.device.samplerHandle({})};
    e->dispatch(c.pipelines[CsOverlays], &between, sizeof between, 1);
    for (U k = 0; k < overlays; ++k) {
      const OverlayPush p{refs + kOverlaysAt + k * kOverlayRef, by.overlay(Overlay, k, regions::OverlayPixels),
                          by.overlay(Overlay, k, regions::OverlayTiles)};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  if (pass == File) {
    tile_sort::record(by, c.pipelines.subspan(Tiles, tile_sort::kPipelines), tile_sort::Pass::File, tiles_at(member, asked.crowd), {.tiles = tiles(width) * tiles(height), .moments = overlays, .overlays = kOverlaysAt});
    e->end();
    return;
  }
  Push p;
  p.flags = f.look() << 8 | 1 | (asked.below ? kUnder : 0) | overlays << 16;
  p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = refs, p.overlays = refs + kOverlaysAt;
  p.lists = by.address(motion(ViewLists)), p.kinds = by.address(motion(ViewKinds)), p.queue = by.address(SlotRef::own(Queue));
  if (asked.glass) p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
  p.varied = by.address(SlotRef::own(Varied));
  if (overlays <= 1) {
    p.overlay = by.overlay(Overlay, 0, regions::OverlayPixels);
    p.over = by.overlay(Overlay, 0, regions::OverlayTiles);
  }
  p.picture = by.handle(member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output());
  const bool one = one_light(c.frame);
  const U crowds = CrowdPictures + (one ? kCrowdForms : 0);
  if (pass == ShadeOver) {
    const auto pixels = [&](Pipeline k, Address at) {
      const U form = asked.crowd ? crowds + tile_sort::kCrowdKinds + (k == CsPlaces ? 2 : 0) : k + (one ? CsOverOne - CsOver : 0);
      e->dispatchIndirect(c.pipelines[form + (asked.glass ? 1 : 0)], &p, sizeof p, by.use(SlotRef::own(Varied)), at);
    };
    if (overlays > 1) pixels(CsOver, 0);
    pixels(CsPlaces, kPlaces);
  } else {
    Push coded;
    if (member.bits) coded = codes_step::at_once(by, codes, p);
    const auto drawn = tile_sort::with_overlays({.glass = asked.glass, .crowd = asked.crowd}, by, Overlay, overlays);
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
        e->dispatchIndirect(c.pipelines[codes_too ? member.codes_pipelines() + codes_step::pipeline(k, one) : Pictures + tile_sort::picture(k, one, bare, 2)],
                            &q, sizeof q, by.use(SlotRef::own(Queue)), regions::tile_list::arguments(q.which));
      }
  }
  e->end();
}

}  // namespace

Executable lookup_executable(bool shapes, bool middle, const ShutterOptions& with, U bits) {
  using namespace regions::shaders;
  const auto moves = middle ? shaders::view_moved_posed() : shaders::view_moved(), lookup = middle ? shutter_given_posed() : shutter_given(), lookup_one = middle ? shutter_given_posed_one() : shutter_given_one();
  const auto finish = shaders::view_motion();
  Executable x;
  const Member member{shapes, middle, bits};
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
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [with, member](const CpuContext& c) { upload(c, with, member); };
  x.record = [member](RecordContext& c) { record(c, member); };
  x.fits = [shapes, middle](const FitContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    return fits_views(c, middle) && c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
           (shapes || c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0));
  };
  return x;
}

const char* lookup_id(bool shapes, bool middle, bool one) {
  if (!one && middle) return shapes ? "shutter.given.crowd" : "shutter.given.crowd.rigid";
  if (one && !middle) return shapes ? "shutter.given.middle.two" : "shutter.given.middle.two.rigid";
  return middle ? shapes ? "shutter.given.middle" : "shutter.given.middle.rigid" : shapes ? "shutter.given" : "shutter.given.rigid";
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
  PortDecl copies, slabs, coarse, hidden, cards;
  copies.name = "copies", copies.structure = Structure::Records, copies.list = true;
  slabs.name = "slabs", slabs.list = true;
  coarse.name = "coarse", coarse.list = true;
  hidden.name = "hides", hidden.list = true;
  cards.name = "cards", cards.list = true;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1), glass, copies, slabs, coarse, hidden, cards};
  require(r.add_kind(std::move(k), &error));

  // Members: the first for the frames without a surface that changes its shape, and the same two for one view in the middle.
  // And of the frames with copies of flat pictures, which have one view whatever the preset names for the others.
  for (const bool one : {false, true}) for (const bool middle : {false, true}) for (const bool shapes : {false, true}) {
    if ((one && !with.middle) || (middle && !one && !with.crowds)) break;
    Implementation i;
    i.kind = kShutterLookup;
    i.id = lookup_id(shapes, middle, one);
    i.group = one ? kOneViewGiven : kTwoViewsGiven;
    i.classes = {gpu::DeviceClass::VulkanCore};
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {regions::kPackagePicture, "", {surface_forms(), {kShutterForm}, {kStoredView}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}, {kGlassForm}, {kCrowdListForm},
                {crowd_form(false, false), crowd_form(true, false), crowd_form(false, true), crowd_form(true, true)}, {kCrowdLowForm}, {kCrowdHidesForm}, {cards_form(false, false), cards_form(true, false), cards_form(false, true), cards_form(true, true)}}};
    i.exec = lookup_executable(shapes, middle, with);
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutterLookup, gpu::DeviceClass::VulkanCore, {with.middle ? kOneViewGiven : kTwoViewsGiven}, &error));
}

}  // namespace palladion::render::view3d
