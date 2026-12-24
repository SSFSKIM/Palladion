// engine.shutter.need and engine.shutter.motion (shutter.h): the same of the first view and of the second one.
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "images_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Formulas, Seen, Layer, First };  // First: engine.shutter.need's, of the second view alone
enum Param : U { View, Scene, Steps, Width, Height, Overlays };
enum Slot : U { Motions, Chunks, Values, Refs, Counts, Over, Given, kRigid, Records = kRigid, Shapes, ShapeDepth, kAll };
enum Pass : U { ClearLists, ClearKinds, CopyLists, CopyKinds, ClearView, DrawShapes, Move, ShapesOfGlass, MoveGlass, Views, ClearCounts, ClearOver, Sweep, Clear, Again, Distinct,
                ClearTiles, Need, ClearQueue, Sort, Search, Count, Open };
constexpr const char* kNames[] = {"clear.lists", "clear.kinds", "copy.lists", "copy.kinds", "clear.view", "shapes", "moved", "shapes.glass", "moved.glass", "views.given", "clear.counts", "clear.over",
                                  "sweep", "clear.full", "again", "lists", "clear.tiles", "need", "clear.queue", "kinds", "search", "count", "open"};
enum Pipeline : U { CsMoved, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsNeed, CsKinds, CsSearch, CsCount, CsOpen, CsGlassMotion, DrawShape };

struct Asked {
  bool later, shapes, glass;  // later: the second view
  std::vector<Pass> order() const {
    std::vector<Pass> out;
    if (later) out = {CopyLists, CopyKinds};
    else out = {ClearLists, ClearKinds, ClearTiles, ClearQueue};
    out.push_back(ClearView);
    if (shapes) out.push_back(DrawShapes);
    out.push_back(Move);
    if (glass && shapes) out.push_back(ShapesOfGlass);
    if (glass) out.push_back(MoveGlass);
    for (Pass p : {Views, ClearCounts, ClearOver, Sweep, Clear, Again, Distinct}) out.push_back(p);
    if (!later) out.push_back(Need);
    else for (Pass p : {ClearQueue, Sort, Search, Count, Open}) out.push_back(p);
    return out;
  }
  U layers() const { return glass ? 2 : 1; }
};
template <class N>
Asked asked(const N& n, bool shapes) { return {n.inputs.size() > First, shapes, !n.inputs[Layer].empty()}; }

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
SlotRef first(U component) { return SlotRef::input(First, 0, component); }
SlotRef layer(U component) { return SlotRef::input(Layer, 0, component); }

Fragment plan(std::span<const NodeShape> nodes, const Asked& a) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  Fragment f;
  f.cpu = true;
  f.slots = {{"motions", Bytes, Stream}, {"chunks", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"counts"}, {"over"}, {"given"}};
  if (a.shapes)
    f.slots.insert(f.slots.end(), {{"records", Bytes, Stream}, {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}});
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto product = [](U k, gpu::Access a, U stage) { return UseTemplate{out(k), a, stage}; };
  const auto compute = [](std::vector<UseTemplate> uses, U dispatches, Address pixel_fs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  const auto fill = [&](UseTemplate use) { return PassTemplate{"", gpu::PassKind::Fill, 0, Axis::None, {use}, {}, {}}; };
  const auto lists = [&](std::vector<UseTemplate> uses, U dispatches, Address price) {
    uses.push_back(own(Values, Read, cs)), uses.push_back(own(Refs, Read, cs));
    return compute(std::move(uses), dispatches, price);
  };
  const auto pass = [&](Pass which) -> PassTemplate {
    switch (which) {
      case ClearLists: return fill(product(ViewLists, Write, copy));
      case ClearKinds: return fill(product(ViewKinds, Write, copy));
      case ClearTiles: return fill(product(ViewTiles, Write, copy));
      case ClearQueue: return fill(product(ViewQueue, Write, copy));
      case ClearCounts: return fill(own(Counts, Write, copy));
      case ClearOver: return fill(own(Over, Write, copy));
      case CopyLists: return {"", gpu::PassKind::Copy, 0, Axis::None, {{first(ViewLists), Read, copy}, product(ViewLists, Write, copy)}, {}, {}};
      case CopyKinds: return {"", gpu::PassKind::Copy, 0, Axis::None, {{first(ViewKinds), Read, copy}, product(ViewKinds, Write, copy)}, {}, {}};
      case ClearView: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {product(ViewGlass, Write, gpu::kStageColorTarget)}, {}, {}};
        if (a.later) for (U k : {ViewNear, ViewMotion}) p.uses.push_back(product(k, Write, gpu::kStageColorTarget));
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {}};
        return p;
      }
      case DrawShapes:
      case ShapesOfGlass: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(Shapes, Write, gpu::kStageColorTarget), own(ShapeDepth, Write, gpu::kStageDepthTarget), own(Motions, Read, gpu::kStageVertex),
                        own(Records, Read, gpu::kStageVertex)}, {}, {}};
        shape_uses(p, nodes.front());
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case Move: {
        const gpu::Access to = a.later ? ReadWrite : Write;
        auto p = compute({own(Chunks, Read, cs), product(ViewLists, ReadWrite, cs), own(Motions, Read, cs), product(ViewNear, to, cs), product(ViewMotion, to, cs)}, 1, a.later ? 50'000 : 200'000);
        for (U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, component), Read, cs});
        if (a.shapes) p.uses.push_back(own(Shapes, Read, cs));
        if (a.later) p.uses.push_back({first(ViewTiles), Read, indirect});
        return p;
      }
      case MoveGlass: {
        auto p = compute({own(Motions, Read, cs), product(ViewLists, ReadWrite, cs), {layer(GlassTiles), Read, indirect}, {layer(GlassNear), Read, cs}, product(ViewMotion, Read, cs),
                          product(ViewGlass, ReadWrite, cs)}, 1, 100'000);
        if (a.shapes) p.uses.push_back(own(Shapes, Read, cs));
        return p;
      }
      case Views: {
        auto p = compute({own(Refs, Write, cs), product(ViewNear, Read, cs), product(ViewMotion, Read, cs)}, 2 * kViews, 0);
        if (a.later) p.uses.push_back({first(ViewNear), Read, cs}), p.uses.push_back({first(ViewMotion), Read, cs});
        return p;
      }
      case Sweep: return lists({product(ViewLists, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), product(ViewKinds, ReadWrite, cs)}, a.layers(), 10'000);
      case Clear:
      case Again:
        return lists({product(ViewLists, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), product(ViewKinds, ReadWrite, cs)}, a.layers(), 10'000);
      case Distinct: return lists({own(Counts, Read, cs), own(Given, Read, cs), product(ViewKinds, Read, cs), product(ViewLists, ReadWrite, cs)}, a.layers(), 40'000);
      case Need: return lists({product(ViewLists, Read, cs), product(ViewKinds, ReadWrite, cs), product(ViewTiles, ReadWrite, cs)}, 1, 10'000);
      case Sort: return lists({product(ViewLists, Read, cs), product(ViewKinds, ReadWrite, cs), product(ViewQueue, ReadWrite, cs)}, 1, 10'000);
      case Search: {
        auto p = lists({product(ViewLists, Read, cs), product(ViewKinds, ReadWrite, cs), product(ViewQueue, Read, indirect)}, a.layers(), 1'000'000);
        for (U k : {ViewNear, ViewMotion}) p.uses.push_back(product(k, Read, cs)), p.uses.push_back({first(k), Read, cs});
        return p;
      }
      case Count: return lists({product(ViewKinds, Read, cs), own(Counts, Write, cs)}, 1, 1'000);
      case Open: return lists({product(ViewKinds, Read, cs), own(Counts, Read, cs), product(ViewTiles, Write, cs)}, 1, 1'000);
    }
    throw std::logic_error("shutter motion: no such pass");
  };
  for (const Pass which : a.order()) {
    f.passes.push_back(pass(which));
    f.passes.back().name = "shutter." + std::string(kNames[which]) + (a.later ? "1" : "0");
  }
  return f;
}

const ShutterData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shutter; }

std::string mismatch(const SizeContext& c) {
  const auto& p = c.nodes.front()->params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || !f.producers.shutter || f.producers.shutter->view != view || view->source != f.description) return "the shutter's motion has no prepared data, or another frame's";
  const U margin = f.producers.shutter->margin;
  if (p[View].hash != f.description->view->hash || p[Scene].hash != f.description->scene3->hash || p[Steps].u != view->view3d.steps3d)
    return "the shutter's motion does not match the prepared description";
  if (c.width != view->width + 2 * margin || c.height != view->height + 2 * margin) return "the shutter's views have another margin than the prepared one";
  if (p[Steps].u < 4 || p[Steps].u % 4) return "the shutter takes four steps or a multiple of it";
  if (p[Overlays].u && (p[Overlays].u != p[Steps].u || p[Overlays].u > kOverlays)) return "the shutter takes one overlay, or one for each of its steps, eight at the most";
  const auto& inputs = c.nodes.front()->inputs;
  if (inputs[Seen].size() != 1 || inputs[Layer].size() != has_layer(*f.description->scene3)) return "the shutter's motion takes one view, and its transparent layer where the frame has any";
  if (inputs[Formulas].size() != view->view3d.surface_groups) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Address tile_count(U width, U height) { return Address(tiles(width)) * tiles(height); }

Sizes sizes(const SizeContext& c, bool shapes) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& data = data_of(c.frame);
  const Asked a = asked(*c.nodes.front(), shapes);
  const Address n = tile_count(c.width, c.height), lists = n * kLists * 2;
  s.slots.assign(shapes ? kAll : kRigid, 0);
  s.extents.assign(s.slots.size(), {0, 0});
  s.slots[Motions] = motion_bytes(data, a.later);
  s.slots[Chunks] = (1 + Address(data.view->triangle_ids().chunks)) * 4;
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = kViews * kGivenRef;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16;
  s.slots[Given] = lists * kGiven * 4;
  if (shapes) {
    s.slots[Records] = std::max<Address>(1, data.view->view3d.record_count) * sizeof(DrawRecord);
    s.extents[Shapes] = s.extents[ShapeDepth] = {c.width, c.height};
    Address corners = 0;
    for (U draw : data.changing) corners += data.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

std::vector<std::vector<Address>> outputs(const SizeContext& c) {
  const Address n = tile_count(c.width, c.height);
  const bool later = c.nodes.front()->inputs.size() > First;
  return {{(kOpenWords + n) * 4, 0, 0, 0, n * (2 * kLists + kOwn) * kList, n * 4, later ? (4 + n) * kKinds * 4 : 16}};
}

void upload(const CpuContext& c, U fits, bool shapes) {
  const auto& data = data_of(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, view = asked(*c.nodes.front(), shapes).later;
  put_motions(data, view, c.stream[Motions]);
  std::array<std::byte, sizeof(StepUniforms)> step;  // no pass reads it
  if (shapes) raster_step::upload(c.frame, part(view, steps).step, {c.width, c.height, data.margin}, step, c.stream[Records]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
  Params p = params_of(c.frame, c.width, c.height, steps, fits);
  p.far = 0;  // the nearness kept is one over the distance
  p.glass = has_layer(*regions::FrameContext::from(c.frame).description->scene3);
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c, bool shapes) {
  const Asked a = asked(*c.nodes.front(), shapes);
  const Pass pass = a.order()[c.template_index];
  const auto& data = data_of(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, n = U(tile_count(c.width, c.height)), view = a.later;
  const auto& bytes = c.sizes.output_bytes[0];
  switch (pass) {
    case DrawShapes:
    case ShapesOfGlass: return record_shapes(c, images_step::of_draws(c.pipelines, DrawShape), view, steps, c.width, c.height, pass == ShapesOfGlass);
    case ClearLists: c.list.fill(c.pass, 0, bytes[ViewLists], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, bytes[ViewKinds], 0); return;
    case ClearTiles: c.list.fill(c.pass, 0, kOpenWords * 4, 0); return;
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, view ? 16 * kKinds : 16, 0); return;
    case CopyLists: c.list.copy(c.pass, 0, 0, bytes[ViewLists]); return;
    case CopyKinds: c.list.copy(c.pass, 0, 0, bytes[ViewKinds]); return;
    case ClearView: {
      const gpu::Attachment targets[] = {{.use = 0}, {.use = 1}, {.use = 2}};
      if (auto* e = c.list.render(c.pass, std::span(targets).first(c.uses.size()), {})) e->end();
      return;
    }
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const Part q = part(view, steps);
  const Address lists = by.address(out(ViewLists)), own = lists + 2 * kLists * Address(n) * kList;
  if (pass == Move) {
    const auto seen = [&](U component) { return SlotRef::input(Seen, 0, component); };
    const auto& eye = camera_of(c.frame, q.step);
    const auto depth = raster_depth(eye);
    Moved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), own + view * Address(n) * kList,
            c.width, c.height, q.scale, tolerance(data.view->height), {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective, a.layers(), 0,
            by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(out(ViewNear)), by.handle(out(ViewMotion)),
            shapes ? by.handle(SlotRef::own(Shapes)) : 0};
    if (a.later) {
      p.tiles = by.address(first(ViewTiles));
      e->dispatchIndirect(c.pipelines[CsMoved], &p, sizeof p, by.use(first(ViewTiles)), 16);
    } else e->dispatch(c.pipelines[CsMoved], &p, sizeof p, tiles(c.width), tiles(c.height));
    e->end();
    return;
  }
  if (pass == MoveGlass) {
    const GlassPush p{by.address(SlotRef::own(Motions)), c.width, c.height, q.scale, tolerance(data.view->height), own + view * Address(n) * kList, by.address(layer(GlassTiles)),
                      depth_range(c.frame, q.step), 0, by.handle(layer(GlassNear)), by.handle(out(ViewMotion)), by.handle(out(ViewGlass)), shapes ? by.handle(SlotRef::own(Shapes)) : 0};
    e->dispatchIndirect(c.pipelines[CsGlassMotion], &p, sizeof p, by.use(layer(GlassTiles)), 0);
    e->end();
    return;
  }
  if (pass == Views) {
    for (U v = 0; v <= view; ++v) {
      const Part at = part(v, steps);
      const auto of = [&](U component) { return v == view ? out(component) : first(component); };
      GivenRef p;
      p.at = at.at, p.from = at.begin, p.until = at.end, p.index = v;
      p.near = by.handle(of(ViewNear)), p.motion = by.handle(of(ViewMotion));
      put_record(*e, c.pipelines[CsRefs], by.address(SlotRef::own(Refs)) + v * kGivenRef, p);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = kUnder | c.nodes.front()->params[Overlays].u << 16;
  p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs));
  p.counts = by.address(SlotRef::own(Counts)), p.over = by.address(SlotRef::own(Over));
  p.given = by.address(pass == Open || pass == Need ? out(ViewTiles) : SlotRef::own(Given));
  p.lists = lists, p.own = own, p.kinds = by.address(out(ViewKinds)), p.queue = by.address(out(ViewQueue));
  const auto each = [&](auto&& go) { for (U layer = 0; layer < a.layers(); ++layer) p.which = 2 * layer + view, go(); };
  switch (pass) {
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, by.use(SlotRef::own(Over)), 0); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, by.use(SlotRef::own(Over)), 0); }); break;
    case Distinct: each([&] { e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Need: e->dispatch(c.pipelines[CsNeed], &p, sizeof p, (n + 63) / 64); break;
    case Sort: e->dispatch(c.pipelines[CsKinds], &p, sizeof p, (n + 63) / 64); break;
    case Search:
      for (U k = kGeneral; k <= (a.glass ? kGlass : kGeneral); ++k) p.which = k, e->dispatchIndirect(c.pipelines[CsSearch], &p, sizeof p, by.use(out(ViewQueue)), 16 * k);
      break;
    case Count: e->dispatch(c.pipelines[CsCount], &p, sizeof p, (n + 1023) / 1024); break;
    case Open: e->dispatch(c.pipelines[CsOpen], &p, sizeof p, (n + 1023) / 1024); break;
    default: break;
  }
  e->end();
}

}  // namespace

void register_shutter_motion(Registry& r, U fits) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *view = r.kind("engine.view3d"), *wide = r.kind(kWideSurfaces);
  if (!view || !wide || !fits || fits > kGiven) throw std::logic_error("register_shutter_lookup: after the views' kinds and the surfaces', for 1 to 64 motions");
  NodeKind k;
  k.stage = Stage::Data;
  PortDecl seen, glass, need;
  seen.name = "seen";
  glass.name = "glass", glass.list = true;
  need.name = "need";
  ParamDecl overlays;
  overlays.name = "overlays", overlays.type = ParamType::U32;
  k.inputs = {view->inputs.at(0), seen, glass};
  k.params = {wide->params.at(0), wide->params.at(1), wide->params.at(2), wide->params.at(3), wide->params.at(4), overlays};
  k.params[Steps].name = "steps";
  k.output = wide->output;
  k.reuse = Reuse::Frame;

  exprnodes::ensure_streams_form(r);
  for (const char* id : {kShutterNeed, kShutterMotion}) {
    const bool later = id == kShutterMotion;
    k.id = id;
    if (later) k.inputs.push_back(need);
    require(r.add_kind(k, &error));
    // Two members, the first for the frames without a surface that changes its shape.
    for (const bool shapes : {false, true}) {
      Implementation i;
      i.kind = id;
      i.group = later ? "shutter.motion" : "shutter.need";
      i.id = shapes ? i.group : i.group + ".rigid";
      i.classes = {gpu::DeviceClass::VulkanCore};
      if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                             {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                             {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
      i.forms = {kShutterForm, "", {std::vector<std::string>{exprnodes::kForm}, {kSurfacesForm}, {kGlassForm}}};
      if (later) i.forms.inputs.push_back({kShutterForm});
      const auto moved = shaders::view_moved(), lookup = regions::shaders::shutter_motion(), glasses = shaders::view_motion();
      auto& x = i.exec;
      x.modules = {moved, lookup, glasses};
      x.pipelines = {gpu::ComputePipelineDesc{moved, shapes ? "csMovedShapes" : "csMoved", "shutter.moved"}};
      for (const char* entry : {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csNeed", "csKinds", "csSearch", "csCount", "csOpen"})
        x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.motion.") + entry});
      x.pipelines.push_back(gpu::ComputePipelineDesc{glasses, "csGlassMotion", "shutter.given.csGlassMotion"});
      if (shapes) x.modules.push_back(shaders::view_shape()), x.pipelines.push_back(shape_pipeline()), images_step::with_images(x);
      x.plan = [shapes](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, asked(nodes.front(), shapes)); };
      x.outputs = outputs;
      x.sizes = [shapes](const SizeContext& c) { return sizes(c, shapes); };
      x.cpu = [fits, shapes](const CpuContext& c) { upload(c, fits, shapes); };
      x.record = [shapes](RecordContext& c) { record(c, shapes); };
      x.fits = [shapes](const FitContext& c) { return shapes || c.within("surfaces that change shape", data_of(c.frame).changing.size(), 0); };
      require(r.add_implementation(std::move(i), &error));
    }
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {later ? "shutter.motion" : "shutter.need"}, &error));
  }
}

}  // namespace palladion::render::view3d
