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

enum Port : U { Formulas, Motion, Lit, Below, Overlay };
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum LitComponent : U { Ow, S, Edge, Depth, Store };  // graph::kY10's
enum Slot : U { Tables, Values, Refs, Motions, Chunks, BelowMotion, BelowNear, Varied, kSlots };
enum Pass : U { MoveBelow, Views, ClearVaried, Shade, ShadeOver };
constexpr const char* kNames[] = {"moved.under", "views.given", "clear.varied", "picture", "overlays"};
constexpr U kShades = 3;  // still, plain, general
enum Pipeline : U { CsRefs, CsOverlays, CsMovedUnder, CsStill, CsOver = CsStill + kShades, CsOne = kShades + 1 /* to the one for one light */ };

struct Asked {
  bool below, several;
  explicit Asked(const NodeShape& n) : below(!n.inputs[Below].empty()), several(n.inputs[Overlay].size() > 1) {}
  explicit Asked(const Node& n) : below(!n.inputs[Below].empty()), several(n.inputs[Overlay].size() > 1) {}
};
std::vector<Pass> order(const Asked& a) {
  std::vector<Pass> out;
  if (a.below) out.push_back(MoveBelow);
  out.push_back(Views);
  if (a.several) out.push_back(ClearVaried);
  out.push_back(Shade);
  if (a.several) out.push_back(ShadeOver);
  return out;
}

SlotRef motion(U component) { return SlotRef::input(Motion, 0, component); }
SlotRef lit(U view, U component) { return SlotRef::input(Lit, std::int32_t(view), component); }

Fragment plan(std::span<const NodeShape> nodes) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const Asked asked(nodes.front());
  Fragment f;
  f.cpu = true;
  const auto texture = [](const char* role, gpu::Format format) { return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
  f.slots = {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"motions", Bytes, Stream}, {"chunks", Bytes, Stream},
             texture("under.motion", gpu::Format::RG16Float), texture("under.near", gpu::Format::RG32Uint), {"varied"}};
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
    if (asked.below) p.uses.push_back(own(BelowMotion, Read, cs)), p.uses.push_back(own(BelowNear, Read, cs));
    for (U k = 0; k < overlays.size(); ++k) {
      p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels), Read, cs});
      if (overlays[k].form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles), Read, cs});
    }
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Refs, Read, cs), {motion(MotionLists), Read, cs}, {motion(MotionKinds), Read, cs},
                      {SlotRef::output(), to, cs}}, shades, 1'000'000);
    seen(p);
    return p;
  };
  const auto pass = [&](Pass which) -> PassTemplate {
    switch (which) {
      case MoveBelow: {
        auto p = compute({own(Motions, Read, cs), own(Chunks, Read, cs), {motion(MotionTiles), Read, indirect}, own(BelowMotion, Write, cs), own(BelowNear, Write, cs)}, 1, 50'000);
        for (U k : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Below, 0, k), Read, cs});
        return p;
      }
      case Views: {
        auto p = compute({own(Refs, Write, cs)}, views + (asked.several ? U(overlays.size()) : 0), 0);
        seen(p);
        return p;
      }
      case ClearVaried: return {"", gpu::PassKind::Fill, 0, Axis::None, {own(Varied, Write, copy)}, {}, {}};
      case Shade: {
        auto p = picture(kShades, Write);
        p.uses.push_back({motion(MotionQueue), Read, indirect});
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
  if (const std::size_t k = n.inputs[Overlay].size(); k > 1 && (k != p[Steps].u || k > kOverlays)) return "the shutter takes one overlay, or one for each of its steps, eight at the most";
  if (n.inputs[Below].size() > 1 || n.inputs[Lit].size() != kViews + n.inputs[Below].size()) return "the shutter takes two lit views, and one of the layer under the first with its surfaces";
  return "";
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const Asked asked(*c.nodes.front());
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  s.slots.assign(kSlots, 0);
  s.extents.assign(kSlots, {0, 0});
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = (kViews + 1) * kGivenRef + kOverlays * kOverlayRef;
  s.slots[Motions] = asked.below ? motion_bytes(*f.producers.shutter, 0) : 4;
  s.slots[Chunks] = asked.below ? (1 + Address(f.producers.view->triangle_ids().chunks)) * 4 : 4;
  s.extents[BelowMotion] = s.extents[BelowNear] = asked.below ? std::array<U, 2>{width, height} : std::array<U, 2>{1, 1};
  s.slots[Varied] = asked.several ? 16 + Address(c.width) * c.height * 4 : 16;
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c, U fits) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  regions::composite_step::upload(c, Tables);
  Params p = params_of(c.frame, f.width() + 2 * data.margin, f.height() + 2 * data.margin, c.nodes.front()->params[Steps].u, fits);
  p.far = 0;  // the nearness kept is one over the distance
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (c.nodes.front()->inputs[Below].empty()) return;
  put_motions(data, 0, c.stream[Motions]);
  const auto chunks = chunk_draws(*data.view);
  std::memcpy(c.stream[Chunks].data(), chunks.data(), chunks.size() * sizeof(U));
}

void record(RecordContext& c) {
  const auto& node = *c.nodes.front();
  const Asked asked(node);
  const Pass pass = order(asked)[c.template_index];
  if (pass == ClearVaried) {
    c.list.fill(c.pass, 0, 16, 0);
    return;
  }
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  const U steps = node.params[Steps].u, overlays = U(node.inputs[Overlay].size());
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == MoveBelow) {
    const auto seen = [&](U component) { return SlotRef::input(Below, 0, component); };
    const Part q = part(0, steps);
    const auto& eye = camera_of(c.frame, q.step);
    const auto depth = raster_depth(eye);
    const Moved p{by.address(SlotRef::own(Motions)), by.address(SlotRef::own(Chunks)), by.address(seen(SurfacesRest)), by.address(motion(MotionTiles)),
                  c.width + 2 * data.margin, c.height + 2 * data.margin, q.scale, tolerance(c.height), {depth[0], depth[1]}, eye.projection == schema::Projection::Perspective, 0,
                  by.handle(seen(SurfacesK)), by.handle(seen(SurfacesS)), by.handle(seen(SurfacesMore)), by.handle(SlotRef::own(BelowNear)), by.handle(SlotRef::own(BelowMotion)), 0};
    e->dispatchIndirect(c.pipelines[CsMovedUnder], &p, sizeof p, by.use(motion(MotionTiles)), 16);
    e->end();
    return;
  }
  const Address refs = by.address(SlotRef::own(Refs));
  if (pass == Views) {
    for (U v = 0; v < (asked.below ? kViews + 1 : kViews); ++v) {
      const bool below = v == kViews;
      const Part q = part(below ? 0 : v, steps);
      GivenRef p;
      p.to = refs + v * kGivenRef;
      p.at = q.at, p.from = q.begin, p.until = q.end, p.index = below ? 0 : v;
      const U store = by.use(lit(v, Store));
      p.samples = e->address(store);
      p.records = U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + store].slot].bytes / 64));
      p.ow = by.handle(lit(v, Ow)), p.s = by.handle(lit(v, S)), p.edge = by.handle(lit(v, Edge));
      p.motion = by.handle(below ? SlotRef::own(BelowMotion) : motion(Motion0 + v));
      p.near = by.handle(below ? SlotRef::own(BelowNear) : motion(v ? MotionNear1 : MotionNear));
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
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
    e->dispatchIndirect(c.pipelines[CsOver + one], &p, sizeof p, by.use(SlotRef::own(Varied)), 0);
  } else {
    for (U k = 0; k < kShades; ++k) e->dispatchIndirect(c.pipelines[CsStill + k + one], &p, sizeof p, by.use(motion(MotionQueue)), 16 * k);
  }
  e->end();
}

}  // namespace

bool lookup_draws(const scene::FrameDescription& d, U width, U height) {
  return shutter_draws(d, width, height) && d.scene3->cards.empty() &&
         std::ranges::none_of(d.scene3->draws, [](const scene::Draw3& draw) { return draw.translucent || changes(draw); });
}

void register_shutter_lookup(Registry& r, U fits) {
  register_shutter_motion(r, fits);
  register_under_surfaces_kind(r), register_under_surfaces(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const NodeKind *whole = r.kind(kShutter);
  if (!whole || !r.kind(kWideLit)) throw std::logic_error("register_shutter_lookup: after register_shutter and register_lit");
  NodeKind k = *whole;
  k.id = kShutterLookup;
  PortDecl moved, light, below;
  moved.name = "motion";
  light.name = "light", light.list = true;
  below.name = "under", below.list = true;
  k.inputs = {whole->inputs.at(0), moved, light, below, whole->inputs.at(1)};
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = kShutterLookup;
  i.id = "shutter.given.opaque";
  i.group = "shutter.given";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kPicture, "", {std::vector<std::string>{exprnodes::kForm}, {kOpenForm}, {kY10}, {kSurfacesForm}, {regions::kOverlay, regions::kOverlayTiled}}};
  const auto moves = shaders::view_moved(), lookup = regions::shaders::shutter_given(), lookup_one = regions::shaders::shutter_given_one();
  auto& x = i.exec;
  x.modules = {moves, lookup, lookup_one};
  x.pipelines = {gpu::ComputePipelineDesc{lookup, "csRefs", "shutter.given.csRefs"}, gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.given.csOverlays"},
                 gpu::ComputePipelineDesc{moves, "csMovedUnder", "shutter.moved.under"}};
  for (const auto& module : {lookup, lookup_one})
    for (const char* entry : {"csStill", "csPlain", "csGeneral", "csOver"})
      x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string(module == lookup ? "shutter.given." : "shutter.given.one.") + entry});
  x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes); };
  x.sizes = sizes;
  x.cpu = [fits](const CpuContext& c) { upload(c, fits); };
  x.record = record;
  x.fits = [](const FitContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    return c.within("a draw, a surface or an extent that the shutter's lookup does not take", shutter_draws(*f.description, c.width, c.height) ? 0 : 1, 0) &&
           raster_step::fits(c) && c.within("surfaces that change shape", f.producers.shutter->changing.size(), 0);
  };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kShutterLookup, gpu::DeviceClass::VulkanCore, {"shutter.given"}, &error));
}

}  // namespace palladion::render::view3d
