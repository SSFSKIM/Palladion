// engine.shutter.lookup (shutter.h).
#include <array>
#include <bit>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "codes_step.h"
#include "lines_step.h"
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(FinishGivenPush) == shaders::push::view_motion::given::size);
enum Port : U { Formulas, Motion, Lit, Below, Overlay, Layer };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
// In the member for draws that change their shape, last, what draws the motion of those in the layer under the nearest.
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, Queue, FinishedOw, FinishedS, kPlain, Shapes = kPlain, ShapeDepth, ShapeMeshes, kShaped };
enum Pass : U { ShapesBelow, MoveBelow, Finish, Views, ClearQueue, File, ClearVaried, Shade, ShadeOver, Codes, LinesLight, LinesShown, LinesRefs, LinesMean };
constexpr const char* kNames[] = {"shapes.under", "moved.under", "finish", "views.given", "clear.queue", "tiles", "clear.varied", "picture", "overlays", "codes", lines_step::kNames[0], lines_step::kNames[1], lines_step::kNames[2], lines_step::kNames[3]};
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsFinish, CsFinishOne, Tiles, Pictures = Tiles + tile_sort::kPipelines /* one for each kind, by the lights and then for bare tiles */,
                    CsOver = Pictures + 4 * tile_sort::kBoth, CsOverGlass, CsPlaces, CsPlacesGlass, CsOverOne, CsOverGlassOne, CsPlacesOne, CsPlacesGlassOne, DrawShape, DrawShapeCopies, kPipelines };

struct Member {
  bool shapes = false;  // for the frames with a surface that changes its shape
  U bits = 0;           // of an encoder's samples, which its form writes in the picture's place (codes_step.h); 0 for the node itself
  bool lined = false;   // kShutterLined's: the pictures of the lines are its product too, for a glow
  SlotRef product() const { return lined ? SlotRef::output(graph::Port::Main, 0) : SlotRef::output(); }  // the picture's
  U codes_slots() const { return shapes ? kShaped : kPlain; }
  U codes_pipelines() const { return shapes ? kPipelines : DrawShape; }
  U lines_slots() const { return codes_slots() + (bits ? codes_step::kSlots : 0); }
};
struct Asked {
  bool below, glass, shapes, codes, lines, lined;
  template <class N>
  Asked(const N& n, const Member& m, bool lined) : below(!n.inputs[Below].empty()), glass(!n.inputs[Layer].empty()), shapes(m.shapes), codes(m.bits > 0), lines(lined), lined(m.lined) {}
};
std::vector<Pass> order(const Asked& a) {
  std::vector<Pass> out;
  if (a.below && a.shapes) out.push_back(ShapesBelow);
  if (a.below) out.push_back(MoveBelow);
  if (a.glass) out.push_back(Finish);
  for (Pass p : {Views, ClearQueue, File}) out.push_back(p);
  if (a.lines) for (Pass p : {LinesLight, LinesShown, LinesRefs}) out.push_back(p);
  if (a.lines && a.lined) out.push_back(LinesMean);
  for (Pass p : {ClearVaried, Shade, ShadeOver}) out.push_back(p);
  if (a.codes) out.push_back(Codes);
  return out;
}

SlotRef moved(U view, U component) { return SlotRef::input(Motion, std::int32_t(view), component); }
SlotRef motion(U component) { return moved(1, component); }  // engine.shutter.motion's
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }
// The tiles once more, now that the overlay is known; their kinds are the motion's.
const tile_sort::Where kTiles = {.values = SlotRef::own(Values), .own = {}, .lists = {}, .counts = {}, .given = {}, .over = {}, .kinds = motion(ViewKinds),
                                 .queue = SlotRef::own(Queue), .second = {}, .finished = {}, .overlays = SlotRef::own(Refs)};

lines_step::Where lines_at(const Member& m, U product) {
  const U first = m.lines_slots(), own = first + (m.lined ? 2 * lines_step::kParts : U(lines_step::kSlots));
  return {SlotRef::own(Tables), SlotRef::own(Values), SlotRef::own(Refs), motion(ViewLists), motion(ViewKinds), {SlotRef::own(own), SlotRef::own(own + 1)},
          std::nullopt, SlotRef::input(Formulas, std::int32_t(product)), first, m.lined};
}
bool lined(const void* frame) { return !regions::FrameContext::from(frame).description->scene3->lines.empty(); }

Fragment plan(std::span<const NodeShape> nodes, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const bool shapes = member.shapes;
  const std::optional<U> line_product = lines_step::product_of(nodes.front(), Formulas);
  const Asked asked(nodes.front(), member, line_product.has_value());
  const auto lines = lines_at(member, line_product.value_or(0));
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
  if (asked.lines) lines_step::add_slots(f, lines, true);
  const SlotRef drawn = member.bits ? SlotRef::own(codes + codes_step::kPicture) : member.product();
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
    over(p);
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), {motion(ViewLists), Read, cs}, {motion(ViewKinds), Read, cs}, own(Queue, Read, indirect), {drawn, to, cs}}, shades, 1'000'000);
    seen(p);
    if (asked.lines) lines_step::picture_uses(p, lines);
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
        auto p = compute({own(Refs, Write, cs)}, 2 * views + 1 + U(overlays.size()), 0);
        seen(p);
        // The surfaces given as a formula are in the views already. A form has to name what it is given (graph::FusedForm).
        const auto& surfaces = nodes.front().inputs[Formulas];
        for (U k = 0; member.bits && k < surfaces.size(); ++k)
          if (surfaces[k].first_same == k) p.uses.push_back({SlotRef::input(Formulas, std::int32_t(k)), Read, cs});
        return p;
      }
      case ClearVaried: return fill(Varied);
      case ClearQueue: return fill(Queue);
      case File: {
        auto p = tile_sort::uses(tile_sort::Pass::File, kTiles, 1, false);
        over(p);
        return p;
      }
      case Shade: {
        auto p = picture(tile_sort::lists(tile_sort::with_overlays({asked.glass}, overlays)), Write);
        p.uses.push_back(own(Varied, ReadWrite, cs));
        if (member.bits) codes_step::add_uses(p, codes, Write);
        return p;
      }
      case ShadeOver: {
        auto p = picture(overlays.size() > 1 ? 2 : 1, ReadWrite);
        p.uses.push_back(own(Varied, Read, indirect));
        return p;
      }
      case LinesLight:
      case LinesShown:
      case LinesMean:
      case LinesRefs: {
        PassTemplate reads;
        seen(reads);
        return lines_step::pass(lines_step::Which(which - LinesLight), lines, std::move(reads.uses));
      }
      case Codes: return codes_step::pass(codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {asked.glass, false, !overlays.empty()});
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
  if (n.inputs[Layer].size() != (has_layer(*f.description->scene3) ? kViews : 0)) return "the shutter takes a transparent layer for each of its views where the frame has any";
  if (n.inputs[Formulas].size() != view->view3d.list->products()) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  const bool shapes = member.shapes;
  Sizes s;
  s.error = mismatch(c);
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
  s.slots[Refs] = (kViews + 1) * kGivenRef + kRefsEnd + (1 + 2 * (kViews + 1)) * kOverlayRef + lines_step::kRefBytes;  // the room of the cards' too, which such views have in them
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
  if (asked.lines) lines_step::sizes(c, lines_at(member, 0), true, s);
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
  // The nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (asked.glass) p.flags |= kLayered;
  else p.far = 0;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (member.bits) codes_step::put(f.width(), f.height(), member.bits, c.stream[Values].subspan(sizeof p));
  if (asked.lines) lines_step::upload(c, lines_at(member, 0));
  if (!asked.below) return;
  put_motions(data, 0, {width, height}, c.stream[Motions]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c, const Member& member, U lines_first) {
  const bool shapes = member.shapes;
  const auto& node = *c.nodes.front();
  const Asked asked(node, member, lined(c.frame));
  const Pass pass = order(asked)[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin;
  switch (pass) {
    case ClearVaried: c.list.fill(c.pass, 0, kPixelHead, 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, tile_sort::kHead, 0); return;
    case ShapesBelow: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], 0, steps, width, height, false, 2);
    case LinesLight:
    case LinesShown:
    case LinesMean:
    case LinesRefs: {
      const auto which = lines_step::Which(pass - LinesLight);
      return lines_step::record(c, which, lines_at(member, data.view->view3d.list->surface_groups), which == lines_step::Refs ? c.pipelines[CsOverlays] : c.pipelines[lines_first + (which == lines_step::Mean ? 2 : U(one_light(c.frame)))],
                                kKept | (asked.glass && display_glass(c.frame) ? kDisplayGlass : 0));
    }
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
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
    codes_step::record(by, c.pipelines[member.codes_pipelines() + codes_step::pipelines(2) - 1], codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(Varied), {asked.glass, false, overlays > 0});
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
      const auto records = [&](U use) { return U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64)); };
      const U store = by.use(lit(v, Store));
      p.samples = e->address(store), p.records = records(store);
      if (asked.glass && !below) {
        const U whole = by.use(layer(v, GlassStore));
        p.layered = 1, p.whole_samples = e->address(whole), p.whole_records = records(whole);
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
    const OverlayPush between{refs + (kViews + 1) * kGivenRef + kOverlays * kOverlayRef, c.device.samplerHandle({})};
    e->dispatch(c.pipelines[CsOverlays], &between, sizeof between, 1);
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
    tile_sort::record(by, c.pipelines.subspan(Tiles, tile_sort::kPipelines), tile_sort::Pass::File, kTiles, {.tiles = tiles(width) * tiles(height), .moments = overlays, .overlays = overlay_refs});
    e->end();
    return;
  }
  Push p;
  p.flags = f.look() << 8 | 1 | (asked.below ? kUnder : 0) | overlays << 16;
  p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = refs, p.overlays = refs + overlay_refs;
  p.lists = by.address(motion(ViewLists)), p.kinds = by.address(motion(ViewKinds)), p.queue = by.address(SlotRef::own(Queue));
  if (asked.lines) p.flags |= lines_step::kLined;
  if (asked.glass) p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
  p.varied = by.address(SlotRef::own(Varied));
  if (overlays <= 1) {
    p.overlay = by.overlay(Overlay, 0, regions::OverlayPixels);
    p.over = by.overlay(Overlay, 0, regions::OverlayTiles);
  }
  p.picture = by.handle(member.bits ? SlotRef::own(codes + codes_step::kPicture) : member.product());
  const bool one = one_light(c.frame);
  if (pass == ShadeOver) {
    const auto pixels = [&](Pipeline k, Address at) { e->dispatchIndirect(c.pipelines[k + (asked.glass ? 1 : 0) + (one ? CsOverOne - CsOver : 0)], &p, sizeof p, by.use(SlotRef::own(Varied)), at); };
    if (overlays > 1) pixels(CsOver, 0);
    pixels(CsPlaces, kPlaces);
  } else {
    Push coded;
    if (member.bits) coded = codes_step::at_once(by, codes, p);
    const auto drawn = tile_sort::with_overlays({asked.glass}, by, Overlay, overlays);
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

Executable lookup_executable(bool shapes, const ShutterOptions& with, U bits, bool lined) {
  const auto moves = shaders::view_moved(), finish = shaders::view_motion(), lookup = regions::shaders::shutter_given(), lookup_one = regions::shaders::shutter_given_one();
  Executable x;
  const Member member{shapes, bits, lined};
  const auto bare = regions::shaders::shutter_given_bare(), bare_one = regions::shaders::shutter_given_one_bare();
  x.modules = {moves, finish, lookup, lookup_one, bare, bare_one, tile_sort::module()};
  x.pipelines = {gpu::ComputePipelineDesc{lookup, "csRefs", "shutter.given.csRefs"}, gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.given.csOverlays"},
                 gpu::ComputePipelineDesc{moves, shapes ? "csMovedUnderShapes" : "csMovedUnder", "shutter.moved.under"},
                 gpu::ComputePipelineDesc{finish, "csFinishGiven", "shutter.given.csFinish"}, gpu::ComputePipelineDesc{finish, "csFinishGivenOne", "shutter.given.csFinishOne"}};
  std::ranges::copy(tile_sort::pipelines(), std::back_inserter(x.pipelines));
  for (const auto& [module, of] : {std::pair{lookup, "shutter.given."}, {lookup_one, "shutter.given.one."}, {bare, "shutter.given.bare."}, {bare_one, "shutter.given.one.bare."}})
    for (const char* entry : std::span(tile_sort::kPictures).first(tile_sort::kBoth)) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(of) + entry});
  for (const auto& [module, of] : {std::pair{lookup, "shutter.given."}, {lookup_one, "shutter.given.one."}})
    for (const char* entry : {"csOver", "csOverGlass", "csPlaces", "csPlacesGlass"}) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(of) + entry});
  if (shapes) x.modules.push_back(shaders::view_shape()), x.modules.push_back(shaders::view_shape_copies()), x.pipelines.push_back(shape_pipeline()), x.pipelines.push_back(shape_copies_pipeline());
  if (bits) {
    if (x.pipelines.size() != member.codes_pipelines()) throw std::logic_error("shutter lookup: the pipelines' numbers");
    codes_step::add_pipelines(x, bits, true);
    x.judge = loop::judge_row_cells;
  }
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [with, member](const CpuContext& c) { upload(c, with, member); };
  const U lines_first = U(x.pipelines.size());
  const std::shared_ptr<const gpu::ShaderModule> lines[] = {regions::shaders::shutter_given_lines(), regions::shaders::shutter_given_one_lines()};
  x.modules.insert(x.modules.end(), std::begin(lines), std::end(lines));
  std::ranges::copy(lines_step::pipelines(lines), std::back_inserter(x.pipelines));
  if (lined) x.modules.push_back(shaders::lines_mean()), x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csLinesMean", "shutter.lines.mean"});
  x.record = [member, lines_first](RecordContext& c) { record(c, member, lines_first); };
  x.fits = [shapes](const FitContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    return c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
           (shapes || c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0));
  };
  return x;
}

// The members of kShutterLookup, or of kShutterLined.
static void add_lookups(Registry& r, const ShutterOptions& with, bool lined) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  // Two members, the first for the frames without a surface that changes its shape.
  for (const bool shapes : {false, true}) {
    Implementation i;
    i.kind = lined ? kShutterLined : kShutterLookup;
    i.id = shapes ? "shutter.given" : "shutter.given.rigid";
    i.group = "shutter.given";
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {lined ? loop::kLinedPicture : regions::kPackagePicture, "", {surface_forms(), {kShutterForm}, {kStoredView}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}, {kGlassForm}}};
    i.exec = lookup_executable(shapes, with, 0, lined);
    require(r.add_implementation(std::move(i), &error));
  }
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(lined ? kShutterLined : kShutterLookup, cls, {"shutter.given"}, &error));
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
  PortDecl moved, light, below, glass;
  moved.name = "motion", moved.list = true;
  light.name = "light", light.list = true;
  below.name = "under", below.list = true;
  glass.name = "glass", glass.list = true;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1), glass};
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
