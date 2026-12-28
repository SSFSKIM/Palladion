// engine.shutter.need and engine.shutter.motion (shutter.h): the same of the first view and of the second one.
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Formulas, Seen, Layer, Answers, First };  // Answers: of the first view alone; First: engine.shutter.need's, of the second view alone
enum Param : U { View, Scene, Steps, Width, Height, Overlays };
enum Slot : U { Motions, Chunks, Values, Refs, Counts, Over, Given, kRigid, Shapes = kRigid, ShapeDepth, ShapeMeshes, kAll };
enum Pass : U { ClearLists, ClearKinds, CopyLists, CopyKinds, ClearView, DrawShapes, Move, ShapesOfGlass, MoveGlass, Views, ClearCounts, ClearOver, Sweep, Clear, Again, Distinct,
                ClearTiles, Need, ClearQueue, Sort, Search, Count, Open, Tell };
constexpr const char* kNames[] = {"clear.lists", "clear.kinds", "copy.lists", "copy.kinds", "clear.view", "shapes", "moved", "shapes.glass", "moved.glass", "views.given", "clear.counts", "clear.over",
                                  "sweep", "clear.full", "again", "lists", "clear.tiles", "need", "clear.queue", "kinds", "search", "count", "open", "tell"};
enum Pipeline : U { CsMoved, CsRefs, CsSearch, CsCount, CsOpen, CsGlassMotion, CsTold, Tiles, DrawShape = Tiles + tile_sort::kPipelines, DrawShapeCopies };

struct Asked {
  bool later, shapes, glass, told;  // later: the second view; told: answers lie beside each other
  std::vector<Pass> order() const {
    std::vector<Pass> out;
    if (later) out = {CopyLists, CopyKinds};
    else out = {ClearLists, ClearKinds, ClearTiles, ClearQueue};
    out.push_back(ClearView);
    if (shapes) out.push_back(DrawShapes);
    out.push_back(Move);
    if (told) out.push_back(Tell);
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
Asked asked(const N& n, bool shapes) { return {n.inputs.size() > First, shapes, !n.inputs[Layer].empty(), !n.inputs[Answers].empty()}; }

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
SlotRef first(U component) { return SlotRef::input(First, 0, component); }
SlotRef layer(U component) { return SlotRef::input(Layer, 0, component); }

// Where the sorted tiles' passes have what they read and write: what a later node reads is a product.
// The first view's queue has the tiles of it whose finished picture some tile reads, where it has a transparent layer.
tile_sort::Where tiles_at(const Asked& a) {
  return {SlotRef::own(Values), out(ViewLists), out(ViewLists), SlotRef::own(Counts), SlotRef::own(Given), SlotRef::own(Over),
          out(ViewKinds), out(ViewQueue), out(ViewTiles), !a.later && a.glass ? std::optional(out(ViewQueue)) : std::nullopt, {}};
}
std::optional<tile_sort::Pass> tiles_of(Pass p) {
  switch (p) {
    case Sweep: return tile_sort::Pass::Sweep;
    case Clear: return tile_sort::Pass::Clear;
    case Again: return tile_sort::Pass::Again;
    case Distinct: return tile_sort::Pass::Lists;
    case Need: return tile_sort::Pass::Need;
    case Sort: return tile_sort::Pass::Kinds;
    default: return {};
  }
}

Fragment plan(std::span<const NodeShape> nodes, const Asked& a) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  Fragment f;
  f.cpu = true;
  f.slots = {{"motions", Bytes, Stream}, {"chunks", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"counts"}, {"over"}, {"given"}};
  if (a.shapes)
    f.slots.insert(f.slots.end(), {{"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}, {"shapes.meshes", Bytes, Stream}});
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
    if (const auto of = tiles_of(which)) return tile_sort::uses(*of, tiles_at(a), a.layers(), false);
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
                       {own(Shapes, Write, gpu::kStageColorTarget), own(ShapeDepth, Write, gpu::kStageDepthTarget), own(Motions, Read, gpu::kStageVertex), own(ShapeMeshes, Read, gpu::kStageVertex)}, {}, {}, ShapeMeshes};
        shape_uses(p, nodes.front());
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case Move: {
        const gpu::Access to = a.later ? ReadWrite : Write;
        auto p = compute({own(Chunks, Read, cs), product(ViewLists, ReadWrite, cs), own(Motions, Read, cs), product(ViewNear, to, cs), product(ViewMotion, to, cs)}, 1, a.later ? 50'000 : 200'000);
        for (U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, component), Read, cs});
        if (a.shapes) p.uses.push_back(own(Shapes, Read, cs));
        shape_uses(p, nodes.front(), cs);
        if (a.later) p.uses.push_back({first(ViewTiles), Read, indirect});
        return p;
      }
      case Tell: {
        auto p = compute({own(Chunks, Read, cs), product(ViewLists, ReadWrite, cs)}, 1, 200'000);
        for (U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, component), Read, cs});
        for (std::int32_t k : {0, 1})
          for (U component : {MaterialsFirst, MaterialsRest}) p.uses.push_back({SlotRef::input(Answers, k, component), Read, cs});
        shape_uses(p, nodes.front(), cs);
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
      case Search: {
        auto p = lists({product(ViewLists, Read, cs), product(ViewKinds, ReadWrite, cs), product(ViewQueue, Read, indirect)}, a.layers(), 1'000'000);
        for (U k : {ViewNear, ViewMotion}) p.uses.push_back(product(k, Read, cs)), p.uses.push_back({first(k), Read, cs});
        return p;
      }
      case Count: return lists({product(ViewKinds, Read, cs), own(Counts, Write, cs)}, 1, 1'000);
      case Open: return lists({product(ViewKinds, Read, cs), own(Counts, Read, cs), product(ViewTiles, Write, cs)}, 1, 1'000);
      default: throw std::logic_error("shutter motion: no such pass");
    }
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
  if (!steps_fit(p[Steps].u)) return "the shutter takes two steps, four or a multiple of it";
  if (!overlays_fit(p[Overlays].u)) return "the shutter takes one overlay, or two, four or eight";
  const auto& inputs = c.nodes.front()->inputs;
  if (inputs[Seen].size() != 1 || inputs[Layer].size() != has_layer(c.frame)) return "the shutter's motion takes one view, and its transparent layer where the frame has any";
  if (!inputs[Answers].empty() && (inputs[Answers].size() != 2 || inputs.size() > First)) return "a shutter's first view is told its shaders' answers at both moments, or neither's";
  if (inputs[Formulas].size() != view->view3d.products()) return "the shutter's surfaces do not match the prepared description";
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
  s.slots[Chunks] = (2 + Address(data.view->triangle_ids().chunks) + (a.later ? 0 : data.paint[0].size() + data.repainted.size())) * 4;
  s.slots[Values] = sizeof(Params) + (a.later ? 0 : data.swept.size() * sizeof(U));
  s.slots[Refs] = kViews * kGivenRef;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16;
  s.slots[Given] = lists * kGiven * 4;
  if (shapes) {
    s.slots[ShapeMeshes] = shape_meshes(*data.view);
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
  return {{(kOpenWords + n) * 4, 0, 0, 0, n * (2 * kLists + kOwn) * kList, n * 4, later ? tile_sort::queue_bytes(n) : has_layer(c.frame) ? regions::tile_list::bytes(1, U(n)) : 16}};
}

void upload(const CpuContext& c, const ShutterOptions& with, bool shapes) {
  const auto& data = data_of(c.frame);
  const U steps = c.nodes.front()->params[Steps].u;
  const bool later = asked(*c.nodes.front(), shapes).later;
  put_motions(data, later, {c.width, c.height}, c.stream[Motions]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
  if (!later) {
    std::byte* bits = c.stream[Chunks].data() + chunks.size() * sizeof(U);
    for (const auto* of : {&data.paint[0], &data.repainted})
      if (!of->empty()) std::memcpy(bits, of->data(), of->size() * sizeof(U)), bits += of->size() * sizeof(U);
  }
  Params p = params_of(c.frame, c.width, c.height, steps, with);
  p.far = 0;  // the nearness kept is one over the distance
  if (has_layer(c.frame)) p.flags |= kLayered;
  if (!later && !data.swept.empty()) {
    p.flags |= kSwept;
    std::memcpy(c.stream[Values].data() + sizeof p, data.swept.data(), data.swept.size() * sizeof(U));
  }
  const auto& scene = *data.view->source->scene3;
  if ((!scene.lines.empty() || !scene.cards.empty()) && (!data.paint[0].empty() || !data.paint[1].empty() || !data.repainted.empty())) p.flags |= kTimedPaint;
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
    case ShapesOfGlass: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], view, steps, c.width, c.height, pass == ShapesOfGlass);
    case ClearLists: c.list.fill(c.pass, 0, bytes[ViewLists], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, bytes[ViewKinds], 0); return;
    case ClearTiles: c.list.fill(c.pass, 0, kOpenWords * 4, 0); return;
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, view ? tile_sort::kHead : 16, 0); return;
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
  const Address lists = by.if_named(out(ViewLists)), own = lists ? lists + 2 * kLists * Address(n) * kList : 0;
  if (pass == Move) {
    const auto seen = [&](U component) { return SlotRef::input(Seen, 0, component); };
    const auto& eye = camera_of(c.frame, q.step);
    const auto depth = raster_depth(eye);
    const CopiedChunks copied = copied_chunks(c, *e);
    Moved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), own + view * Address(n) * kList,
            c.width, c.height, q.scale, tolerance(data.view->height), {depth[0], depth[1]}, (eye.projection == schema::Projection::Perspective ? 1u : 0u) | a.layers() << 1, copied.count, 0, copied.chunks,
            by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(out(ViewNear)), by.handle(out(ViewMotion)),
            shapes ? by.handle(SlotRef::own(Shapes)) : 0};
    if (!a.later && !data.paint[0].empty()) p.flags |= 8u;
    if (a.later) {
      p.tiles = by.address(first(ViewTiles));
      e->dispatchIndirect(c.pipelines[CsMoved], &p, sizeof p, by.use(first(ViewTiles)), 16);
    } else e->dispatch(c.pipelines[CsMoved], &p, sizeof p, tiles(c.width), tiles(c.height));
    e->end();
    return;
  }
  if (pass == Tell) {
    const auto seen = [&](U component) { return by.handle(SlotRef::input(Seen, 0, component)); };
    const auto rest = [&](std::int32_t k) { return SlotRef::input(Answers, k, MaterialsRest); };
    const auto room = [&](std::int32_t k) { return U(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + by.use(rest(k))].slot].bytes / 16); };
    const CopiedChunks copied = copied_chunks(c, *e);
    const U chunks = 2 + U(data.view->triangle_ids().chunks);
    const TellPush p{by.address(SlotRef::own(Chunks)), by.address(SlotRef::own(Chunks)) + (chunks + data.paint[0].size()) * sizeof(U), by.address(SlotRef::input(Seen, 0, SurfacesRest)), own,
                     {by.address(rest(0)), by.address(rest(1))}, copied.chunks, c.width, c.height, {room(0), room(1)}, copied.count, a.layers(),
                     seen(SurfacesK), seen(SurfacesS), seen(SurfacesMore), {by.handle(SlotRef::input(Answers, 0, MaterialsFirst)), by.handle(SlotRef::input(Answers, 1, MaterialsFirst))}};
    e->dispatch(c.pipelines[CsTold], &p, sizeof p, tiles(c.width), tiles(c.height));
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
  if (const auto of = tiles_of(pass)) {
    tile_sort::record(by, c.pipelines.subspan(Tiles, tile_sort::kPipelines), *of, tiles_at(a), {.tiles = n, .layers = a.layers(), .view = view, .own = own - lists});
    e->end();
    return;
  }
  Push p;
  p.flags = kUnder | c.nodes.front()->params[Overlays].u << 16;
  p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs));
  p.counts = by.if_named(SlotRef::own(Counts)), p.given = by.if_named(out(ViewTiles));
  p.lists = lists, p.kinds = by.if_named(out(ViewKinds)), p.queue = by.if_named(out(ViewQueue));
  switch (pass) {
    case Search:
      for (U k : {tile_sort::kGeneral, tile_sort::kGlass}) {
        if (k == tile_sort::kGlass && !a.glass) continue;
        p.which = k, e->dispatchIndirect(c.pipelines[CsSearch], &p, sizeof p, by.use(out(ViewQueue)), regions::tile_list::arguments(k));
      }
      break;
    case Count: e->dispatch(c.pipelines[CsCount], &p, sizeof p, (n + 1023) / 1024); break;
    case Open: e->dispatch(c.pipelines[CsOpen], &p, sizeof p, (n + 1023) / 1024); break;
    default: break;
  }
  e->end();
}

}  // namespace

void register_shutter_motion(Registry& r, const ShutterOptions& with) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *view = r.kind("engine.view3d"), *wide = r.kind(kWideSurfaces);
  if (!view || !wide || !with.fits || with.fits > kGiven) throw std::logic_error("register_shutter_lookup: after the views' kinds and the surfaces', for 1 to 64 motions");
  NodeKind k;
  k.stage = Stage::Data;
  PortDecl seen, glass, need, answers;
  seen.name = "seen";
  glass.name = "glass", glass.list = true;
  answers.name = "answers", answers.list = true;
  need.name = "need";
  ParamDecl overlays;
  overlays.name = "overlays", overlays.type = ParamType::U32;
  k.inputs = {view->inputs.at(0), seen, glass, answers};
  k.params = {wide->params.at(0), wide->params.at(1), wide->params.at(2), wide->params.at(3), wide->params.at(4), overlays};
  k.params[Steps].name = "steps";
  k.output = wide->output;
  k.reuse = Reuse::Frame;

  ensure_surface_forms(r);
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
      i.forms = {kShutterForm, "", {surface_forms(), {kSurfacesForm, kDrawnForm}, {kGlassForm}, {kMaterialsForm}}};
      if (later) i.forms.inputs.push_back({kShutterForm});
      const auto moved = shaders::view_moved(), lookup = regions::shaders::shutter_motion(), glasses = shaders::view_motion(), told = shaders::view_told();
      auto& x = i.exec;
      x.modules = {moved, lookup, glasses, told, tile_sort::module()};
      x.pipelines = {gpu::ComputePipelineDesc{moved, shapes ? "csMovedShapes" : "csMoved", "shutter.moved"}};
      for (const char* entry : {"csRefs", "csSearch", "csCount", "csOpen"})
        x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.motion.") + entry});
      x.pipelines.push_back(gpu::ComputePipelineDesc{glasses, "csGlassMotion", "shutter.given.csGlassMotion"});
      x.pipelines.push_back(gpu::ComputePipelineDesc{told, "csTold", "shutter.told"});
      std::ranges::copy(tile_sort::pipelines(), std::back_inserter(x.pipelines));
      if (shapes) x.modules.push_back(shaders::view_shape()), x.modules.push_back(shaders::view_shape_copies()), x.pipelines.push_back(shape_pipeline()), x.pipelines.push_back(shape_copies_pipeline());
      x.plan = [shapes](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, asked(nodes.front(), shapes)); };
      x.outputs = outputs;
      x.sizes = [shapes](const SizeContext& c) { return sizes(c, shapes); };
      x.cpu = [with, shapes](const CpuContext& c) { upload(c, with, shapes); };
      x.record = [shapes](RecordContext& c) { record(c, shapes); };
      x.fits = [shapes](const FitContext& c) { return shapes || c.within("surfaces that change shape", data_of(c.frame).changing.size(), 0); };
      require(r.add_implementation(std::move(i), &error));
    }
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {later ? "shutter.motion" : "shutter.need"}, &error));
  }
}

}  // namespace palladion::render::view3d
