#include "palladion/render/view3d/shutter.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Address = std::uint64_t;
using enum gpu::Access;

constexpr U kViews = 2;

// motion.slang's.
struct MotionPush {
  Address draws;
  U width, height;
  float scale, tolerance;
  Address own, color, depth, ow, s, motion, near;
};
static_assert(sizeof(MotionPush) == shaders::push::view_motion::g::size);

// regions/shutter.slang's.
constexpr U kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kLists = 2 * 2;  // lists a tile and view: layer, near and far
constexpr Address kList = 8 + 4 * kMost, kRef = 80;
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, glass, fits, margin;
};
struct Push {
  Address tables = 0, params = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address picture = 0;
};
static_assert(sizeof(Push) == regions::shaders::push::shutter::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0, pad = 0;
  Address ow = 0, s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, raster = 0;
  float at = 0, from = 0, until = 0, none = 0;
};
static_assert(sizeof(RefPush) == regions::shaders::push::shutter::ref::size);

enum Param : U { Background, FrameSize, View, Scene, Steps };
enum Port : U { Surfaces, Overlay };
// Each view's own, twice; then one raster for both, and the lookup's.
enum ViewSlot : U { Uniforms, Records, Motions, Ow, S, Motion, Near, kViewSlots };
enum Slot : U { Color = kViews * kViewSlots, Depth, Tables, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue, kSlots };
constexpr U slot(U view, ViewSlot s) { return view * kViewSlots + s; }
enum Pass : U { Raster1, Motion1, Raster0, Motion0, Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, Shade };
enum Pipeline : U { DrawView, CsMotion, CsMotionOne, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsStill };
constexpr const char* kKernels[] = {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csStill", "csPlain", "csGeneral"};
constexpr U kShades = 3;  // still, plain, general: no view here has a transparent layer

U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }
// Whole tiles, 96 px at 4K: a quarter of the longest motion in the shutter is what a view needs.
U margin_of(U height) { return tiles((48 * height + 1079) / 1080) * kTile; }

float tolerance(U height) { return 4 * float(height) / 2160; }  // px between motions that count as one
// Whether a pixel's light fits one texture, the rest of it being background (shutter.slang's ONE_LIGHT).
constexpr U kOneLight = 4;
bool one_light(const void* frame) {
  return std::ranges::none_of(regions::FrameContext::from(frame).description->scene3->draws,
                              [](const scene::Draw3& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; });
}

// A view in the middle of its half of the shutter. Step s opens at s / steps, so the shutter's end lies one past the last
// step: what moves goes on for that long as it went since the middle.
struct Part {
  U step, from, to;
  float scale, at, begin, end;
};
Part part(U view, U steps) {
  const U half = steps / 2;
  return {view * half + half / 2, view * half, view ? steps - 1 : half, view ? float(half) / float(half - 1) : 1.f,
          float(2 * view + 1) / 4, float(view) / 2, float(view + 1) / 2};
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  Fragment f;
  f.cpu = true;
  const auto raster = raster_step::slots();
  const auto texture = [](const char* role, gpu::Format format) {
    return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage};
  };
  for (U v = 0; v < kViews; ++v)
    f.slots.insert(f.slots.end(), {raster[0], raster[1], {"motions", Bytes, Stream}, texture("ow", gpu::Format::RGBA16Float),
                                   texture("s", gpu::Format::RGBA16Float), texture("motion", gpu::Format::RG16Float),
                                   texture("near", gpu::Format::R32Float)});
  f.slots.push_back(raster[raster_step::kColor]);
  f.slots.push_back(raster[raster_step::kDepth]);
  f.slots.back().usage |= gpu::kTexSampled;
  f.slots.insert(f.slots.end(), {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"own"}, {"counts"},
                                 {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}});
  const auto fixed = Cost::Fs::fs(8'000'000'000ull);
  // The first view last: its samples stay in the raster for the tiles that are copied.
  for (U v : {1u, 0u}) {
    auto draw = raster_step::pass(pc.device_class, nodes.front());
    const U to[] = {slot(v, Uniforms), slot(v, Records), Color, Depth};
    for (auto& use : draw.uses)
      if (use.slot.space == SlotRef::Space::Own) use.slot.index = to[use.slot.index];
    draw.name = "shutter.view" + std::to_string(v);
    f.passes.push_back(std::move(draw));
    PassTemplate motion{"shutter.motion" + std::to_string(v), gpu::PassKind::Compute, 0, Axis::None,
                        {own(slot(v, Motions), Read, cs), own(Color, Read, cs), own(Depth, Read, cs), own(slot(v, Ow), Write, cs),
                         own(slot(v, S), Write, cs), own(slot(v, Motion), Write, cs), own(slot(v, Near), Write, cs), own(Own, v ? Write : ReadWrite, cs)}, {}, {}};
    motion.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(200'000)}}};
    f.passes.push_back(std::move(motion));
  }
  const auto add = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses, U dispatches = 1, Address pixel_fs = 0) {
    PassTemplate p{name, kind, 0, Axis::None, std::move(uses), {}, {}};
    if (kind == gpu::PassKind::Compute) p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    f.passes.push_back(std::move(p));
  };
  const auto fill = [&](const char* name, U s) { add(name, gpu::PassKind::Fill, {own(s, Write, copy)}); };
  const auto with = [&](std::vector<UseTemplate> uses, bool views) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    for (U v = 0; views && v < kViews; ++v)
      for (ViewSlot s : {Ow, S, Motion, Near}) uses.push_back(own(slot(v, s), Read, cs));
    return uses;
  };
  using enum gpu::PassKind;
  add("shutter.views", Compute, with({own(Refs, Write, cs), own(Color, Read, cs)}, true), kViews);
  std::erase_if(f.passes.back().uses, [](const UseTemplate& u) { return u.slot == SlotRef::own(Values) || (u.slot == SlotRef::own(Refs) && u.access == Read); });
  fill("shutter.clear.counts", Counts);
  fill("shutter.clear.over", Over);
  fill("shutter.clear.kinds", Kinds);
  fill("shutter.clear.queue", Queue);
  add("shutter.sweep", Compute, with({own(Own, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), own(Kinds, ReadWrite, cs)}, false), kViews, 10'000);
  for (const char* name : {"shutter.clear.full", "shutter.again"})
    add(name, Compute, with({own(Own, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), own(Kinds, ReadWrite, cs)}, false), kViews, 10'000);
  add("shutter.lists", Compute, with({own(Own, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), own(Lists, Write, cs)}, false), kViews, 40'000);
  add("shutter.kinds", Compute, with({own(Own, Read, cs), own(Lists, Read, cs), own(Kinds, ReadWrite, cs), own(Queue, ReadWrite, cs)}, false), 1, 10'000);
  add("shutter.picture", Compute, with({own(Tables, Read, cs), own(Color, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                                        {SlotRef::output(), Write, cs}, {SlotRef::input(Overlay, 0, regions::OverlayPixels), Read, cs}}, true), kShades, 1'000'000);
  if (nodes.front().inputs[Overlay].at(0).form == regions::kOverlayTiled)
    f.passes.back().uses.push_back({SlotRef::input(Overlay, 0, regions::OverlayTiles), Read, cs});
  return f;
}

// Why the frame's data is not the node's, or "".
std::string mismatch(const SizeContext& c) {
  const auto& p = c.nodes.front()->params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || view->source != f.description || view->width != c.width || view->height != c.height)
    return "the shutter's views have no prepared data, or another frame's";
  if (p[View].hash != f.description->view->hash || p[Scene].hash != f.description->scene3->hash || p[Steps].u != view->view3d.steps3d)
    return "the shutter does not match the prepared description";
  if (p[Steps].u < 4 || p[Steps].u % 4) return "the shutter takes four steps or a multiple of it";
  if (c.nodes.front()->inputs[Surfaces].size() != view->view3d.surfaces.size()) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const U margin = margin_of(c.height), width = c.width + 2 * margin, height = c.height + 2 * margin;
  const Address n = Address(tiles(width)) * tiles(height), lists = n * kViews * kLists;
  s.slots.assign(kSlots, 0);
  s.extents.assign(kSlots, {0, 0});
  for (U v = 0; v < kViews; ++v) {
    s.slots[slot(v, Uniforms)] = sizeof(StepUniforms);
    s.slots[slot(v, Records)] = std::max<Address>(1, f.producers.view->view3d.record_count) * sizeof(DrawRecord);
    s.slots[slot(v, Motions)] = std::max<Address>(1, f.description->scene3->draws.size()) * sizeof(DrawMotion);
    for (ViewSlot t : {Ow, S, Motion, Near}) s.extents[slot(v, t)] = {width, height};
    if (one_light(c.frame)) s.extents[slot(v, S)] = {1, 1};
  }
  s.extents[Color] = s.extents[Depth] = {width, height};
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = kViews * kRef;
  s.slots[Own] = n * kViews * 2 * kList;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16;
  s.slots[Given] = lists * kGiven * 4;
  s.slots[Lists] = lists * kList;
  s.slots[Kinds] = n * 4;
  s.slots[Queue] = (4 + n) * kKinds * 4;
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  s.counts = raster_step::counts(c.frame, width, height);
  return s;
}

void upload(const CpuContext& c, U fits) {
  const auto& f = regions::FrameContext::from(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, margin = margin_of(f.height());
  for (U v = 0; v < kViews; ++v) {
    const Part p = part(v, steps);
    raster_step::upload(c.frame, p.step, margin, c.stream[slot(v, Uniforms)], c.stream[slot(v, Records)]);
    const auto motions = prepare_motion(*f.description, f.width(), f.height(), margin, p.step, p.from, p.to);
    if (!motions.empty()) std::memcpy(c.stream[slot(v, Motions)].data(), motions.data(), motions.size() * sizeof(DrawMotion));
  }
  regions::composite_step::upload(c, Tables);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  const U width = f.width() + 2 * margin, height = f.height() + 2 * margin;
  const Params p{width, height, tiles(width), tiles(height), 5 * scale, tolerance(f.height()), kMost, 4, kViews, 0, fits, margin};
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c) {
  const auto pass = Pass(c.template_index);
  const U steps = c.nodes.front()->params[Steps].u, margin = margin_of(c.height);
  const U width = c.width + 2 * margin, height = c.height + 2 * margin;
  const bool one = one_light(c.frame);
  switch (pass) {
    case Raster1: return raster_step::record(c, c.pipelines[DrawView], part(1, steps).step, true);
    case Raster0: return raster_step::record(c, c.pipelines[DrawView], part(0, steps).step, true);
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, 16 * kKinds, 0); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  // Uses are found by what they name.
  const auto use = [&](SlotRef s) {
    const auto it = std::ranges::find(c.tmpl.uses, s, &UseTemplate::slot);
    return it == c.tmpl.uses.end() || c.uses[std::size_t(it - c.tmpl.uses.begin())].empty() ? ~0u : c.uses[std::size_t(it - c.tmpl.uses.begin())][0];
  };
  const auto address = [&](SlotRef s) { const U u = use(s); return u == ~0u ? 0 : e->address(u); };
  const auto handle = [&](U s) { return e->handle(use(SlotRef::own(s))); };
  if (pass == Motion0 || pass == Motion1) {
    const U v = pass == Motion1;
    const Address own = address(SlotRef::own(Own)) + Address(v) * 2 * tiles(width) * tiles(height) * kList;
    const MotionPush p{address(SlotRef::own(slot(v, Motions))), width, height, part(v, steps).scale, tolerance(c.height), own, handle(Color),
                       handle(Depth), handle(slot(v, Ow)), one ? 0 : handle(slot(v, S)), handle(slot(v, Motion)), handle(slot(v, Near))};
    e->dispatch(c.pipelines[one ? CsMotionOne : CsMotion], &p, sizeof p, tiles(width), tiles(height));
    e->end();
    return;
  }
  if (pass == Views) {
    for (U v = 0; v < kViews; ++v) {
      const Part q = part(v, steps);
      RefPush p;
      p.to = address(SlotRef::own(Refs)) + v * kRef;
      p.ow = handle(slot(v, Ow)), p.s = handle(slot(v, S)), p.motion = handle(slot(v, Motion)), p.near = handle(slot(v, Near));
      p.raster = handle(Color);
      p.at = q.at, p.from = q.begin, p.until = q.end;
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = regions::FrameContext::from(c.frame).view() << 8 | 1 | (one ? kOneLight : 0);
  for (const auto& [s, to] : {std::pair{Tables, &p.tables}, {Values, &p.params}, {Refs, &p.views}, {Own, &p.own}, {Counts, &p.counts}, {Over, &p.over},
                              {Given, &p.given}, {Lists, &p.lists}, {Kinds, &p.kinds}, {Queue, &p.queue}})
    *to = address(SlotRef::own(s));
  const U n = tiles(width) * tiles(height);
  const auto each = [&](auto&& go) {
    for (U v = 0; v < kViews; ++v) p.which = 2 * v, go();
  };
  switch (pass) {
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, use(SlotRef::own(Over)), 0); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, use(SlotRef::own(Over)), 0); }); break;
    case Distinct: each([&] { e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Sort: e->dispatch(c.pipelines[CsKinds], &p, sizeof p, (n + 63) / 64); break;
    case Shade:
      p.overlay = address(SlotRef::input(Overlay, 0, regions::OverlayPixels));
      p.over = address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
      p.picture = e->handle(use(SlotRef::output()));
      for (U k = 0; k < kShades; ++k) e->dispatchIndirect(c.pipelines[CsStill + k], &p, sizeof p, use(SlotRef::own(Queue)), 16 * k);
      break;
    default: break;
  }
  e->end();
}

bool fits(const FitContext& c) {
  return c.within("a draw, a surface or an extent that the shutter's lookup does not take",
                  shutter_draws(*regions::FrameContext::from(c.frame).description, c.width, c.height) ? 0 : 1, 0);
}

}  // namespace

bool shutter_draws(const scene::FrameDescription& d, U width, U height) {
  if (!d.scene3 || !d.view || !width || !height || d.scene3->draws.size() > kCodedDraws) return false;
  const U margin = margin_of(height);
  if (width > 32768 || height > 32768 || Address(tiles(width + 2 * margin)) * tiles(height + 2 * margin) > 65535) return false;
  if (std::ranges::any_of(d.scene3->cards, [](const scene::Card& c) { return c.content && !c.content->draws.empty(); })) return false;
  return std::ranges::none_of(d.scene3->draws, [](const scene::Draw3& draw) {
    if (draw.translucent) return true;
    if (draw.kind != scene::Draw3::Kind::Kernel) return false;
    const auto& k = draw.kernel;
    for (std::size_t i = k.leaf_count; i < k.params.size(); ++i)
      if (std::memcmp(&k.params[i], &k.params[i - k.leaf_count], sizeof k.params[i])) return true;
    return false;
  });
}

void register_shutter(Registry& r, U most) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter: " + error); };
  const auto *view = r.kind("engine.view3d"), *composite = r.kind("engine.composite");
  if (!view || !composite || !most || most > kGiven) throw std::logic_error("register_shutter: after the view's and the composite's kinds, for 1 to 64 motions");
  NodeKind k;
  k.id = kShutter;
  k.stage = composite->stage;
  k.conversion = composite->conversion;
  k.inputs = {view->inputs.at(0), composite->inputs.at(1)};
  k.inputs[Overlay].list = false;
  k.params = {composite->params.at(0), composite->params.at(1), view->params.at(0), view->params.at(1), {"steps", ParamType::U32}};
  k.output = composite->output;
  require(r.add_kind(std::move(k), &error));

  exprnodes::ensure_streams_form(r);
  Implementation i;
  i.kind = kShutter;
  i.id = "shutter.lookup";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
             {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }}};
  i.forms = {regions::kPicture, "", {std::vector<std::string>{exprnodes::kForm}, {regions::kOverlay, regions::kOverlayTiled}}};
  const auto raster = shaders::view_coded(), motion = shaders::view_motion(), lookup = regions::shaders::shutter();
  i.exec.modules = {raster, motion, lookup};
  auto draw = raster_step::pipeline("shutter.view");
  draw.module = raster;
  i.exec.pipelines = {draw, gpu::ComputePipelineDesc{motion, "csMotion", "shutter.motion"},
                      gpu::ComputePipelineDesc{motion, "csMotionOne", "shutter.motion.one"}};
  for (const char* entry : kKernels) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.") + entry});
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = [most](const CpuContext& c) { upload(c, most); };
  i.exec.record = record;
  i.exec.fits = fits;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {"shutter.lookup"}, &error));
}

}  // namespace palladion::render::view3d
