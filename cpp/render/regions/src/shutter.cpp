#include "palladion/render/regions/shutter.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "ocio_views.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_motion_lookup_shaders.h"

namespace palladion::render::regions {
namespace {
using namespace graph;
using Address = std::uint64_t;
using enum gpu::Access;

// shutter_lookup.slang's.
constexpr U kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kLists = 2 * 2;  // lists a tile and view: layer, near and far
constexpr Address kList = 8 + 4 * kMost, kRef = 80;
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, glass, fits, pad;
};
struct Push {
  Address tables = 0, params = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address picture = 0;
};
static_assert(sizeof(Push) == shaders::push::motion_lookup::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0, pad = 0;
  Address ow = 0, s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, unused = 0;
  float at = 0, from = 0, until = 0, none = 0;
};
static_assert(sizeof(RefPush) == shaders::push::motion_lookup::ref::size);

enum Param : U { Background, FrameSize, Times };
enum Slot : U { Tables, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue };
enum Pass : U { Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Motions, Sweep, Clear, Again, List, Sort, Shade };
enum Pipeline : U { CsRefs, CsOwn, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsStill };
constexpr const char* kKernels[] = {"csRefs", "csOwn", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csStill", "csPlain", "csGeneral"};
constexpr U kShades = 3;  // still, plain, general: no view here has a transparent layer

U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const auto own = [](Slot s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  Fragment f;
  f.cpu = true;
  f.slots = {{"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"views"}, {"own"}, {"counts"}, {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}};
  const auto add = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses, U dispatches = 1, Address texel_fs = 0) {
    PassTemplate p{name, kind, 0, Axis::None, std::move(uses), {}, {}};
    if (kind == gpu::PassKind::Compute)
      p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"texels", Cost::Fs::fs(texel_fs)}}, dispatches};
    f.passes.push_back(std::move(p));
  };
  const auto fill = [&](const char* name, Slot s) { add(name, gpu::PassKind::Fill, {own(s, Write, copy)}); };
  // What a kernel that reads the views binds, after its own uses.
  const auto reads = [&](std::vector<UseTemplate> uses) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    for (U v = 0; v < kShutterViews; ++v) uses.push_back({SlotRef::input(0, std::int32_t(v)), Read, cs});
    return uses;
  };
  const auto lists = [&](std::vector<UseTemplate> uses) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    return uses;
  };
  using enum gpu::PassKind;
  add("shutter.views", Compute, {own(Refs, Write, cs), {SlotRef::input(0, 0), Read, cs}, {SlotRef::input(0, 1), Read, cs}}, kShutterViews);
  fill("shutter.clear.counts", Counts);
  fill("shutter.clear.over", Over);
  fill("shutter.clear.kinds", Kinds);
  fill("shutter.clear.queue", Queue);
  add("shutter.motions", Compute, reads({own(Own, Write, cs)}), kShutterViews, 60'000);
  add("shutter.sweep", Compute, lists({own(Own, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), own(Kinds, ReadWrite, cs)}), kShutterViews, 10'000);
  for (const char* name : {"shutter.clear.full", "shutter.again"})
    add(name, Compute, lists({own(Own, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), own(Kinds, ReadWrite, cs)}), kShutterViews, 10'000);
  add("shutter.lists", Compute, lists({own(Own, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), own(Lists, Write, cs)}), kShutterViews, 40'000);
  add("shutter.kinds", Compute, lists({own(Own, Read, cs), own(Lists, Read, cs), own(Kinds, ReadWrite, cs), own(Queue, ReadWrite, cs)}), 1, 10'000);
  add("shutter.picture", Compute, reads({own(Tables, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                                         {SlotRef::output(), Write, cs}, {SlotRef::input(1, 0, OverlayPixels), Read, cs}}), kShades, 1'000'000);
  if (nodes.front().inputs[1].at(0).form == kOverlayTiled)
    f.passes.back().uses.push_back({SlotRef::input(1, 0, OverlayTiles), Read, cs});
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto* frame = static_cast<const CompositeFrame*>(c.frame);
  const auto& inputs = c.nodes.front()->inputs;
  if (!frame || frame->width() != c.width || frame->height() != c.height) s.error = "shutter data missing or inconsistent with the preset";
  else if (inputs[0].size() != kShutterViews || inputs[1].size() != 1) s.error = "the shutter is looked up in two views, under one overlay that holds";
  else if (!shutter_extent(c.width, c.height)) s.error = "the picture has more tiles than one dispatch";
  if (!s.error.empty()) return s;
  const Address n = Address(tiles(c.width)) * tiles(c.height), lists = n * kShutterViews * kLists;
  s.slots = {16 + (frame->view() >= 2 ? frame::detail::kOcio.table_floats * sizeof(float) : 0), sizeof(Params), kShutterViews * kRef,
             n * kShutterViews * 2 * kList, lists * 4, 16, lists * kGiven * 4, lists * kList, n * 4, (4 + n) * kKinds * 4};
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  return s;
}

void upload(const CpuContext& c) {
  composite_step::upload(c, Tables);
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  const Params p{f.width(), f.height(), tiles(f.width()), tiles(f.height()), 5 * scale, 4 * scale, kMost, 4, kShutterViews, 0, kGiven, 0};
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c) {
  const auto pass = Pass(c.template_index);
  switch (pass) {
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, 16 * kKinds, 0); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  if (pass == Views) {
    const auto& t = c.nodes.front()->params[Times].f;
    for (U v = 0; v < kShutterViews; ++v) {
      const auto h = [&](U component) { return e->handle(c.uses[1 + v][component]); };
      RefPush p;
      p.to = e->address(c.uses[0][0]) + v * kRef;
      p.ow = h(0), p.s = h(1), p.motion = h(2), p.near = h(3);
      p.at = t[3 * v], p.from = t[3 * v + 1], p.until = t[3 * v + 2];
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  Push p;
  p.flags = f.view() << 8 | 1;
  Address* const to[] = {&p.tables, &p.params, &p.views, &p.own, &p.counts, &p.over, &p.given, &p.lists, &p.kinds, &p.queue};
  U over = 0, queue = 0;
  for (U i = 0; i < c.tmpl.uses.size(); ++i) {
    if (c.uses[i].empty()) continue;
    const SlotRef& s = c.tmpl.uses[i].slot;
    if (s.space == SlotRef::Space::Own) {
      *to[s.index] = e->address(c.uses[i][0]);
      if (s.index == Over) over = c.uses[i][0];
      if (s.index == Queue) queue = c.uses[i][0];
    } else if (s.space == SlotRef::Space::Output) p.picture = e->handle(c.uses[i][0]);
    else if (s.index == 1) (s.component == OverlayTiles ? p.over : p.overlay) = e->address(c.uses[i][0]);
  }
  const U n = tiles(c.width) * tiles(c.height);
  const auto each = [&](auto&& go) {
    for (U v = 0; v < kShutterViews; ++v) p.which = 2 * v, go();
  };
  switch (pass) {
    case Motions: each([&] { e->dispatch(c.pipelines[CsOwn], &p, sizeof p, tiles(c.width), tiles(c.height)); }); break;
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, over, 0); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, over, 0); }); break;
    case List: each([&] { e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Sort: e->dispatch(c.pipelines[CsKinds], &p, sizeof p, (n + 63) / 64); break;
    case Shade:
      for (U k = 0; k < kShades; ++k) e->dispatchIndirect(c.pipelines[CsStill + k], &p, sizeof p, queue, 16 * k);
      break;
    default: break;
  }
  e->end();
}

}  // namespace

void register_shutter(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter: " + error); };
  const auto* composite = r.kind("engine.composite");
  if (!composite) throw std::logic_error("register_shutter: engine.composite is not registered");
  NodeKind k = *composite;
  k.id = kShutter;
  k.ids = false;
  k.inputs[0].optional = false;
  k.params.push_back({"times", ParamType::F32, 3 * kShutterViews});
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = kShutter;
  i.id = "shutter.lookup";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kPicture, "", {{"y10.moving.v1"}, {kOverlay, kOverlayTiled}}};
  const auto module = shaders::motion_lookup();
  i.exec.modules = {module};
  for (const char* entry : kKernels) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("shutter.") + entry});
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = upload;
  i.exec.record = record;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {"shutter.lookup"}, &error));
}

}  // namespace palladion::render::regions
