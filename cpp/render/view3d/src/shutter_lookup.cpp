// engine.shutter.lookup (shutter.h).
#include <array>
#include <bit>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Formulas, Motion, Lit, Below, Overlay, Layer };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Depth, Store };  // graph::kY10's
// With a transparent layer, after those: its motions, and the lists and kinds that engine.shutter.motion has for what is
// solid once more with the layer's. In the member for draws that change their shape, last, what draws their motion.
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, kPlain,
                LaterMotions = kPlain, GlassMotions, Own = GlassMotions + kViews, Counts, Over, Given, Lists, Kinds, Queue, kLayered };
enum ShapeSlot : U { Records, Shapes = Records + kViews, ShapeDepth, kShapeSlots };
enum Pass : U { ShapesBelow, MoveBelow, ShapesOfGlass, MoveGlass, CopyLists, CopyOwn, Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, ClearVaried, Shade, ShadeOver };
constexpr const char* kNames[] = {"shapes.under", "moved.under", "shapes.glass", "moved.glass", "copy.lists", "copy.own", "views.given", "clear.counts", "clear.over", "clear.kinds", "clear.queue",
                                  "sweep.glass", "clear.full", "again", "lists", "kinds", "clear.varied", "picture", "overlays"};
constexpr U kShades = 4;  // still, plain, general, and those with a transparent layer
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsGlassMotion, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsStill, CsOver = CsStill + kShades, CsOverGlass, CsOne = kShades + 2 /* to the one for one light */,
                    DrawShape = CsStill + 2 * CsOne };

struct Asked {
  bool below, several, glass, shapes;
  template <class N>
  Asked(const N& n, bool shapes) : below(!n.inputs[Below].empty()), several(n.inputs[Overlay].size() > 1), glass(!n.inputs[Layer].empty()), shapes(shapes) {}
  U of(ShapeSlot s) const { return (glass ? kLayered : kPlain) + s; }
  U slots() const { return (glass ? kLayered : kPlain) + (shapes ? kShapeSlots : 0); }
  U motions(U view) const { return view ? U(LaterMotions) : U(Motions); }
};
struct Placed {
  Pass pass;
  U view = 0;
};
std::vector<Placed> order(const Asked& a) {
  std::vector<Placed> out;
  if (a.below && a.shapes) out.push_back({ShapesBelow});
  if (a.below) out.push_back({MoveBelow});
  if (a.glass) {
    out.push_back({CopyLists}), out.push_back({CopyOwn});
    for (U v = 0; v < kViews; ++v) {
      if (a.shapes) out.push_back({ShapesOfGlass, v});
      out.push_back({MoveGlass, v});
    }
  }
  out.push_back({Views});
  if (a.glass)
    for (Pass p : {ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort}) out.push_back({p});
  if (a.several) out.push_back({ClearVaried});
  out.push_back({Shade});
  if (a.several) out.push_back({ShadeOver});
  return out;
}

SlotRef motion(U component) { return SlotRef::input(Motion, 0, component); }
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }
SlotRef layer(U view, U component) { return SlotRef::input(Layer, std::int32_t(view), component); }

Fragment plan(std::span<const NodeShape> nodes, bool shapes) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const Asked asked(nodes.front(), shapes);
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* role, gpu::Format format) { return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
  f.slots = {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"motions", Bytes, Stream}, {"chunks", Bytes, Stream},
             texture("under.motion", gpu::Format::RG16Float), texture("under.near", gpu::Format::RG32Uint), {"varied"}};
  if (asked.glass)
    f.slots.insert(f.slots.end(), {{"motions1", Bytes, Stream}, texture("glass.motion0", gpu::Format::RG16Float), texture("glass.motion1", gpu::Format::RG16Float), {"own"}, {"counts"}, {"over"},
                                   {"given"}, {"lists"}, {"kinds"}, {"queue"}});
  if (shapes)
    f.slots.insert(f.slots.end(), {{"records0", Bytes, Stream}, {"records1", Bytes, Stream},
                                   {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}});
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto compute = [](std::vector<UseTemplate> uses, U dispatches, Address pixel_fs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  const auto& overlays = nodes.front().inputs[Overlay];
  const U views = asked.below ? kViews + 1 : kViews;
  const auto seen = [&](PassTemplate& p) {
    for (U k : {MotionNear, MotionNear1, Motion0, Motion1}) p.uses.push_back({motion(k), Read, cs});
    for (U v = 0; v < views; ++v)
      for (U k : {Ow, S, Edge, Store}) p.uses.push_back({lit(v, k), Read, cs});
    for (U v = 0; asked.glass && v < kViews; ++v) {
      p.uses.push_back(own(GlassMotions + v, Read, cs));
      for (U k : {GlassLight, GlassDisplay, GlassNear, GlassOw, GlassS, GlassEdge, GlassStore}) p.uses.push_back({layer(v, k), Read, cs});
    }
    if (asked.below) p.uses.push_back(own(BelowMotion, Read, cs)), p.uses.push_back(own(BelowNear, Read, cs));
    for (U k = 0; k < overlays.size(); ++k) {
      p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels), Read, cs});
      if (overlays[k].form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles), Read, cs});
    }
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), asked.glass ? own(Lists, Read, cs) : UseTemplate{motion(MotionLists), Read, cs}, {motion(MotionKinds), Read, cs},
                      asked.glass ? own(Queue, Read, indirect) : UseTemplate{motion(MotionQueue), Read, indirect}, {SlotRef::output(), to, cs}}, shades, 1'000'000);
    if (asked.glass) p.uses.push_back(own(Kinds, Read, cs));
    seen(p);
    return p;
  };
  const auto fill = [&](U s) { return PassTemplate{"", gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}}; };
  const auto lists = [&](std::vector<UseTemplate> uses, U dispatches, Address price) {
    uses.push_back(own(Values, Read, cs)), uses.push_back(own(Refs, Read, cs));
    return compute(std::move(uses), dispatches, price);
  };
  const auto pass = [&](Pass which, U v) -> PassTemplate {
    switch (which) {
      case ShapesBelow:
      case ShapesOfGlass: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(asked.of(Shapes), Write, gpu::kStageColorTarget), own(asked.of(ShapeDepth), Write, gpu::kStageDepthTarget), own(asked.motions(v), Read, gpu::kStageVertex),
                        own(asked.of(ShapeSlot(Records + v)), Read, gpu::kStageVertex)}, {}, {}};
        shape_uses(p, nodes.front());
        if (which == ShapesBelow) p.uses.push_back({motion(MotionNear), Read, gpu::kStageFragment});
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case CopyLists: return {"", gpu::PassKind::Copy, 0, Axis::None, {{motion(MotionLists), Read, copy}, own(Lists, Write, copy)}, {}, {}};
      case CopyOwn: return {"", gpu::PassKind::Copy, 0, Axis::None, {{motion(MotionLists), Read, copy}, own(Own, Write, copy)}, {}, {}};
      case MoveGlass: {
        auto p = compute({own(asked.motions(v), Read, cs), own(Own, ReadWrite, cs), {layer(v, GlassTiles), Read, indirect}, {layer(v, GlassNear), Read, cs}, {motion(Motion0 + v), Read, cs},
                          own(GlassMotions + v, Write, cs)}, 1, 100'000);
        if (shapes) p.uses.push_back(own(asked.of(Shapes), Read, cs));
        return p;
      }
      case ClearCounts: return fill(Counts);
      case ClearOver: return fill(Over);
      case ClearKinds: return fill(Kinds);
      case ClearQueue: return fill(Queue);
      case Sweep: return lists({own(Own, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), own(Kinds, ReadWrite, cs)}, kViews, 10'000);
      case Clear:
      case Again: return lists({own(Own, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), own(Kinds, ReadWrite, cs)}, kViews, 10'000);
      case Distinct: return lists({own(Own, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), own(Lists, ReadWrite, cs)}, kViews, 40'000);
      case Sort: return lists({own(Own, Read, cs), own(Lists, Read, cs), {motion(MotionKinds), Read, cs}, own(Kinds, ReadWrite, cs), own(Queue, ReadWrite, cs)}, 1, 10'000);
      case MoveBelow: {
        auto p = compute({own(Motions, Read, cs), own(Chunks, Read, cs), {motion(MotionTiles), Read, indirect}, own(BelowMotion, Write, cs), own(BelowNear, Write, cs)}, 1, 50'000);
        if (shapes) p.uses.push_back(own(asked.of(Shapes), Read, cs));
        for (U k : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Below, 0, k), Read, cs});
        return p;
      }
      case Views: {
        auto p = compute({own(Refs, Write, cs)}, 2 * views + (asked.several ? U(overlays.size()) : 0), 0);
        seen(p);
        return p;
      }
      case ClearVaried: return fill(Varied);
      case Shade: {
        auto p = picture(asked.glass ? kShades : kShades - 1, Write);
        if (asked.several) p.uses.push_back(own(Varied, ReadWrite, cs));
        return p;
      }
      case ShadeOver: {
        auto p = picture(1, ReadWrite);
        p.uses.push_back(own(Varied, Read, indirect));
        return p;
      }
    }
    throw std::logic_error("shutter lookup: no such pass");
  };
  for (const auto& [which, v] : order(asked)) {
    f.passes.push_back(pass(which, v));
    f.passes.back().name = "shutter." + std::string(kNames[which]) + (which == ShapesOfGlass || which == MoveGlass ? std::to_string(v) : "");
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
  if (const std::size_t k = n.inputs[Overlay].size(); k > 1 && (k != p[Steps].u || k > kOverlays)) return "the shutter takes one overlay, or one for each of its steps, eight at the most";
  if (n.inputs[Below].size() > 1 || n.inputs[Lit].size() != kViews + n.inputs[Below].size()) return "the shutter takes two lit views, and one of the layer under the first with its surfaces";
  if (n.inputs[Layer].size() != (has_layer(*f.description->scene3) ? kViews : 0)) return "the shutter takes a transparent layer for each of its views where the frame has any";
  if (n.inputs[Formulas].size() != view->view3d.surface_groups) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Address view_records(const regions::FrameContext& f) { return f.producers.view->view3d.record_count; }

Sizes sizes(const SizeContext& c, bool shapes) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const Asked asked(*c.nodes.front(), shapes);
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  s.slots.assign(asked.slots(), 0);
  s.extents.assign(asked.slots(), {0, 0});
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = (kViews + 1) * kGivenRef + kOverlays * kOverlayRef;
  s.slots[Motions] = asked.below || asked.glass ? motion_bytes(*f.producers.shutter, 0) : 4;
  s.slots[Chunks] = asked.below ? (1 + Address(f.producers.view->triangle_ids().chunks)) * 4 : 4;
  s.extents[BelowMotion] = s.extents[BelowNear] = asked.below ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.slots[Varied] = asked.several ? 16 + Address(c.width) * c.height * 4 : 16;
  const Address n = Address(tiles(width)) * tiles(height);
  if (asked.glass) {  // of the layer alone, but for the lists
    s.slots[LaterMotions] = motion_bytes(*f.producers.shutter, 1);
    for (U v = 0; v < kViews; ++v) s.extents[GlassMotions + v] = {width, height};
    s.slots[Own] = n * kViews * kList;
    s.slots[Counts] = n * kOwnLists * 4;
    s.slots[Over] = 16;
    s.slots[Given] = n * kOwnLists * kGiven * 4;
    s.slots[Lists] = 2 * n * kOwnLists * kList;
    s.slots[Kinds] = n * 4;
    s.slots[Queue] = (4 + n) * kKinds * 4;
  }
  if (shapes) {
    for (U v = 0; v < kViews; ++v) s.slots[asked.of(ShapeSlot(Records + v))] = std::max<Address>(1, view_records(f)) * sizeof(DrawRecord);
    s.extents[asked.of(Shapes)] = s.extents[asked.of(ShapeDepth)] = {width, height};
    Address corners = 0;
    for (U draw : f.producers.shutter->changing) corners += f.producers.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c, U fits, bool shapes) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  regions::composite_step::upload(c, Tables);
  const Asked asked(*c.nodes.front(), shapes);
  const U steps = c.nodes.front()->params[Steps].u, width = f.width() + 2 * data.margin, height = f.height() + 2 * data.margin;
  Params p = params_of(c.frame, width, height, steps, fits);
  // The nearness kept is one over the distance, but where it is compared with a transparent layer's (kKept).
  if (asked.glass) p.glass = 1;
  else p.far = 0;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  std::array<std::byte, sizeof(StepUniforms)> step;  // no pass reads it
  for (U v = 0; shapes && v < (asked.glass ? kViews : U(asked.below)); ++v)
    raster_step::upload(c.frame, part(v, steps).step, {width, height, data.margin}, step, c.stream[asked.of(ShapeSlot(Records + v))]);
  if (asked.below || asked.glass) put_motions(data, 0, c.stream[Motions]);
  if (asked.glass) put_motions(data, 1, c.stream[LaterMotions]);
  if (!asked.below) return;
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c, bool shapes) {
  const auto& node = *c.nodes.front();
  const Asked asked(node, shapes);
  const auto [pass, view] = order(asked)[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  const U width = c.width + 2 * data.margin, height = c.height + 2 * data.margin;
  const Address n = Address(tiles(width)) * tiles(height);
  switch (pass) {
    case ClearVaried:
    case ClearOver: c.list.fill(c.pass, 0, 16, 0); return;
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, 16 * kKinds, 0); return;
    case CopyLists: c.list.copy(c.pass, 0, 0, n * kOwnLists * kList); return;
    case CopyOwn: c.list.copy(c.pass, n * kOwnLists * kList, 0, n * kViews * kList); return;
    case ShapesBelow: return record_shapes(c, c.pipelines[DrawShape], 0, steps, width, height, false, 2);
    case ShapesOfGlass: return record_shapes(c, c.pipelines[DrawShape], view, steps, width, height, true);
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
    const Moved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), by.address(motion(MotionTiles)),
                  width, height, q.scale, tolerance(c.height), {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective, 0,
                  by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(SlotRef::own(BelowNear)), by.handle(SlotRef::own(BelowMotion)),
                  shapes ? by.handle(SlotRef::own(asked.of(Shapes))) : 0};
    e->dispatchIndirect(c.pipelines[CsMovedUnder], &p, sizeof p, by.use(motion(MotionTiles)), 16);
    e->end();
    return;
  }
  // The layer's own lists have the places after the solid surfaces' (shutter.slang's slotOf).
  const Address own_lists = by.address(SlotRef::own(Own)) - n * kViews * kList;
  if (pass == MoveGlass) {
    const Part q = part(view, steps);
    const GlassPush p{by.address(SlotRef::own(asked.motions(view))), width, height, q.scale, tolerance(c.height), own_lists + view * n * kList, by.address(layer(view, GlassTiles)),
                      depth_range(c.frame, q.step), 0, by.handle(layer(view, GlassNear)), by.handle(motion(Motion0 + view)), by.handle(SlotRef::own(GlassMotions + view)),
                      shapes ? by.handle(SlotRef::own(asked.of(Shapes))) : 0};
    e->dispatchIndirect(c.pipelines[CsGlassMotion], &p, sizeof p, by.use(layer(view, GlassTiles)), 0);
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
        p.glass_motion = by.handle(SlotRef::own(GlassMotions + v)), p.glass_near = by.handle(layer(v, GlassNear));
        p.glass = by.handle(layer(v, GlassLight)), p.display = by.handle(layer(v, GlassDisplay));
        p.whole_ow = by.handle(layer(v, GlassOw)), p.whole_s = by.handle(layer(v, GlassS)), p.whole_edge = by.handle(layer(v, GlassEdge));
      }
      p.ow = by.handle(lit(v, Ow)), p.s = by.handle(lit(v, S)), p.edge = by.handle(lit(v, Edge));
      p.motion = by.handle(below ? SlotRef::own(BelowMotion) : motion(Motion0 + v));
      p.near = by.handle(below ? SlotRef::own(BelowNear) : motion(v ? MotionNear1 : MotionNear));
      put_record(*e, c.pipelines[CsRefs], refs + v * kGivenRef, p);
    }
    for (U k = 0; asked.several && k < overlays; ++k) {
      const OverlayPush p{refs + (kViews + 1) * kGivenRef + k * kOverlayRef, by.address(SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels)),
                          by.address(SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles))};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = f.view() << 8 | 1 | (asked.below ? kUnder : 0) | overlays << 16;
  p.tables = by.address(SlotRef::own(Tables)), p.params = by.address(SlotRef::own(Values)), p.views = refs;
  p.lists = by.address(motion(MotionLists)), p.kinds = p.given = by.address(motion(MotionKinds)), p.queue = by.address(motion(MotionQueue));
  if (asked.glass) {
    p.flags |= kKept | (display_glass(c.frame) ? kDisplayGlass : 0);
    p.lists = by.address(SlotRef::own(Lists)), p.kinds = by.address(SlotRef::own(Kinds)), p.queue = by.address(SlotRef::own(Queue));
  }
  if (pass >= Sweep && pass <= Sort) {
    p.own = own_lists, p.over = by.address(SlotRef::own(Over));
    p.counts = by.address(SlotRef::own(Counts)) - n * kOwnLists * 4;
    if (pass != Sort) p.given = by.address(SlotRef::own(Given)) - n * kOwnLists * kGiven * 4;
    for (U v = 0; v < (pass == Sort ? 1 : kViews); ++v) {
      p.which = kViews + v;
      if (pass == Sweep || pass == Sort) e->dispatch(c.pipelines[pass == Sweep ? CsSweep : CsKinds], &p, sizeof p, U(n + 63) / 64);
      else if (pass == Distinct) e->dispatch(c.pipelines[CsLists], &p, sizeof p, U(n), 2);
      else e->dispatchIndirect(c.pipelines[pass == Clear ? CsClear : CsAgain], &p, sizeof p, by.use(SlotRef::own(Over)), 0);
    }
    e->end();
    return;
  }
  if (asked.several) {
    p.overlays = refs + (kViews + 1) * kGivenRef;
    p.varied = by.address(SlotRef::own(Varied));
  } else {
    p.overlay = by.address(SlotRef::input(Overlay, 0, regions::OverlayPixels));
    p.over = by.address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
  }
  p.picture = by.handle(SlotRef::output());
  const U one = one_light(c.frame) ? CsOne : 0;
  if (pass == ShadeOver) {
    e->dispatchIndirect(c.pipelines[(asked.glass ? CsOverGlass : CsOver) + one], &p, sizeof p, by.use(SlotRef::own(Varied)), 0);
  } else {
    const U queue = by.use(asked.glass ? SlotRef::own(Queue) : motion(MotionQueue));
    for (U k = 0; k < (asked.glass ? kShades : kShades - 1); ++k) e->dispatchIndirect(c.pipelines[CsStill + k + one], &p, sizeof p, queue, 16 * k);
  }
  e->end();
}

}  // namespace

void register_shutter_lookup(Registry& r, U fits) {
  register_shutter_motion(r, fits), register_shutter_glass(r);
  register_under_surfaces_kind(r), register_under_surfaces(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *whole = r.kind(kShutter);
  if (!whole || !r.kind(kWideLit)) throw std::logic_error("register_shutter_lookup: after register_shutter and register_lit");
  NodeKind k = *whole;
  k.id = kShutterLookup;
  PortDecl moved, light, below, glass;
  moved.name = "motion";
  light.name = "light", light.list = true;
  below.name = "under", below.list = true;
  glass.name = "glass", glass.list = true;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1), glass};
  require(r.add_kind(std::move(k), &error));

  // Two members, the first for the frames without a surface that changes its shape.
  for (const bool shapes : {false, true}) {
    Implementation i;
    i.kind = kShutterLookup;
    i.id = shapes ? "shutter.given" : "shutter.given.rigid";
    i.group = "shutter.given";
    i.classes = {gpu::DeviceClass::VulkanCore};
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {regions::kPackagePicture, "", {std::vector<std::string>{exprnodes::kForm}, {kOpenForm}, {kY10}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}, {kGlassForm}}};
    const auto moves = shaders::view_moved(), glasses = shaders::view_motion(), lookup = regions::shaders::shutter_given(), lookup_one = regions::shaders::shutter_given_one();
    auto& x = i.exec;
    x.modules = {moves, glasses, lookup, lookup_one};
    x.pipelines = {gpu::ComputePipelineDesc{lookup, "csRefs", "shutter.given.csRefs"}, gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.given.csOverlays"},
                   gpu::ComputePipelineDesc{moves, shapes ? "csMovedUnderShapes" : "csMovedUnder", "shutter.moved.under"}, gpu::ComputePipelineDesc{glasses, "csGlassMotion", "shutter.given.csGlassMotion"}};
    for (const char* entry : {"csSweep", "csClear", "csAgain", "csLists", "csKinds"}) x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.given.") + entry});
    for (const auto& module : {lookup, lookup_one})
      for (const char* entry : {"csStill", "csPlain", "csGeneral", "csGlass", "csOver", "csOverGlass"})
        x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(module == lookup ? "shutter.given." : "shutter.given.one.") + entry});
    if (shapes) x.modules.push_back(shaders::view_shape()), x.pipelines.push_back(shape_pipeline());
    x.plan = [shapes](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, shapes); };
    x.sizes = [shapes](const SizeContext& c) { return sizes(c, shapes); };
    x.cpu = [fits, shapes](const CpuContext& c) { upload(c, fits, shapes); };
    x.record = [shapes](RecordContext& c) { record(c, shapes); };
    x.fits = [shapes](const FitContext& c) {
      const auto& f = regions::FrameContext::from(c.frame);
      return c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
             (shapes || c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0));
    };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutterLookup, gpu::DeviceClass::VulkanCore, {"shutter.given"}, &error));
}

}  // namespace palladion::render::view3d
