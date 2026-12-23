// engine.shutter.motion (shutter.h).
#include <array>
#include <bit>
#include <stdexcept>
#include <string>
#include <vector>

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

enum Port : U { Formulas, Seen };
enum Param : U { View, Scene, Steps, Width, Height, Overlays };
enum Slot : U { Motions, Chunks = Motions + kViews, Values, Refs, Counts, Over, Given, kRigid,
                Records = kRigid, Uniforms = Records + kViews, Shapes = Uniforms + kViews, ShapeDepth, kAll };
enum Pass : U { DrawShapes, Move, Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, Search, Count, Open };
enum Pipeline : U { CsMoved, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsSearch, CsCount, CsOpen, DrawShape };
struct Placed {
  Pass pass;
  U view;
};
std::vector<Placed> order(bool shapes) {
  std::vector<Placed> out;
  if (shapes) out = {{DrawShapes, 0}, {Move, 0}, {DrawShapes, 1}, {Move, 1}};
  else out = {{Move, 0}};  // both
  for (Pass p : {Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, Search, Count, Open}) out.push_back({p, 0});
  return out;
}
constexpr const char* kNames[] = {"shapes", "moved", "views", "clear.counts", "clear.over", "clear.kinds", "clear.queue", "sweep", "clear.full", "again", "lists", "kinds", "search", "count", "open"};

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }

Fragment plan(std::span<const NodeShape> nodes, bool shapes) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  Fragment f;
  f.cpu = true;
  f.slots = {{"motions0", Bytes, Stream}, {"motions1", Bytes, Stream}, {"chunks", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"counts"}, {"over"}, {"given"}};
  if (shapes)
    f.slots.insert(f.slots.end(), {{"records0", Bytes, Stream}, {"records1", Bytes, Stream}, {"uniforms0", Bytes, Stream}, {"uniforms1", Bytes, Stream},
                                   {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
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
  const auto pass = [&](Pass which, U v) -> PassTemplate {
    switch (which) {
      case DrawShapes: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(Shapes, Write, gpu::kStageColorTarget), own(ShapeDepth, Write, gpu::kStageDepthTarget), own(Motions + v, Read, gpu::kStageVertex),
                        own(Records + v, Read, gpu::kStageVertex)}, {}, {}};
        shape_uses(p, nodes.front());
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case Move: {
        auto p = compute({own(Chunks, Read, cs), product(MotionOwn, v ? ReadWrite : Write, cs)}, shapes ? 1 : kViews, 200'000);
        for (U k = shapes ? v : 0; k < (shapes ? v + 1 : kViews); ++k) {
          p.uses.insert(p.uses.end(), {own(Motions + k, Read, cs), product(k ? MotionNear1 : MotionNear, Write, cs), product(Motion0 + k, Write, cs)});
          for (U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, std::int32_t(k), component), Read, cs});
        }
        if (shapes) p.uses.push_back(own(Shapes, Read, cs));
        return p;
      }
      case Views:
        return compute({own(Refs, Write, cs), product(MotionNear, Read, cs), product(MotionNear1, Read, cs), product(Motion0, Read, cs), product(Motion1, Read, cs)}, kViews, 0);
      case ClearCounts: return fill(own(Counts, Write, copy));
      case ClearOver: return fill(own(Over, Write, copy));
      case ClearKinds: return fill(product(MotionKinds, Write, copy));
      case ClearQueue: return fill(product(MotionQueue, Write, copy));
      case Sweep:
        return lists({product(MotionOwn, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), product(MotionKinds, ReadWrite, cs)}, kViews, 10'000);
      case Clear:
      case Again:
        return lists({product(MotionOwn, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), product(MotionKinds, ReadWrite, cs)}, kViews, 10'000);
      case Distinct: return lists({product(MotionOwn, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), product(MotionLists, Write, cs)}, kViews, 40'000);
      case Sort: return lists({product(MotionOwn, Read, cs), product(MotionLists, Read, cs), product(MotionKinds, ReadWrite, cs), product(MotionQueue, ReadWrite, cs)}, 1, 10'000);
      case Search:
        return lists({product(MotionLists, Read, cs), product(MotionKinds, ReadWrite, cs), product(MotionQueue, Read, indirect), product(MotionNear, Read, cs),
                      product(MotionNear1, Read, cs), product(Motion0, Read, cs), product(Motion1, Read, cs)}, 1, 1'000'000);
      case Count: return lists({product(MotionKinds, Read, cs), own(Counts, Write, cs)}, 1, 1'000);
      case Open: return lists({product(MotionKinds, Read, cs), own(Counts, Read, cs), product(MotionTiles, Write, cs)}, 1, 1'000);
    }
    throw std::logic_error("shutter motion: no such pass");
  };
  for (const auto& [which, v] : order(shapes)) {
    auto p = pass(which, v);
    p.name = "shutter." + std::string(kNames[which]) + (shapes && which <= Move ? std::to_string(v) : "");
    f.passes.push_back(std::move(p));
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
  if (c.nodes.front()->inputs[Seen].size() != kViews) return "the shutter has two views";
  if (c.nodes.front()->inputs[Formulas].size() != view->view3d.surfaces.size()) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Address tile_count(U width, U height) { return Address(tiles(width)) * tiles(height); }

Sizes sizes(const SizeContext& c, bool shapes) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& data = data_of(c.frame);
  const Address n = tile_count(c.width, c.height), lists = n * kViews * 2;
  s.slots.assign(shapes ? kAll : kRigid, 0);
  s.extents.assign(s.slots.size(), {0, 0});
  for (U v = 0; v < kViews; ++v) s.slots[Motions + v] = motion_bytes(data, v);
  s.slots[Chunks] = (1 + Address(data.view->triangle_ids().chunks)) * 4;
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = kViews * kGivenRef;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16;
  s.slots[Given] = lists * kGiven * 4;
  if (shapes) {
    for (U v = 0; v < kViews; ++v) s.slots[Records + v] = std::max<Address>(1, data.view->view3d.record_count) * sizeof(DrawRecord), s.slots[Uniforms + v] = sizeof(StepUniforms);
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
  return {{(kOpenWords + n) * 4, 0, 0, 0, 0, n * kViews * kList, n * kViews * 2 * kList, n * 4, (4 + n) * kKinds * 4}};
}

void upload(const CpuContext& c, U fits, bool shapes) {
  const auto& data = data_of(c.frame);
  const U steps = c.nodes.front()->params[Steps].u;
  for (U v = 0; v < kViews; ++v) {
    put_motions(data, v, c.stream[Motions + v]);
    if (shapes) raster_step::upload(c.frame, part(v, steps).step, {c.width, c.height, data.margin}, c.stream[Uniforms + v], c.stream[Records + v]);
  }
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
  Params p = params_of(c.frame, c.width, c.height, steps, fits);
  p.far = 0;  // the nearness kept is one over the distance
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c, bool shapes, std::span<const Placed> order) {
  const auto [pass, view] = order[c.template_index];
  const auto& data = data_of(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, n = U(tile_count(c.width, c.height));
  switch (pass) {
    case DrawShapes: return record_shapes(c, c.pipelines[DrawShape], view, steps, c.width, c.height, false);
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, Address(n) * 4, 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, 16 * kKinds, 0); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == Move) {
    for (U v = shapes ? view : 0; v < (shapes ? view + 1 : kViews); ++v) {
      const auto seen = [&](U component) { return SlotRef::input(Seen, std::int32_t(v), component); };
      const Part q = part(v, steps);
      const auto& eye = camera_of(c.frame, q.step);
      const auto depth = raster_depth(eye);
      const Moved p{by.address(SlotRef::own(Motions + v)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), by.address(out(MotionOwn)) + Address(v) * n * kList,
                    c.width, c.height, q.scale, tolerance(data.view->height), {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective, 0,
                    by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(out(v ? MotionNear1 : MotionNear)), by.handle(out(Motion0 + v)),
                    shapes ? by.handle(SlotRef::own(Shapes)) : 0};
      e->dispatch(c.pipelines[CsMoved], &p, sizeof p, tiles(c.width), tiles(c.height));
    }
    e->end();
    return;
  }
  if (pass == Views) {
    for (U v = 0; v < kViews; ++v) {
      const Part q = part(v, steps);
      GivenRef p;
      p.to = by.address(SlotRef::own(Refs)) + v * kGivenRef;
      p.at = q.at, p.from = q.begin, p.until = q.end, p.index = v;
      p.near = by.handle(out(v ? MotionNear1 : MotionNear)), p.motion = by.handle(out(Motion0 + v));
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = kUnder | c.nodes.front()->params[Overlays].u << 16;
  p.params = by.address(SlotRef::own(Values)), p.views = by.address(SlotRef::own(Refs));
  p.counts = by.address(SlotRef::own(Counts)), p.over = by.address(SlotRef::own(Over));
  p.given = by.address(pass == Open ? out(MotionTiles) : SlotRef::own(Given));
  p.own = by.address(out(MotionOwn)), p.lists = by.address(out(MotionLists)), p.kinds = by.address(out(MotionKinds)), p.queue = by.address(out(MotionQueue));
  const auto each = [&](auto&& go) { for (U v = 0; v < kViews; ++v) p.which = v, go(); };
  switch (pass) {
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, by.use(SlotRef::own(Over)), 0); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, by.use(SlotRef::own(Over)), 0); }); break;
    case Distinct: each([&] { e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Sort: e->dispatch(c.pipelines[CsKinds], &p, sizeof p, (n + 63) / 64); break;
    case Search: e->dispatchIndirect(c.pipelines[CsSearch], &p, sizeof p, by.use(out(MotionQueue)), 16 * kGeneral); break;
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
  const auto texture = [](const char* name, gpu::Format format) {
    Component c;
    c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
    return c;
  };
  const auto bytes = [](const char* name, U record) {
    Component c;
    c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = record;
    return c;
  };
  require(r.add_form({kOpenForm,
                      {bytes("tiles", 4), texture("near", gpu::Format::RG32Uint), texture("near1", gpu::Format::RG32Uint), texture("motion0", gpu::Format::RG16Float),
                       texture("motion1", gpu::Format::RG16Float), bytes("own", U(kList)), bytes("lists", U(kList)), bytes("kinds", 4), bytes("queue", 4)}, "", false}, &error));
  const NodeKind *view = r.kind("engine.view3d"), *wide = r.kind(kWideSurfaces);
  if (!view || !wide || !fits || fits > kGiven) throw std::logic_error("register_shutter_lookup: after the views' kinds and the surfaces', for 1 to 64 motions");
  NodeKind k;
  k.id = kShutterMotion;
  k.stage = Stage::Data;
  PortDecl seen;
  seen.name = "seen", seen.list = true;
  ParamDecl overlays;
  overlays.name = "overlays", overlays.type = ParamType::U32;
  k.inputs = {view->inputs.at(0), seen};
  k.params = {wide->params.at(0), wide->params.at(1), wide->params.at(2), wide->params.at(3), wide->params.at(4), overlays};
  k.params[Steps].name = "steps";
  k.output = wide->output;
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));

  exprnodes::ensure_streams_form(r);
  // Two members, the first for the frames without a surface that changes its shape.
  for (const bool shapes : {false, true}) {
    Implementation i;
    i.kind = kShutterMotion;
    i.id = shapes ? "shutter.motion" : "shutter.motion.rigid";
    i.group = "shutter.motion";
    i.classes = {gpu::DeviceClass::VulkanCore};
    if (shapes) i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
                           {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
                           {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }}};
    i.forms = {kOpenForm, "", {std::vector<std::string>{exprnodes::kForm}, {kSurfacesForm}}};
    const auto moved = shaders::view_moved(), lookup = regions::shaders::shutter_motion();
    auto& x = i.exec;
    x.modules = {moved, lookup};
    x.pipelines = {gpu::ComputePipelineDesc{moved, shapes ? "csMovedShapes" : "csMoved", "shutter.moved"}};
    for (const char* entry : {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csSearch", "csCount", "csOpen"})
      x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.motion.") + entry});
    if (shapes) x.modules.push_back(shaders::view_shape()), x.pipelines.push_back(shape_pipeline());
    x.plan = [shapes](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, shapes); };
    x.outputs = outputs;
    x.sizes = [shapes](const SizeContext& c) { return sizes(c, shapes); };
    x.cpu = [fits, shapes](const CpuContext& c) { upload(c, fits, shapes); };
    x.record = [shapes, passes = order(shapes)](RecordContext& c) { record(c, shapes, passes); };
    x.fits = [shapes](const FitContext& c) { return shapes || c.within("surfaces that change shape", data_of(c.frame).changing.size(), 0); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutterMotion, gpu::DeviceClass::VulkanCore, {"shutter.motion"}, &error));
}

}  // namespace palladion::render::view3d
