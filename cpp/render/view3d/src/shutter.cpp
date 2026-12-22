#include "palladion/render/view3d/shutter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/view.h"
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
  Address own;
  Address color, depth, ow, s, light, motion, near;
};
static_assert(sizeof(MotionPush) == shaders::push::view_motion::g::size);

// regions/shutter.slang's.
constexpr U kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kLists = 2 * 2;  // lists a tile and view: layer, near and far
constexpr Address kList = 8 + 4 * kMost, kRef = 96;
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, glass, fits, margin;
  float close;
  U pad[3];
  float nearness[4];
};
struct Push {
  Address tables = 0, params = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address picture = 0;
};
static_assert(sizeof(Push) == regions::shaders::push::shutter::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0, pad = 0;
  Address ow = 0, s = 0, light = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, raster = 0, unused = 0;
  float at = 0, from = 0, until = 0, none = 0;
};
static_assert(sizeof(RefPush) == regions::shaders::push::shutter::ref::size);

enum Param : U { Background, FrameSize, View, Scene, Steps };
enum Port : U { Surfaces, Overlay };
// Each view's own, twice; then one raster for both, and the lookup's.
enum ViewSlot : U { Uniforms, Records, Motions, Ow, S, Light, Motion, Near, kViewSlots };
enum Slot : U { Color = kViews * kViewSlots, Depth, Tables, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue, kSlots,
                Opened = kSlots, Hidden, UnderOw, UnderS, UnderLight, UnderMotion, UnderNear, kUnderSlots };
constexpr U slot(U view, ViewSlot s) { return view * kViewSlots + s; }
enum Pass : U { Raster1, Motion1, Raster0, Motion0, Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, Shade,
                // With the layer under the nearest surfaces, over the samples that the still tiles have been copied from.
                RasterUnder, MotionUnder, ViewUnder, ShadeHidden, ClearOpened, ClearHidden };
constexpr U kShades = 3;  // still, plain, general: no view here has a transparent layer
enum Pipeline : U { DrawView, CsMotion, CsMotionOne, DrawUnder, DrawOpen, CsUnder, CsUnderOne, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsStill, CsHidden = CsStill + kShades,
                    CsOne = kShades + 1 /* from a picture's kernel to the one for one light */ };
constexpr const char* kKernels[] = {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csStill", "csPlain", "csGeneral", "csHidden"};

// Where the passes' order is not the enumeration's: what the picture's kernels count in is cleared before them.
Pass pass_of(U index, bool under) {
  if (!under || index < Shade) return Pass(index);
  constexpr Pass order[] = {ClearOpened, ClearHidden, Shade, RasterUnder, MotionUnder, ViewUnder, ShadeHidden};
  return order[index - Shade];
}
U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }
// The widest margin of a view, 256 px at 4K, in whole tiles, and what one has that a surface of unknown extent is in.
U most_margin(U height) { return tiles((128 * height + 1079) / 1080) * kTile; }
U usual_margin(U height) { return tiles((48 * height + 1079) / 1080) * kTile; }

float tolerance(U height) { return 4 * float(height) / 2160; }  // px between motions that count as one
// Whether a pixel's light fits one texture, the rest of it being background (shutter.slang's ONE_LIGHT).
constexpr U kUnder = 8;
bool one_light(const void* frame) {
  return std::ranges::none_of(regions::FrameContext::from(frame).description->scene3->draws,
                              [](const scene::Draw3& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; });
}

// The views' textures have one of two sizes, whatever the frame's margin is, so that a shot whose motion changes keeps
// taking the ones it has.
raster_step::Target target(U width, U height, U margin) {
  const U room = margin <= usual_margin(height) ? usual_margin(height) : most_margin(height);
  return {width + 2 * room, height + 2 * room, margin};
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

using Point = std::array<double, 4>;  // clip space
using Face = std::vector<Point>;
// The part of a face where `inside` is not negative; it is linear.
template <class F>
void cut(Face& face, F&& inside) {
  Face out;
  for (std::size_t i = 0; i < face.size(); ++i) {
    const Point &a = face[i], &b = face[(i + 1) % face.size()];
    const double at = inside(a), bt = inside(b);
    if (at >= 0) out.push_back(a);
    if ((at < 0) != (bt < 0)) {
      Point p;
      for (int k = 0; k < 4; ++k) p[k] = a[k] + (b[k] - a[k]) * (at / (at - bt));
      out.push_back(p);
    }
  }
  face = std::move(out);
}
// The longest motion, in px along either side, that a draw has where a view with the widest margin shows the faces of its
// box. A box round the camera has things nearer than its faces; they are left out.
double longest_motion(const regions::Box& box, const float (&mvp)[16], const DrawMotion& motion, double scale, U width, U height) {
  const double across = 1 + 2. * most_margin(height) / width, down = 1 + 2. * most_margin(height) / height;
  Point corner[8];
  for (int i = 0; i < 8; ++i)
    for (int k = 0; k < 4; ++k)
      corner[i][k] = double(mvp[k]) * (i & 1 ? box.hi : box.lo)[0] + double(mvp[4 + k]) * (i & 2 ? box.hi : box.lo)[1] +
                     double(mvp[8 + k]) * (i & 4 ? box.hi : box.lo)[2] + mvp[12 + k];
  const auto shift = [&](const float (&e)[3][4], double x, double y, double z) {
    const auto dot = [&](const float (&r)[4]) { return r[0] * x + r[1] * y + r[2] * z + r[3]; };
    const double w = dot(e[2]);
    return std::array{(dot(e[0]) - x * w) / std::max(1 + w, 1e-3), (dot(e[1]) - y * w) / std::max(1 + w, 1e-3)};
  };
  constexpr int kFaces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
  double longest = 0;
  for (const auto& f : kFaces) {
    Face face{corner[f[0]], corner[f[1]], corner[f[2]], corner[f[3]]};
    cut(face, [](const Point& p) { return p[3] - p[2]; });  // the near plane
    cut(face, [](const Point& p) { return p[3] - 1e-6; });
    cut(face, [&](const Point& p) { return across * p[3] - p[0]; });
    cut(face, [&](const Point& p) { return across * p[3] + p[0]; });
    cut(face, [&](const Point& p) { return down * p[3] - p[1]; });
    cut(face, [&](const Point& p) { return down * p[3] + p[1]; });
    for (const Point& p : face) {
      const double x = (p[0] / p[3] * .5 + .5) * width, y = (.5 - p[1] / p[3] * .5) * height, z = p[2] / p[3];
      const auto a = shift(motion.end[0], x, y, z), b = shift(motion.end[1], x, y, z);
      longest = std::max({longest, std::fabs(b[0] - a[0]) * scale, std::fabs(b[1] - a[1]) * scale});
    }
  }
  return longest;
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, bool under) {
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
                                   texture("s", gpu::Format::RGBA16Float), texture("light", gpu::Format::R32Uint), texture("motion", gpu::Format::RG16Float),
                                   texture("near", gpu::Format::RG16Float)});
  f.slots.push_back(raster[raster_step::kColor]);
  f.slots.push_back(raster[raster_step::kDepth]);
  f.slots.back().usage |= gpu::kTexSampled;
  f.slots.insert(f.slots.end(), {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"own"}, {"counts"},
                                 {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}});
  if (under)
    f.slots.insert(f.slots.end(), {{"opened"}, {"hidden"}, texture("under.ow", gpu::Format::RGBA16Float),
                                   texture("under.s", gpu::Format::RGBA16Float), texture("under.light", gpu::Format::R32Uint), texture("under.motion", gpu::Format::RG16Float),
                                   texture("under.near", gpu::Format::RG16Float)});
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
                         own(slot(v, S), Write, cs), own(slot(v, Light), Write, cs), own(slot(v, Motion), Write, cs), own(slot(v, Near), Write, cs), own(Own, v ? Write : ReadWrite, cs)}, {}, {}};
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
      for (ViewSlot s : {Ow, S, Light, Motion, Near}) uses.push_back(own(slot(v, s), Read, cs));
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
  const auto picture = [&](const char* name, U shades, gpu::Access to) {
    add(name, Compute, with({own(Tables, Read, cs), own(Color, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                             {SlotRef::output(), to, cs}, {SlotRef::input(Overlay, 0, regions::OverlayPixels), Read, cs}}, true), shades, 1'000'000);
    if (nodes.front().inputs[Overlay].at(0).form == regions::kOverlayTiled)
      f.passes.back().uses.push_back({SlotRef::input(Overlay, 0, regions::OverlayTiles), Read, cs});
  };
  if (!under) {
    picture("shutter.picture", kShades, Write);
    return f;
  }
  fill("shutter.clear.opened", Opened);
  fill("shutter.clear.hidden", Hidden);
  picture("shutter.picture", kShades, Write);
  auto& uses = f.passes.back().uses;
  std::ranges::find(uses, SlotRef::own(Kinds), &UseTemplate::slot)->access = ReadWrite;
  uses.push_back(own(Opened, ReadWrite, cs));
  uses.push_back(own(Hidden, ReadWrite, cs));
  auto draw = raster_step::pass(pc.device_class, nodes.front());
  const U to[] = {slot(0, Uniforms), slot(0, Records), Color, Depth};
  for (auto& use : draw.uses)
    if (use.slot.space == SlotRef::Space::Own) {
      use.slot.index = to[use.slot.index];
      if (use.slot.index == Color) use.access = ReadWrite;
    }
  draw.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
  draw.uses.push_back(own(Opened, Read, gpu::kStageVertex | gpu::kStageIndirect));
  draw.name = "shutter.view0.under";
  f.passes.push_back(std::move(draw));
  add("shutter.motion0.under", Compute, {own(slot(0, Motions), Read, cs), own(Color, Read, cs), own(Depth, Read, cs), own(Opened, Read, indirect),
                                         own(UnderOw, Write, cs), own(UnderS, Write, cs), own(UnderLight, Write, cs), own(UnderMotion, Write, cs), own(UnderNear, Write, cs)}, 1, 50'000);
  const std::vector<UseTemplate> layer{own(UnderOw, Read, cs), own(UnderS, Read, cs), own(UnderLight, Read, cs), own(UnderMotion, Read, cs), own(UnderNear, Read, cs)};
  add("shutter.views.under", Compute, {own(Refs, ReadWrite, cs)});
  f.passes.back().uses.insert(f.passes.back().uses.end(), layer.begin(), layer.end());
  picture("shutter.hidden", 1, ReadWrite);
  f.passes.back().uses.insert(f.passes.back().uses.end(), layer.begin(), layer.end());
  f.passes.back().uses.push_back(own(Hidden, Read, indirect));
  return f;
}

// Why the frame's data is not the node's, or "".
std::string mismatch(const SizeContext& c) {
  const auto& p = c.nodes.front()->params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& view = f.producers.view;
  if (!view || !f.producers.shutter || f.producers.shutter->view != view || view->source != f.description || view->width != c.width ||
      view->height != c.height)
    return "the shutter's views have no prepared data, or another frame's";
  if (p[View].hash != f.description->view->hash || p[Scene].hash != f.description->scene3->hash || p[Steps].u != view->view3d.steps3d)
    return "the shutter does not match the prepared description";
  if (p[Steps].u < 4 || p[Steps].u % 4) return "the shutter takes four steps or a multiple of it";
  if (c.nodes.front()->inputs[Surfaces].size() != view->view3d.surfaces.size()) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Sizes sizes(const SizeContext& c, bool under) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  const Address n = Address(tiles(width)) * tiles(height), lists = n * kViews * kLists;
  const auto room = target(c.width, c.height, margin);
  s.slots.assign(under ? kUnderSlots : kSlots, 0);
  s.extents.assign(s.slots.size(), {0, 0});
  const bool one = one_light(c.frame);
  for (U v = 0; v < kViews; ++v) {
    s.slots[slot(v, Uniforms)] = sizeof(StepUniforms);
    s.slots[slot(v, Records)] = std::max<Address>(1, f.producers.view->view3d.record_count) * sizeof(DrawRecord);
    s.slots[slot(v, Motions)] = std::max<Address>(1, f.description->scene3->draws.size()) * sizeof(DrawMotion);
    for (ViewSlot t : {Ow, S, Light, Motion, Near}) s.extents[slot(v, t)] = {room.width, room.height};
    if (one) s.extents[slot(v, Ow)] = s.extents[slot(v, S)] = {1, 1};
    else s.extents[slot(v, Light)] = {1, 1};
  }
  s.extents[Color] = s.extents[Depth] = {room.width, room.height};
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = (kViews + 1) * kRef;
  if (under) {
    s.slots[Opened] = 32 + n * 4;
    s.slots[Hidden] = 16 + Address(c.width) * c.height * 4;
    for (U t : {UnderOw, UnderS, UnderLight, UnderMotion, UnderNear}) s.extents[t] = {room.width, room.height};
    if (one) s.extents[UnderOw] = s.extents[UnderS] = {1, 1};
    else s.extents[UnderLight] = {1, 1};
  }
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
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  for (U v = 0; v < kViews; ++v) {
    const Part p = part(v, steps);
    raster_step::upload(c.frame, p.step, target(f.width(), f.height(), margin), c.stream[slot(v, Uniforms)], c.stream[slot(v, Records)]);
    const auto& motions = f.producers.shutter->motions[v];
    if (!motions.empty()) std::memcpy(c.stream[slot(v, Motions)].data(), motions.data(), motions.size() * sizeof(DrawMotion));
  }
  regions::composite_step::upload(c, Tables);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  const U width = f.width() + 2 * margin, height = f.height() + 2 * margin;
  Params p{width, height, tiles(width), tiles(height), 5 * scale, tolerance(f.height()), kMost, 4, kViews, 0, fits, margin, 2 * scale, {}, {}};
  const auto& cameras = f.description->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(part(0, steps).step, cameras.size() - 1)];
  // prepare.cpp's projection.
  if (eye.projection == schema::Projection::Perspective) p.nearness[0] = 1, p.nearness[1] = eye.near / (eye.far - eye.near), p.nearness[3] = 1;
  else p.nearness[1] = 1, p.nearness[2] = eye.near - eye.far, p.nearness[3] = eye.far;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c, bool under) {
  const auto pass = pass_of(c.template_index, under);
  const U steps = c.nodes.front()->params[Steps].u, margin = regions::FrameContext::from(c.frame).producers.shutter->margin;
  const U width = c.width + 2 * margin, height = c.height + 2 * margin;
  const bool one = one_light(c.frame);
  switch (pass) {
    case Raster1: return raster_step::record(c, c.pipelines[DrawView], part(1, steps).step, target(c.width, c.height, margin));
    case Raster0: return raster_step::record(c, c.pipelines[DrawView], part(0, steps).step, target(c.width, c.height, margin));
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, 16 * kKinds, 0); return;
    case ClearOpened: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearHidden: c.list.fill(c.pass, 0, 16, 0); return;
    default: break;
  }
  // Uses are found by what they name.
  const auto use = [&](SlotRef s) {
    const auto it = std::ranges::find(c.tmpl.uses, s, &UseTemplate::slot);
    return it == c.tmpl.uses.end() || c.uses[std::size_t(it - c.tmpl.uses.begin())].empty() ? ~0u : c.uses[std::size_t(it - c.tmpl.uses.begin())][0];
  };
  if (pass == RasterUnder)
    return raster_step::record_under(c, c.pipelines[DrawUnder], part(0, steps).step, target(c.width, c.height, margin),
                                     {c.pipelines[DrawOpen], use(SlotRef::own(slot(0, Near))), use(SlotRef::own(Opened))});
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { const U u = use(s); return u == ~0u ? 0 : e->address(u); };
  const auto handle = [&](U s) { return e->handle(use(SlotRef::own(s))); };
  if (pass == Motion0 || pass == Motion1) {
    const U v = pass == Motion1;
    const Address own = address(SlotRef::own(Own)) + Address(v) * 2 * tiles(width) * tiles(height) * kList;
    const MotionPush p{address(SlotRef::own(slot(v, Motions))), width, height, part(v, steps).scale, tolerance(c.height), own, handle(Color),
                       handle(Depth), handle(slot(v, Ow)), handle(slot(v, S)), handle(slot(v, Light)), handle(slot(v, Motion)), handle(slot(v, Near))};
    e->dispatch(c.pipelines[one ? CsMotionOne : CsMotion], &p, sizeof p, tiles(width), tiles(height));
    e->end();
    return;
  }
  if (pass == MotionUnder) {
    const MotionPush p{address(SlotRef::own(slot(0, Motions))), width, height, part(0, steps).scale, tolerance(c.height), address(SlotRef::own(Opened)) + 32,
                       handle(Color), handle(Depth), handle(UnderOw), handle(UnderS), handle(UnderLight), handle(UnderMotion), handle(UnderNear)};
    e->dispatchIndirect(c.pipelines[one ? CsUnderOne : CsUnder], &p, sizeof p, use(SlotRef::own(Opened)), 16);
    e->end();
    return;
  }
  if (pass == ViewUnder) {
    const Part q = part(0, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + kViews * kRef;
    p.ow = handle(UnderOw), p.s = handle(UnderS), p.light = handle(UnderLight), p.motion = handle(UnderMotion), p.near = handle(UnderNear);
    p.at = q.at, p.from = q.begin, p.until = q.end;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    e->end();
    return;
  }
  if (pass == Views) {
    for (U v = 0; v < kViews; ++v) {
      const Part q = part(v, steps);
      RefPush p;
      p.to = address(SlotRef::own(Refs)) + v * kRef;
      p.ow = handle(slot(v, Ow)), p.s = handle(slot(v, S)), p.light = handle(slot(v, Light)), p.motion = handle(slot(v, Motion)), p.near = handle(slot(v, Near));
      p.raster = handle(Color);
      p.at = q.at, p.from = q.begin, p.until = q.end;
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = regions::FrameContext::from(c.frame).view() << 8 | 1 | (under ? kUnder : 0);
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
    case ShadeHidden:
      p.overlay = address(SlotRef::input(Overlay, 0, regions::OverlayPixels));
      p.over = address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
      p.picture = e->handle(use(SlotRef::output()));
      if (under) p.counts = address(SlotRef::own(Hidden));
      if (pass == ShadeHidden) {
        e->dispatchIndirect(c.pipelines[CsHidden + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(Hidden)), 0);
        break;
      }
      if (under) p.given = address(SlotRef::own(Opened));
      for (U k = 0; k < kShades; ++k) e->dispatchIndirect(c.pipelines[CsStill + k + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(Queue)), 16 * k);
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
  const U margin = most_margin(height);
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

ShutterData::ShutterData(std::shared_ptr<const FrameData> data) : view(std::move(data)) {
  const auto& f = *view;
  const auto& v = f.view3d;
  double longest = 0;
  bool unknown = false;
  for (U k = 0; k < kViews; ++k) {
    const Part p = part(k, v.steps3d);
    motions[k] = prepare_motion(*f.source, f.width, f.height, p.step, p.from, p.to);
    for (U draw : v.opaque) {
      const auto& m = motions[k][draw];
      if (std::ranges::all_of(std::as_bytes(std::span(&m, 1)), [](std::byte b) { return b == std::byte{}; })) continue;
      if (!f.mesh(draw).entry) unknown = true;
      else longest = std::max(longest, longest_motion(f.mesh(draw).bounds, v.records[std::size_t(p.step) * v.record_count + draw].mvp, m, p.scale, f.width, f.height));
    }
  }
  // A view stands for as long before its instant as after it. Two px more, for the reads between pixels.
  margin = std::min(most_margin(f.height), tiles(U(std::min(longest / 2 + 2, 65535.))) * kTile);
  if (unknown) margin = std::max(margin, usual_margin(f.height));
  // The same motions where the frame begins `margin` px in: with x = x' - margin, and all of it moved by as much.
  for (auto& view_motions : motions)
    for (auto& m : view_motions)
      for (auto& e : m.end) {
        for (int row : {0, 1})
          for (int k = 0; k < 4; ++k) e[row][k] = float(double(e[row][k]) + double(margin) * e[2][k]);
        for (auto& row : e) row[3] = float(double(row[3]) - double(margin) * (double(row[0]) + row[1]));
      }
}

void register_shutter(Registry& r, U most, bool under) {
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
  const auto raster = shaders::view_coded(), motion = shaders::view_motion(), lookup = regions::shaders::shutter(), lookup_one = regions::shaders::shutter_one();
  const auto below = shaders::view_under(), open = shaders::view_open();
  i.exec.modules = {raster, motion, below, open, lookup, lookup_one};
  auto draw = raster_step::pipeline("shutter.view");
  draw.module = raster;
  i.exec.pipelines = {draw, gpu::ComputePipelineDesc{motion, "csMotion", "shutter.motion"},
                      gpu::ComputePipelineDesc{motion, "csMotionOne", "shutter.motion.one"}};
  auto again = raster_step::under_pipeline("shutter.under"), opened = raster_step::open_pipeline("shutter.open");
  again.module = below, opened.module = open;
  i.exec.pipelines.insert(i.exec.pipelines.end(), {again, opened, gpu::ComputePipelineDesc{motion, "csUnder", "shutter.under.motion"},
                                                  gpu::ComputePipelineDesc{motion, "csUnderOne", "shutter.under.motion.one"}});
  for (const char* entry : kKernels) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.") + entry});
  for (const char* entry : std::span(kKernels).last(CsOne))
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{lookup_one, entry, std::string("shutter.one.") + entry});
  i.exec.plan = [under](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, under); };
  i.exec.sizes = [under](const SizeContext& c) { return sizes(c, under); };
  i.exec.cpu = [most](const CpuContext& c) { upload(c, most); };
  i.exec.record = [under](RecordContext& c) { record(c, under); };
  i.exec.fits = fits;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {"shutter.lookup"}, &error));
}

}  // namespace palladion::render::view3d
