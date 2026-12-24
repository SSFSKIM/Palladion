#include "palladion/render/view3d/shutter.h"

#include <algorithm>
#include <array>
#include <bit>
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
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "glass_step.h"
#include "images_step.h"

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
  Address heads = 0, queues = 0, seen = 0;  // csMotionGlass'
  Address air = 0;
  float range = 0;
  U target = 0;
  Address color, depth, ow, s, motion, near, shapes = 0;
};
static_assert(sizeof(MotionPush) == shaders::push::view_motion::g::size && sizeof(MotionPush) <= gpu::kPushBytes);
struct GlassPush {
  Address draws;
  U width, height;
  float scale, tolerance;
  Address own, seen;
  float range;
  U pad;
  Address near, solid, motion, shapes = 0;
};
static_assert(sizeof(GlassPush) == shaders::push::view_motion::layer::size);
// shape.slang's.
struct ShapePush {
  Address clip, ends, now, from, to, indices;
  float scale, code;
  U cull, under;
  Address nearest = 0;
};
static_assert(sizeof(ShapePush) == shaders::push::view_shape::g::size);

// regions/shutter.slang's.
constexpr U kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kLists = 2 * 2;  // lists a tile and view: layer, near and far
constexpr Address kList = 8 + 4 * kMost, kRef = 112;
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, glass, fits, margin;
  float close, far;
  U pad[2];
};
struct Push {
  Address tables = 0, params = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address overlays = 0, varied = 0;
  Address picture = 0;
};
static_assert(sizeof(Push) == regions::shaders::push::shutter::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0;
  Address ow = 0, s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, display = 0, raster = 0, sharp_ow = 0, sharp_s = 0;
  float at = 0, from = 0, until = 0, range = 0;
  Address depth = 0, none = 0;  // the first of what csRefs stores
};
static_assert(sizeof(RefPush) == regions::shaders::push::shutter::ref::size);
struct OverlayPush { Address to = 0, pixels = 0, tiles = 0; };
static_assert(sizeof(OverlayPush) == regions::shaders::push::shutter::put::size);
constexpr U kOverlays = 8;  // the most that a shutter has
constexpr Address kOverlayRef = 16;

enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum Port : U { Surfaces, Overlay };
// Each view's own, twice; then one raster for both, and the lookup's.
enum ViewSlot : U { Uniforms, Records, Motions, Ow, S, Motion, Near, kViewSlots };
enum Slot : U { Color = kViews * kViewSlots, Depth, Tables, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue, kSlots,
                Opened = kSlots, Hidden, UnderOw, UnderS, UnderMotion, UnderNear, kUnderSlots };
constexpr U slot(U view, ViewSlot s) { return view * kViewSlots + s; }
// With transparent surfaces or cards, after all of those: each view's layer of them, twice; the first view's pixels that
// have them, as a frame of one step has them; the tiles that have some; the motion of what changes its shape; then
// glass_step's own slots. What a frame has nothing for is one pixel or tile large.
enum GlassSlot : U { Light, Display, GlassNear, GlassMotion, kGlassSlots };
constexpr U kShared = kViews * kGlassSlots;
enum GlassShared : U { SharpOw = kShared, SharpS, Layers, Seen, Shapes, ShapeDepth, kGlassFirst };
// With an overlay for each step, after all others: the pixels where they differ.
struct Glass {
  U base;
  U layer(U view, GlassSlot s) const { return base + view * kGlassSlots + s; }
  U shared(GlassShared s) const { return base + s; }
  glass_step::Own own(U view) const { return {base + kGlassFirst, slot(view, Uniforms), slot(view, Records), Color, Depth}; }
  U end() const { return base + kGlassFirst + glass_step::kSlots; }
};
Glass glass_of(bool under) { return {under ? U(kUnderSlots) : U(kSlots)}; }
enum Pass : U { Raster, ClearHeads, InitPools, ClearSeen, ClearGlass, ClearDisplay, BuildGlass, BlendFilms, ShapesOf, MotionOf, GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass, ReportGlass,
                Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort, ClearVaried, Shade, ShadeOver,
                // The layer under the nearest surfaces, over the samples that the still tiles have been copied from.
                RasterUnder, ShapesUnder, MotionUnder, ViewUnder, ShadeHidden, ClearOpened, ClearHidden };
struct Member {
  bool under = true, glass = false;
};
U varied_slot(const Member& m) { return m.glass ? glass_of(m.under).end() : glass_of(m.under).base; }
struct Placed {
  Pass pass;
  U view = 0;
};
// The passes in their order. The first view last: its samples stay in the raster for the pixels that are copied.
std::vector<Placed> order(const Member& m, bool overlays) {
  std::vector<Placed> out;
  for (U v : {1u, 0u}) {
    out.push_back({Raster, v});
    if (m.glass) {
      out.push_back({ClearHeads, v});
      if (v == 1) out.push_back({InitPools, v});
      for (Pass p : {ClearSeen, ClearGlass, ClearDisplay, BuildGlass, BlendFilms, ShapesOf}) out.push_back({p, v});
    }
    out.push_back({MotionOf, v});
    if (m.glass)
      for (Pass p : {GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass}) out.push_back({p, v});
  }
  if (m.glass) out.push_back({ReportGlass});
  for (Pass p : {Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, Sweep, Clear, Again, Distinct, Sort}) out.push_back({p});
  if (m.under) for (Pass p : {ClearOpened, ClearHidden}) out.push_back({p});  // what the picture's kernels count in
  if (overlays) out.push_back({ClearVaried});
  out.push_back({Shade});
  if (overlays) out.push_back({ShadeOver});  // while the raster has the first view's samples
  if (m.under)
    for (Pass p : {RasterUnder, ShapesUnder, MotionUnder, ViewUnder, ShadeHidden})
      if (p != ShapesUnder || m.glass) out.push_back({p});
  return out;
}

constexpr U kShades = 4;  // still, plain, general, and those with transparent surfaces
enum Pipeline : U { DrawView, CsMotion, CsMotionOne, DrawUnder, DrawOpen, CsUnder, CsUnderOne, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsKinds, CsStill,
                    CsHidden = CsStill + kShades, CsHiddenGlass, CsOver, CsOverGlass,
                    CsOne = kShades + 4 /* from a picture's kernel to the one for one light */,
                    // The glass member's alone.
                    CsMotionGlass = CsStill + 2 * CsOne, CsMotionGlassOne, CsGlassMotion, DrawShape, GlassStep };
// The last pipeline of either member.
U overlays_pipeline(bool glass) { return glass ? GlassStep + glass_step::kPipelines : U(CsMotionGlass); }
constexpr const char* kKernels[] = {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csStill", "csPlain", "csGeneral", "csGlass", "csHidden", "csHiddenGlass", "csOver", "csOverGlass"};

U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }
// The widest margin of a view, 256 px at 4K, in whole tiles, and what one has that a surface of unknown extent is in.
U most_margin(U height) { return tiles((128 * height + 1079) / 1080) * kTile; }
U usual_margin(U height) { return tiles((48 * height + 1079) / 1080) * kTile; }

float tolerance(U height) { return 4 * float(height) / 2160; }  // px between motions that count as one
// Whether a pixel's light fits one texture, the rest of it being background (shutter.slang's ONE_LIGHT).
constexpr U kUnder = 8;
bool one_light(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  const auto display = [](const auto& c) { return c.domain == schema::RadiometricDomain::DisplayReferred; };
  return std::ranges::none_of(s.runs, [](const auto& placed) { return placed.run->display; }) && std::ranges::none_of(s.cards, display) &&
         std::ranges::none_of(s.densities, display);
}
// Whether some transparent surface or card is display-referred.
bool display_glass(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  const auto display = [](const auto& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; };
  return std::ranges::any_of(s.cards, display) || std::ranges::any_of(s.runs, [&](const auto& placed) {
    return placed.run->display && std::ranges::any_of(placed.run->draws, [&](const scene::Draw3& d) { return d.translucent && display(d); });
  });
}
// The air: as a view has it, at one instant, behind its uniforms; and as the lookup asks it, over the whole shutter, behind
// its parameters. Where no pose and no camera changes, one instant says it all.
bool airy(const void* frame) { return !regions::FrameContext::from(frame).description->scene3->densities.empty(); }
AirPicture air_picture(U width, U height, U margin) { return {width + 2 * margin, height + 2 * margin, margin}; }
std::vector<U> air_steps(const void* frame, U steps) {
  const auto& d = *regions::FrameContext::from(frame).description;
  std::vector<U> all(air_moves(d) ? steps : 1);
  for (U k = 0; k < all.size(); ++k) all[k] = k;
  return all;
}
// Whether films are blended into what is opaque: all of that is radiance, as they are.
bool blends_films(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  return std::ranges::none_of(s.runs, [](const auto& placed) {
    return placed.run->display && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return !d.translucent && d.domain == schema::RadiometricDomain::DisplayReferred; });
  });
}
bool has_glass(const void* frame) {
  const auto& v = regions::FrameContext::from(frame).producers.view->view3d;
  return !v.translucent.empty() || !v.glyphs.empty();
}
// Whether a surface given as a formula has another shape at another step.
bool changes(const scene::Draw3& d) {
  if (d.kind != scene::Draw3::Kind::Kernel) return false;
  const auto& k = d.kernel;
  for (std::size_t i = k.leaf_count; i < k.params.size(); ++i)
    if (std::memcmp(&k.params[i], &k.params[i - k.leaf_count], sizeof k.params[i])) return true;
  return false;
}
std::uint64_t changing_shapes(const scene::Scene3& s) {
  std::uint64_t n = 0;
  for (const auto& placed : s.runs)
    if (placed.run->formula && placed.run->steps > 1) n += std::uint64_t(std::ranges::count_if(placed.run->draws, changes));
  return n;
}
// draw_code.slang's: a normal half, as a float.
float draw_code(U draw) { return std::ldexp(1.f + float(draw % 1024) / 1024, int(draw / 1024) - 14); }
constexpr float kChanges = 1e30f;  // DrawMotion's mark (motion.slang)
constexpr U kDisplayGlass = 16, kSharpOne = 32;  // shutter.slang's

// The views' textures have one of two sizes, whatever the frame's margin is, so that a shot whose motion changes keeps
// taking the ones it has.
raster_step::Target target(U width, U height, U margin) {
  const U room = margin <= usual_margin(height) ? usual_margin(height) : most_margin(height);
  return {width + 2 * room, height + 2 * room, margin};
}

// A view's half of the shutter. Step s stands at (s + 1/2) / steps, so with a multiple of four of them none is in the
// middle of a half: the first view takes the one after it and the second the one before, as far from the shutter's middle.
// The half's first and last steps are half a step inside its ends: what moves goes on to them as it went between the two.
struct Part {
  U step, from, to;
  float scale, at, begin, end;
  // The longer of its ways from its instant to its half's ends, of the whole half.
  float reach() const { return std::max(at - begin, end - at) / (end - begin); }
};
Part part(U view, U steps) {
  const U half = steps / 2, step = view ? steps - 1 - half / 2 : half / 2;
  return {step, view * half, view * half + half - 1, float(half) / float(half - 1),
          (float(step) + .5f) / float(steps), float(view) / 2, float(view + 1) / 2};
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
// draw_code.slang's, of a step's camera. Of a range that begins at the eye, as fine as one 10,000 times as long as it is
// far away.
float depth_range(const void* frame, U step) {
  const auto& cameras = regions::FrameContext::from(frame).description->view->steps;
  const auto& c = cameras[std::min<std::size_t>(step, cameras.size() - 1)];
  if (c.projection == schema::Projection::Perspective) return 0;
  return c.near > 0 ? std::clamp((c.far - c.near) / c.near, 1.f, 1e4f) : 1e4f;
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

std::string name_of(Pass p, U view) {
  const auto of = [&](const char* name) { return "shutter." + std::string(name) + std::to_string(view); };
  switch (p) {
    case Raster: return of("view");
    case ClearHeads: return of("glass.clear.heads");
    case InitPools: return "shutter.glass.pools";
    case ClearSeen: return of("glass.clear.tiles");
    case ClearGlass: return of("glass.clear");
    case ClearDisplay: return of("glass.clear.display");
    case BuildGlass: return of("glass.build");
    case BlendFilms: return of("films");
    case ShapesOf: return of("shapes");
    case ShapesOfGlass: return of("glass.shapes");
    case MotionOf: return of("motion");
    case GlassArguments: return of("glass.arguments");
    case GlassLayers: return of("glass.layer");
    case GlassResolve: return of("glass.lists");
    case MotionOfGlass: return of("glass.motion");
    case ReportGlass: return "shutter.glass.report";
    case Views: return "shutter.views";
    case ClearCounts: return "shutter.clear.counts";
    case ClearOver: return "shutter.clear.over";
    case ClearKinds: return "shutter.clear.kinds";
    case ClearQueue: return "shutter.clear.queue";
    case Sweep: return "shutter.sweep";
    case Clear: return "shutter.clear.full";
    case Again: return "shutter.again";
    case Distinct: return "shutter.lists";
    case Sort: return "shutter.kinds";
    case ClearVaried: return "shutter.clear.varied";
    case Shade: return "shutter.picture";
    case ShadeOver: return "shutter.overlays";
    case RasterUnder: return "shutter.view0.under";
    case ShapesUnder: return "shutter.shapes0.under";
    case MotionUnder: return "shutter.motion0.under";
    case ViewUnder: return "shutter.views.under";
    case ShadeHidden: return "shutter.hidden";
    case ClearOpened: return "shutter.clear.opened";
    case ClearHidden: return "shutter.clear.hidden";
  }
  return "";
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using Uses = std::vector<UseTemplate>;
  const bool under = member.under, glassy = member.glass;
  const Glass glass = glass_of(under);
  Fragment f;
  f.cpu = true;
  const auto raster = raster_step::slots();
  const auto texture = [](const char* role, gpu::Format format, U more = 0) {
    return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage | more};
  };
  for (U v = 0; v < kViews; ++v)
    f.slots.insert(f.slots.end(), {raster[0], raster[1], {"motions", Bytes, Stream}, texture("ow", gpu::Format::RGBA16Float),
                                   texture("s", gpu::Format::RGBA16Float), texture("motion", gpu::Format::RG16Float),
                                   texture("near", gpu::Format::RG16Float)});
  f.slots.push_back(raster[raster_step::kColor]);
  f.slots.push_back(raster[raster_step::kDepth]);
  f.slots.back().usage |= gpu::kTexSampled;
  f.slots.insert(f.slots.end(), {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"own"}, {"counts"},
                                 {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}});
  if (under)
    f.slots.insert(f.slots.end(), {{"opened"}, {"hidden"}, texture("under.ow", gpu::Format::RGBA16Float),
                                   texture("under.s", gpu::Format::RGBA16Float), texture("under.motion", gpu::Format::RG16Float),
                                   texture("under.near", gpu::Format::RG16Float)});
  if (glassy) {
    // Cleared as a pass's targets, which costs a GPU next to nothing; only the pixels that have some are written.
    constexpr U target = gpu::kTexColorTarget;
    for (U v = 0; v < kViews; ++v)
      f.slots.insert(f.slots.end(), {texture("glass", gpu::Format::RGBA16Float, target), texture("glass.display", gpu::Format::RGBA16Float, target),
                                     texture("glass.near", gpu::Format::RG16Float, target), texture("glass.motion", gpu::Format::RG16Float)});
    f.slots.insert(f.slots.end(), {texture("sharp.ow", gpu::Format::RGBA16Float), texture("sharp.s", gpu::Format::RGBA16Float), {"glass.layers"}, {"glass.tiles"},
                                   {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}});
    std::ranges::copy(glass_step::slots(), std::back_inserter(f.slots));
    f.capacities = glass_step::capacities();
    f.judged = {{"glass pools", {glass.own(0)(glass_step::Report)}}};
  }
  const auto& overlays = nodes.front().inputs[Overlay];
  const bool several = overlays.size() > 1;
  if (several) f.slots.push_back({"varied"});
  const auto overlay_uses = [&](PassTemplate& p) {
    for (U k = 0; k < overlays.size(); ++k) {
      p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels), Read, cs});
      if (overlays[k].form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles), Read, cs});
    }
  };
  const auto fixed = Cost::Fs::fs(8'000'000'000ull);
  const auto compute = [&](Uses uses, U dispatches, Address pixel_fs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  const auto fill = [&](U s) { return PassTemplate{"", gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}}; };
  const auto with = [&](Uses uses, bool views) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    for (U v = 0; views && v < kViews; ++v) {
      for (ViewSlot s : {Ow, S, Motion, Near}) uses.push_back(own(slot(v, s), Read, cs));
      if (glassy) for (GlassSlot s : {Light, Display, GlassNear, GlassMotion}) uses.push_back(own(glass.layer(v, s), Read, cs));
    }
    if (views && glassy) for (GlassShared s : {SharpOw, SharpS}) uses.push_back(own(glass.shared(s), Read, cs));
    return uses;
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute(with({own(Tables, Read, cs), own(Color, Read, cs), own(Depth, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                           {SlotRef::output(), to, cs}}, true), shades, 1'000'000);
    overlay_uses(p);
    return p;
  };
  const auto draw = [&](U v) {
    auto p = raster_step::pass(pc.device_class, nodes.front());
    const U to[] = {slot(v, Uniforms), slot(v, Records), Color, Depth};
    for (auto& use : p.uses)
      if (use.slot.space == SlotRef::Space::Own) use.slot.index = to[use.slot.index];
    return p;
  };
  // What a view's transparent layer is made of and written to; for the kernel that stores where that is, too.
  const auto glass_layer = [&](PassTemplate& p, U v, gpu::Access sharp) {
    for (U s : {glass.layer(v, Light), glass.layer(v, Display), glass.layer(v, GlassNear), slot(v, Ow), slot(v, S)}) p.uses.push_back(own(s, ReadWrite, cs));
    p.uses.push_back(own(slot(v, Near), Read, cs));
    if (v) return;
    for (GlassShared s : {SharpOw, SharpS}) p.uses.push_back(own(glass.shared(s), sharp, cs));
    if (!several) overlay_uses(p);
  };
  const Uses layer{own(UnderOw, Read, cs), own(UnderS, Read, cs), own(UnderMotion, Read, cs), own(UnderNear, Read, cs)};
  const U layers = glassy ? 2 : 1;
  const auto pass = [&](Pass which, U v) -> PassTemplate {
    const auto o = glass.own(v);
    switch (which) {
      case Raster: return draw(v);
      case ClearHeads: return glass_step::clear(o);
      case InitPools: return glass_step::initialize(o);
      case ClearSeen: return fill(glass.shared(Seen));
      case ClearGlass:
      case ClearDisplay: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {}, {}, {}};
        for (GlassSlot s : which == ClearGlass ? std::vector{Light, GlassNear} : std::vector{Display}) p.uses.push_back(own(glass.layer(v, s), Write, gpu::kStageColorTarget));
        p.cost = Cost{fixed, {}, {}};
        return p;
      }
      case BuildGlass: return glass_step::build(pc.device_class, nodes.front(), o);
      case BlendFilms: return glass_step::films(pc.device_class, nodes.front(), o);
      case MotionOf: {
        auto p = compute({own(slot(v, Motions), Read, cs), own(slot(v, Uniforms), Read, cs), own(Color, Read, cs), own(Depth, Read, cs), own(slot(v, Ow), Write, cs), own(slot(v, S), Write, cs),
                          own(slot(v, Motion), Write, cs), own(slot(v, Near), Write, cs), own(Own, v ? Write : ReadWrite, cs)}, 1, 200'000);
        if (glassy)
          for (U s : {o(glass_step::Heads), o(glass_step::Pools), glass.shared(Seen)}) p.uses.push_back(own(s, ReadWrite, cs));
        if (glassy) p.uses.push_back(own(glass.shared(Shapes), Read, cs));
        return p;
      }
      case GlassArguments: return glass_step::arguments(o);
      case GlassLayers: {
        auto p = compute({own(glass.shared(Layers), v ? Write : ReadWrite, cs), own(Color, Read, cs), own(Depth, Read, cs)}, 1, 0);
        glass_layer(p, v, Write);
        return p;
      }
      case GlassResolve: {
        auto p = glass_step::resolve(o);
        p.uses.push_back(own(glass.shared(Layers), Read, cs));
        if (std::ranges::find(p.uses, SlotRef::own(Depth), &UseTemplate::slot) == p.uses.end()) p.uses.push_back(own(Depth, Read, cs));
        glass_layer(p, v, ReadWrite);
        return p;
      }
      case MotionOfGlass:
        return compute({own(slot(v, Motions), Read, cs), own(Own, ReadWrite, cs), own(glass.shared(Seen), Read, indirect), own(glass.layer(v, GlassNear), Read, cs),
                        own(slot(v, Motion), Read, cs), own(glass.layer(v, GlassMotion), Write, cs), own(glass.shared(Shapes), Read, cs)}, 1, 100'000);
      case ShapesOf:
      case ShapesOfGlass:
      case ShapesUnder: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(glass.shared(Shapes), Write, gpu::kStageColorTarget), own(glass.shared(ShapeDepth), Write, gpu::kStageDepthTarget),
                        own(slot(v, Motions), Read, gpu::kStageVertex), own(slot(v, Records), Read, gpu::kStageVertex)}, {}, {}};
        const auto& surfaces = nodes.front().inputs[Surfaces];
        for (U e = 0; e < surfaces.size(); ++e)
          if (surfaces[e].first_same == e) p.uses.push_back({SlotRef::input(Surfaces, std::int32_t(e)), Read, gpu::kStageVertex});
        if (which == ShapesUnder) p.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
        p.cost = Cost{fixed, {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case ReportGlass: return glass_step::report(o);
      case Views: {
        auto p = compute(with({own(Refs, Write, cs), own(Color, Read, cs), own(Depth, Read, cs)}, true), kViews + (several ? U(overlays.size()) : 0), 0);
        std::erase_if(p.uses, [](const UseTemplate& u) { return u.slot == SlotRef::own(Values) || (u.slot == SlotRef::own(Refs) && u.access == Read); });
        if (several) overlay_uses(p);
        return p;
      }
      case ClearCounts: return fill(Counts);
      case ClearOver: return fill(Over);
      case ClearKinds: return fill(Kinds);
      case ClearQueue: return fill(Queue);
      case ClearOpened: return fill(Opened);
      case ClearHidden: return fill(Hidden);
      case ClearVaried: return fill(varied_slot(member));
      case Sweep:
        return compute(with({own(Own, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, Write, cs), own(Kinds, ReadWrite, cs)}, false),
                       kViews * layers, 10'000);
      case Clear:
      case Again:
        return compute(with({own(Own, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), own(Kinds, ReadWrite, cs)}, false),
                       kViews * layers, 10'000);
      case Distinct:
        return compute(with({own(Own, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), own(Lists, Write, cs)}, false), kViews * layers, 40'000);
      case Sort: return compute(with({own(Own, Read, cs), own(Lists, Read, cs), own(Kinds, ReadWrite, cs), own(Queue, ReadWrite, cs)}, false), 1, 10'000);
      case Shade: {
        auto p = picture(2 * (glassy ? kShades : kShades - 1), Write);  // those in the air too
        if (several) p.uses.push_back(own(varied_slot(member), ReadWrite, cs));
        if (!under) return p;
        std::ranges::find(p.uses, SlotRef::own(Kinds), &UseTemplate::slot)->access = ReadWrite;
        p.uses.push_back(own(Opened, ReadWrite, cs));
        p.uses.push_back(own(Hidden, ReadWrite, cs));
        return p;
      }
      case ShadeOver: {
        auto p = picture(1, ReadWrite);
        p.uses.push_back(own(varied_slot(member), Read, indirect));
        std::ranges::find(p.uses, SlotRef::own(Kinds), &UseTemplate::slot)->access = ReadWrite;
        p.uses.push_back(own(Opened, ReadWrite, cs));
        p.uses.push_back(own(Hidden, ReadWrite, cs));
        return p;
      }
      case RasterUnder: {
        auto p = draw(0);
        std::ranges::find(p.uses, SlotRef::own(Color), &UseTemplate::slot)->access = ReadWrite;
        p.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
        p.uses.push_back(own(Opened, Read, gpu::kStageVertex | gpu::kStageIndirect));
        return p;
      }
      case MotionUnder:
      {
        auto p = compute({own(slot(0, Motions), Read, cs), own(slot(0, Uniforms), Read, cs), own(Color, Read, cs), own(Depth, Read, cs), own(Opened, Read, indirect),
                          own(UnderOw, Write, cs), own(UnderS, Write, cs), own(UnderMotion, Write, cs), own(UnderNear, Write, cs)}, 1, 50'000);
        if (glassy) p.uses.push_back(own(glass.shared(Shapes), Read, cs));
        return p;
      }
      case ViewUnder: {
        auto p = compute({own(Refs, ReadWrite, cs)}, 1, 0);
        p.uses.insert(p.uses.end(), layer.begin(), layer.end());
        return p;
      }
      case ShadeHidden: {
        auto p = picture(1, ReadWrite);
        p.uses.insert(p.uses.end(), layer.begin(), layer.end());
        p.uses.push_back(own(Hidden, Read, indirect));
        return p;
      }
    }
    throw std::logic_error("shutter: no such pass");
  };
  for (const auto& [which, v] : order(member, several)) {
    auto p = pass(which, v);
    p.name = name_of(which, v);
    f.passes.push_back(std::move(p));
  }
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
  if (const std::size_t n = c.nodes.front()->inputs[Overlay].size(); n > 1 && (n != p[Steps].u || n > kOverlays))
    return "the shutter takes one overlay, or one for each of its steps, eight at the most";
  if (c.nodes.front()->inputs[Surfaces].size() != view->view3d.surface_groups) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  const bool under = member.under;
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const auto& f = regions::FrameContext::from(c.frame);
  const U margin = f.producers.shutter->margin, width = c.width + 2 * margin, height = c.height + 2 * margin;
  const Address n = Address(tiles(width)) * tiles(height), lists = n * kViews * kLists;
  const auto room = target(c.width, c.height, margin);
  const Glass glass = glass_of(under);
  s.slots.assign(member.glass ? glass.end() : glass.base, 0);
  s.extents.assign(s.slots.size(), {0, 0});
  const bool one = one_light(c.frame), several = c.nodes.front()->inputs[Overlay].size() > 1;
  if (several) {
    if (!under) return s.error = "the shutter without its hidden layer takes one overlay", s;
    s.slots.push_back(16 + Address(c.width) * c.height * 4);
    s.extents.push_back({0, 0});
  }
  for (U v = 0; v < kViews; ++v) {
    s.slots[slot(v, Uniforms)] = sizeof(StepUniforms) + air_bytes(*f.description, air_picture(c.width, c.height, margin));
    s.slots[slot(v, Records)] = std::max<Address>(1, f.producers.view->view3d.record_count) * sizeof(DrawRecord);
    s.slots[slot(v, Motions)] = std::max<Address>(1, f.producers.shutter->motions[v].size()) * sizeof(DrawMotion) +
                                f.producers.shutter->ends[v].size() * sizeof(DrawEnds);
    for (ViewSlot t : {Ow, S, Motion, Near}) s.extents[slot(v, t)] = {room.width, room.height};
    if (one) s.extents[slot(v, S)] = {1, 1};
  }
  s.extents[Color] = s.extents[Depth] = {room.width, room.height};
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params) + (airy(c.frame) ? air_bytes(*f.description, air_picture(c.width, c.height, margin), U(air_steps(c.frame, c.nodes.front()->params[Steps].u).size()), true) : 0);
  s.slots[Refs] = (kViews + 1) * kRef + kOverlays * kOverlayRef;
  if (under) {
    s.slots[Opened] = 32 + n * 4;
    s.slots[Hidden] = 16 + Address(c.width) * c.height * 4;
    for (U t : {UnderOw, UnderS, UnderMotion, UnderNear}) s.extents[t] = {room.width, room.height};
    if (one) s.extents[UnderS] = {1, 1};
  }
  s.slots[Own] = n * kViews * 2 * kList;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16;
  s.slots[Given] = lists * kGiven * 4;
  s.slots[Lists] = lists * kList;
  s.slots[Kinds] = n * 4;
  s.slots[Queue] = (airy(c.frame) ? 2 : 1) * (4 + n) * kKinds * 4;
  if (member.glass) {
    const bool display = display_glass(c.frame), any = has_glass(c.frame);
    using Extent = std::array<U, 2>;
    const Extent whole = {room.width, room.height}, none = {1, 1};
    for (U v = 0; v < kViews; ++v) {
      for (GlassSlot t : {Light, GlassNear, GlassMotion}) s.extents[glass.layer(v, t)] = any ? whole : none;
      s.extents[glass.layer(v, Display)] = any && display ? whole : none;
    }
    const Extent sharp = several ? Extent{2 * room.width, 2 * room.height} : whole;  // each of a pixel's samples
    s.extents[glass.shared(SharpOw)] = any ? sharp : none;
    s.extents[glass.shared(SharpS)] = any && !one ? sharp : none;
    const auto& changing = f.producers.shutter->changing;
    s.extents[glass.shared(Shapes)] = s.extents[glass.shared(ShapeDepth)] = changing.empty() ? none : whole;
    s.slots[glass.shared(Layers)] = kViews * kRef;
    s.slots[glass.shared(Seen)] = 16 + n * 4;
    if (!glass_step::sizes(c, any ? room.width : 1, any ? room.height : 1, kViews, glass.own(0), s)) return s;
    Address corners = 0;
    for (U draw : changing) corners += f.producers.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  std::ranges::copy(raster_step::counts(c.frame, width, height), std::back_inserter(s.counts));
  return s;
}

void upload(const CpuContext& c, U fits, const Member& member) {
  if (member.glass) glass_step::upload(c, kViews, glass_of(member.under).own(0));
  const auto& f = regions::FrameContext::from(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  for (U v = 0; v < kViews; ++v) {
    const Part p = part(v, steps);
    raster_step::upload(c.frame, p.step, target(f.width(), f.height(), margin), c.stream[slot(v, Uniforms)], c.stream[slot(v, Records)]);
    // Both by one light: a tile that holds still is the first view's alone, and beside one that moves and takes from both
    // it would stand out where a lamp dims. It is the step's after the shutter's middle, half a step late.
    raster_step::light_at(c.frame, steps / 2, c.stream[slot(v, Uniforms)]);
    put_air(*f.description, air_picture(f.width(), f.height(), margin), {&p.step, 1}, f.producers.view->view3d.air_records, c.stream[slot(v, Uniforms)].subspan(sizeof(StepUniforms)));
    const auto& motions = f.producers.shutter->motions[v];
    if (!motions.empty()) std::memcpy(c.stream[slot(v, Motions)].data(), motions.data(), motions.size() * sizeof(DrawMotion));
    const auto& ends = f.producers.shutter->ends[v];
    if (!ends.empty()) std::memcpy(c.stream[slot(v, Motions)].data() + motions.size() * sizeof(DrawMotion), ends.data(), ends.size() * sizeof(DrawEnds));
  }
  regions::composite_step::upload(c, Tables);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  const U width = f.width() + 2 * margin, height = f.height() + 2 * margin;
  Params p{width, height, tiles(width), tiles(height), 5 * scale, tolerance(f.height()), kMost, 4, kViews, member.glass && has_glass(c.frame), fits, margin, 2 * scale, 0, {}};
  const auto& cameras = f.description->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(part(0, steps).step, cameras.size() - 1)];
  if (eye.projection == schema::Projection::Perspective) p.far = eye.near / (eye.far - eye.near);  // prepare.cpp's projection
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (airy(c.frame)) put_air(*f.description, air_picture(f.width(), f.height(), margin), air_steps(c.frame, steps), 0, c.stream[Values].subspan(sizeof p), margin);
}

// The draws that change their shape, the opaque ones or the transparent ones, each sample with its motion.
void record_shapes(RecordContext& c, U view, U steps, const raster_step::Target& room, bool translucent, bool under = false) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& s = *f.producers.shutter;
  const auto& data = *f.producers.view;
  const gpu::Attachment targets[] = {{.use = 0}, {.use = 1, .store = false}};
  const bool any = std::ranges::any_of(s.changing, [&](U draw) { return f.description->scene3->draw(draw).translucent == translucent; });
  auto* e = c.list.render(c.pass, targets, s.changing.empty() ? gpu::RenderArea{} : gpu::RenderArea{0, 0, c.width + 2 * room.margin, c.height + 2 * room.margin});
  if (!e) return;
  const auto& list = c.nodes.front()->inputs.at(Surfaces);
  const Part p = part(view, steps);
  const Address nearest = under ? e->handle(c.uses.back()[0]) : 0;
  for (std::size_t i = 0; any && i < s.changing.size(); ++i) {
    const U draw = s.changing[i];
    if (f.description->scene3->draw(draw).translucent != translucent) continue;
    const auto* surface = data.view3d.surface(draw);
    std::size_t same = 0;
    while (list[same].node != list[surface->group].node) ++same;
    const auto it = std::ranges::find(c.tmpl.uses, SlotRef::input(Surfaces, std::int32_t(same)), &UseTemplate::slot);
    const Address streams = e->address(c.uses[std::size_t(it - c.tmpl.uses.begin())][0]);
    const ShapePush push{e->address(c.uses[3][0]) + draw * sizeof(DrawRecord), e->address(c.uses[2][0]) + s.motions[view].size() * sizeof(DrawMotion) + i * sizeof(DrawEnds),
                         streams + surface->vertices(p.step), streams + surface->vertices(p.from), streams + surface->vertices(p.to),
                         streams + surface->triangles(p.step), p.scale, draw_code(draw),
                         data.view3d.double_sided[draw] ? 0u : 1u + data.view3d.mirrored(p.step, draw), under, nearest};
    e->draw(c.pipelines[DrawShape], &push, sizeof push, surface->indices());
  }
  e->end();
}

void record(RecordContext& c, const Member& member, std::span<const Placed> order) {
  const auto [pass, view] = order[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const bool under = member.under;
  const Glass glass = glass_of(under);
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  const U width = c.width + 2 * margin, height = c.height + 2 * margin;
  const auto room = target(c.width, c.height, margin);
  const U overlays = U(c.nodes.front()->inputs[Overlay].size());
  const bool one = one_light(c.frame), glassy = member.glass && has_glass(c.frame);
  // Those that know what the air holds follow a member's own (images_step::with_air).
  const U air = airy(c.frame) ? U(c.pipelines.size() / 4) : 0;
  const auto all = c.pipelines;
  c.pipelines = c.pipelines.subspan(air);
  const auto glass_pipelines = [&] { return c.pipelines.subspan(GlassStep); };
  switch (pass) {
    case Raster: return raster_step::record(c, images_step::of_draws(all, DrawView, overlays_pipeline(member.glass) + 1), part(view, steps).step, room);
    case ClearHeads: return glass_step::record_clear(c);
    case InitPools: return glass_step::record_initialize(c);
    case ReportGlass: return glass_step::record_report(c);
    case ClearSeen: c.list.fill(c.pass, 0, 16, 0); return;
    case ShapesOf:
    case ShapesOfGlass: return record_shapes(c, view, steps, room, pass == ShapesOfGlass);
    case ShapesUnder: return record_shapes(c, 0, steps, room, false, true);
    case BuildGlass:
      if (!glassy) {
        const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
        if (auto* e = c.list.render(c.pass, {&extent, 1}, {})) e->end();
        return;
      }
      return glass_step::record_build(c, images_step::of_draws(all, air + GlassStep), c.pipelines[GlassStep + 1], view, part(view, steps).step, room, blends_films(c.frame));
    case BlendFilms:
      return glass_step::record_films(c, images_step::of_draws(all, air + GlassStep + glass_step::kPipelines - 1), view, part(view, steps).step, room, blends_films(c.frame));
    case GlassArguments: return glass_step::record_arguments(c, glass_pipelines(), view);
    case ClearGlass:
    case ClearDisplay: {  // by itself: where no such light is, its texture is of one pixel
      const gpu::Attachment targets[] = {{.use = 0}, {.use = 1}};
      if (auto* e = c.list.render(c.pass, std::span(targets).first(c.uses.size()), {})) e->end();
      return;
    }
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue:
      c.list.fill(c.pass, 0, (airy(c.frame) ? 2 : 1) * 16 * kKinds, 0);
      return;
    case ClearOpened: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearHidden:
    case ClearVaried: c.list.fill(c.pass, 0, 16, 0); return;
    default: break;
  }
  // Uses are found by what they name.
  const auto use = [&](SlotRef s) {
    const auto it = std::ranges::find(c.tmpl.uses, s, &UseTemplate::slot);
    return it == c.tmpl.uses.end() || c.uses[std::size_t(it - c.tmpl.uses.begin())].empty() ? ~0u : c.uses[std::size_t(it - c.tmpl.uses.begin())][0];
  };
  if (pass == RasterUnder)
    return raster_step::record_under(c, images_step::of_draws(all, DrawUnder, overlays_pipeline(member.glass) + 2), part(0, steps).step, room,
                                     {c.pipelines[DrawOpen], use(SlotRef::own(slot(0, Near))), use(SlotRef::own(Opened))});
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { const U u = use(s); return u == ~0u ? 0 : e->address(u); };
  const auto handle = [&](U s) { return e->handle(use(SlotRef::own(s))); };
  const float range = depth_range(c.frame, part(view, steps).step);
  const Address own_lists = Address(view) * 2 * tiles(width) * tiles(height) * kList;
  if (pass == MotionOf) {
    const auto o = glass.own(view);
    MotionPush p{.draws = address(SlotRef::own(slot(view, Motions))), .width = width, .height = height, .scale = part(view, steps).scale,
                 .tolerance = tolerance(c.height), .own = address(SlotRef::own(Own)) + own_lists, .range = range, .color = handle(Color), .depth = handle(Depth),
                 .ow = handle(slot(view, Ow)), .s = one ? 0 : handle(slot(view, S)), .motion = handle(slot(view, Motion)), .near = handle(slot(view, Near))};
    p.air = address(SlotRef::own(slot(view, Uniforms))) + sizeof(StepUniforms);
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    if (glassy) {
      p.heads = address(SlotRef::own(o(glass_step::Heads)));
      p.queues = address(SlotRef::own(o(glass_step::Pools))) + view * glass_step::kHeader + glass_step::kQueues;
      p.seen = address(SlotRef::own(glass.shared(Seen)));
      p.target = room.width | room.height << 16;
      glass_step::declare_queues(*e, use(SlotRef::own(o(glass_step::Pools))), view, c.sizes);
    }
    e->dispatch(c.pipelines[glassy ? (one ? CsMotionGlassOne : CsMotionGlass) : one ? CsMotionOne : CsMotion], &p, sizeof p, tiles(width), tiles(height));
    e->end();
    return;
  }
  if (pass == GlassLayers) {
    if (glassy) {
      // glass_pixel.slang's GlassLayer.
      const U flags = margin | (display_glass(c.frame) ? glass_step::kDisplay : 0) | (one ? glass_step::kOne : 0) |
                      (view ? 0 : glass_step::kSharp | (overlays > 1 ? glass_step::kEach : 0));
      RefPush p{address(SlotRef::own(glass.shared(Layers))) + view * kRef, 0, handle(Depth), handle(Color), handle(slot(view, Near)), handle(slot(view, Ow)), handle(slot(view, S)),
                handle(glass.layer(view, Light)), handle(glass.layer(view, Display)), handle(glass.layer(view, GlassNear)), 0, 0,
                std::bit_cast<float>(c.height << 16 | c.width), std::bit_cast<float>(flags), range};
      if (!view) {
        p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
        if (overlays < 2) p.depth = address(SlotRef::input(Overlay, 0, regions::OverlayPixels)), p.ow = address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
      }
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  if (pass == GlassResolve) {
    glass_step::record_resolve(c, *e, glass_pipelines(), view, room.width, room.height, address(SlotRef::own(glass.shared(Layers))) + view * kRef);
    e->end();
    return;
  }
  if (pass == MotionOfGlass) {
    const GlassPush p{address(SlotRef::own(slot(view, Motions))), width, height, part(view, steps).scale, tolerance(c.height), address(SlotRef::own(Own)) + own_lists,
                      address(SlotRef::own(glass.shared(Seen))), range, 0, handle(glass.layer(view, GlassNear)), handle(slot(view, Motion)), handle(glass.layer(view, GlassMotion)), handle(glass.shared(Shapes))};
    e->dispatchIndirect(c.pipelines[CsGlassMotion], &p, sizeof p, use(SlotRef::own(glass.shared(Seen))), 0);
    e->end();
    return;
  }
  if (pass == MotionUnder) {
    MotionPush p{.draws = address(SlotRef::own(slot(0, Motions))), .width = width, .height = height, .scale = part(0, steps).scale,
                 .tolerance = tolerance(c.height), .own = address(SlotRef::own(Opened)) + 32, .range = range, .color = handle(Color), .depth = handle(Depth),
                 .ow = handle(UnderOw), .s = one ? 0 : handle(UnderS), .motion = handle(UnderMotion), .near = handle(UnderNear)};
    p.air = address(SlotRef::own(slot(0, Uniforms))) + sizeof(StepUniforms);
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    e->dispatchIndirect(c.pipelines[one ? CsUnderOne : CsUnder], &p, sizeof p, use(SlotRef::own(Opened)), 16);
    e->end();
    return;
  }
  if (pass == ViewUnder) {
    const Part q = part(0, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + kViews * kRef;
    p.ow = handle(UnderOw), p.s = handle(UnderS), p.motion = handle(UnderMotion), p.near = handle(UnderNear);
    p.at = q.at, p.from = q.begin, p.until = q.end, p.range = range;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    e->end();
    return;
  }
  if (pass == Views) {
    for (U v = 0; v < kViews; ++v) {
      const Part q = part(v, steps);
      RefPush p;
      p.to = address(SlotRef::own(Refs)) + v * kRef;
      p.ow = handle(slot(v, Ow)), p.s = handle(slot(v, S)), p.motion = handle(slot(v, Motion)), p.near = handle(slot(v, Near));
      p.raster = handle(Color), p.depth = handle(Depth);
      if (member.glass) {
        p.glass = handle(glass.layer(v, Light)), p.display = handle(glass.layer(v, Display));
        p.glass_near = handle(glass.layer(v, GlassNear)), p.glass_motion = handle(glass.layer(v, GlassMotion));
        p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
      }
      p.at = q.at, p.from = q.begin, p.until = q.end, p.range = depth_range(c.frame, q.step);
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    for (U k = 0; overlays > 1 && k < overlays; ++k) {
      const OverlayPush p{address(SlotRef::own(Refs)) + (kViews + 1) * kRef + k * kOverlayRef,
                          address(SlotRef::input(Overlay, std::int32_t(k), regions::OverlayPixels)), address(SlotRef::input(Overlay, std::int32_t(k), regions::OverlayTiles))};
      e->dispatch(c.pipelines[overlays_pipeline(member.glass)], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  Push p;
  p.flags = f.view() << 8 | 1 | (under ? kUnder : 0) | overlays << 16;
  if (glassy) {
    const bool display = display_glass(c.frame);
    p.flags |= (display ? kDisplayGlass : 0) | (one ? kSharpOne : 0);
  }
  for (const auto& [s, to] : {std::pair{Tables, &p.tables}, {Values, &p.params}, {Refs, &p.views}, {Own, &p.own}, {Counts, &p.counts}, {Over, &p.over},
                              {Given, &p.given}, {Lists, &p.lists}, {Kinds, &p.kinds}, {Queue, &p.queue}})
    *to = address(SlotRef::own(s));
  const U n = tiles(width) * tiles(height);
  const auto each = [&](auto&& go) {
    for (U k = 0; k < kViews * 2; ++k)
      if (glassy || k % 2 == 0) p.which = k, go();
  };
  switch (pass) {
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, use(SlotRef::own(Over)), 0); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, use(SlotRef::own(Over)), 0); }); break;
    case Distinct: each([&] { e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Sort: e->dispatch(c.pipelines[CsKinds], &p, sizeof p, (n + 63) / 64); break;
    case Shade:
    case ShadeOver:
    case ShadeHidden:
      if (overlays > 1) {
        p.overlays = address(SlotRef::own(Refs)) + (kViews + 1) * kRef;
        if (pass != ShadeHidden) p.varied = address(SlotRef::own(varied_slot(member)));
      } else {
        p.overlay = address(SlotRef::input(Overlay, 0, regions::OverlayPixels));
        p.over = address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
      }
      p.picture = e->handle(use(SlotRef::output()));
      if (under) p.counts = address(SlotRef::own(Hidden));
      if (pass == ShadeHidden) {
        e->dispatchIndirect(c.pipelines[(glassy ? CsHiddenGlass : CsHidden) + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(Hidden)), 0);
        break;
      }
      if (under) p.given = address(SlotRef::own(Opened));
      if (pass == ShadeOver) {
        e->dispatchIndirect(c.pipelines[(glassy ? CsOverGlass : CsOver) + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(varied_slot(member))), 0);
        break;
      }
      // With air, twice as many arguments stand before the tiles, and the tiles that ask the air after the others.
      if (air) p.queue += 16 * kKinds;
      for (const bool asks : {false, true}) {
        if (asks && !air) break;
        if (asks) p.queue += Address(4) * kKinds * n;
        for (U k = 0; k < (glassy ? kShades : kShades - 1); ++k)
          e->dispatchIndirect(all[(asks ? air : 0) + CsStill + k + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(Queue)), 16 * (k + (asks ? kKinds : 0)));
      }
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
  if (!d.scene3 || !d.view || !width || !height || d.scene3->draw_count + d.scene3->cards.size() > kCodedDraws) return false;
  const U margin = most_margin(height);
  // Each sample of a pixel with glass has a texel of its own under overlays that differ.
  if (d.overlay.size() > 1 && 2 * (std::max(width, height) + 2 * margin) > 16384) return false;
  // Every pixel may be listed then, 256 to a group of one dispatch.
  if (d.overlay.size() > 1 && Address(width) * height > Address(65535) * 256) return false;
  if (width > 32768 || height > 32768 || Address(tiles(width + 2 * margin)) * tiles(height + 2 * margin) > 65535) return false;
  return true;
}

ShutterData::ShutterData(std::shared_ptr<const FrameData> data) : view(std::move(data)) {
  const auto& f = *view;
  const auto& v = f.view3d;
  double longest = 0;  // of the ways from a view's instant to its half's ends
  bool unknown = false;
  const auto still = [](const DrawMotion& m) { return std::ranges::all_of(std::as_bytes(std::span(&m, 1)), [](std::byte b) { return b == std::byte{}; }); };
  for (U k = 0; k < kViews; ++k) {
    const Part p = part(k, v.steps3d);
    motions[k] = prepare_motion(*f.source, f.width, f.height, p.step, p.from, p.to);
    for (const auto* draws : {&v.opaque, &v.translucent})
      for (U draw : *draws) {
        const auto& m = motions[k][draw];
        if (still(m) && !(v.surface(draw) && changes(f.source->scene3->draw(draw)))) continue;
        if (v.surface(draw)) unknown = true;
        else longest = std::max(longest, longest_motion(f.mesh(draw).bounds, v.records[std::size_t(p.step) * v.record_count + draw].mvp, m, p.scale * p.reach(), f.width, f.height));
      }
    for (const auto& card : v.cards) {
      const auto& m = motions[k][card.draw];
      if (still(m)) continue;
      regions::Box box{{INFINITY, INFINITY, 0}, {-INFINITY, -INFINITY, 0}};
      for (const auto& g : std::span(v.glyphs).subspan(card.first_glyph, card.glyphs))
        for (int corner = 0; corner < 4; ++corner)
          for (int axis = 0; axis < 2; ++axis) {
            const float at = g.xf[axis] * g.box[corner & 1 ? 2 : 0] + g.xf[2 + axis] * g.box[corner & 2 ? 3 : 1] + g.xfe[axis];
            box.lo[axis] = std::min(box.lo[axis], at), box.hi[axis] = std::max(box.hi[axis], at);
          }
      longest = std::max(longest, longest_motion(box, v.records[std::size_t(p.step) * v.record_count + card.draw].mvp, m, p.scale * p.reach(), f.width, f.height));
    }
  }
  // Two px more, for the reads between pixels.
  margin = std::min(most_margin(f.height), tiles(U(std::min(longest + 2, 65535.))) * kTile);
  if (unknown) margin = std::max(margin, usual_margin(f.height));
  // The same motions where the frame begins `margin` px in: with x = x' - margin, and all of it moved by as much.
  for (auto& view_motions : motions)
    for (auto& m : view_motions)
      for (auto& e : m.end) {
        for (int row : {0, 1})
          for (int k = 0; k < 4; ++k) e[row][k] = float(double(e[row][k]) + double(margin) * e[2][k]);
        for (auto& row : e) row[3] = float(double(row[3]) - double(margin) * (double(row[0]) + row[1]));
      }
  f.source->scene3->each_draw([&](U draw, const scene::Draw3& d) {
    if (v.surface(draw) && changes(d)) changing.push_back(draw);
  });
  for (U k = 0; k < kViews && !changing.empty(); ++k) {
    const Part p = part(k, v.steps3d);
    ends[k] = prepare_ends(*f.source, f.width, f.height, changing, p.from, p.to);
    for (auto& m : ends[k])
      for (auto& e : m.end)
        for (int row : {0, 1})
          for (int c = 0; c < 4; ++c) e[row][c] = float(double(e[row][c]) + double(margin) * e[2][c]);
    for (U draw : changing) motions[k][draw].end[0][2][3] = kChanges;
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
  k.params = {composite->params.at(0), composite->params.at(1), composite->params.at(2), view->params.at(0), view->params.at(1), {"steps", ParamType::U32}};
  k.output = composite->output;
  require(r.add_kind(std::move(k), &error));

  exprnodes::ensure_streams_form(r);
  // Two members, the first for the frames without a transparent surface, a card or a surface that changes its shape
  // (graph::Executable::fits).
  for (const bool glass : {false, true}) {
    const Member member{under, glass};
    Implementation i;
    i.kind = kShutter;
    i.id = glass ? "shutter.lookup" : "shutter.lookup.opaque";
    i.group = "shutter.lookup";
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
               {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
               {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }}};
    if (glass) {
      i.needs.push_back({"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }});
      i.needs.push_back({"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }});
    }
    i.forms = {regions::kPicture, "", {std::vector<std::string>{exprnodes::kForm}, {regions::kOverlay, regions::kOverlayTiled}}};
    const auto raster = shaders::view_coded(), motion = shaders::view_motion(), lookup = regions::shaders::shutter(), lookup_one = regions::shaders::shutter_one();
    const auto below = shaders::view_under(), open = shaders::view_open();
    auto& x = i.exec;
    x.modules = {raster, motion, below, open, lookup, lookup_one};
    auto draw = raster_step::pipeline("shutter.view");
    draw.module = raster;
    x.pipelines = {draw, gpu::ComputePipelineDesc{motion, "csMotion", "shutter.motion"}, gpu::ComputePipelineDesc{motion, "csMotionOne", "shutter.motion.one"}};
    auto again = raster_step::under_pipeline("shutter.under"), opened = raster_step::open_pipeline("shutter.open");
    again.module = below, opened.module = open;
    x.pipelines.insert(x.pipelines.end(), {again, opened, gpu::ComputePipelineDesc{motion, "csUnder", "shutter.under.motion"},
                                           gpu::ComputePipelineDesc{motion, "csUnderOne", "shutter.under.motion.one"}});
    for (const char* entry : kKernels) x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("shutter.") + entry});
    for (const char* entry : std::span(kKernels).last(CsOne))
      x.pipelines.push_back(gpu::ComputePipelineDesc{lookup_one, entry, std::string("shutter.one.") + entry});
    if (glass) {
      for (const char* entry : {"csMotionGlass", "csMotionGlassOne", "csGlassMotion"})
        x.pipelines.push_back(gpu::ComputePipelineDesc{motion, entry, std::string("shutter.") + entry});
      auto shape = raster_step::pipeline("shutter.shape");
      shape.module = shaders::view_shape(), shape.vertex = "vsShape", shape.fragment = "fsShape";
      x.modules.push_back(shape.module);
      x.pipelines.push_back(shape);
      std::ranges::copy(glass_step::pipelines(), std::back_inserter(x.pipelines));
      std::ranges::copy(glass_step::modules(), std::back_inserter(x.modules));
      if (x.pipelines.size() != overlays_pipeline(true)) throw std::logic_error("register_shutter: the pipelines' numbers");
      x.judge = [](U, std::span<const std::span<const std::byte>> words) {
        return glass_step::judge(kViews, words.empty() ? std::span<const std::byte>{} : words[0]);
      };
    }
    x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.csOverlays"});
    x.pipelines.push_back(raster_step::cut(draw)), x.pipelines.push_back(raster_step::cut(again));
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> lookups_in_air[]{{lookup, regions::shaders::shutter_air()}, {lookup_one, regions::shaders::shutter_one_air()}};
    images_step::with_air(x, lookups_in_air), images_step::with_images(x);
    x.plan = [member](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, member); };
    x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
    x.cpu = [most, member](const CpuContext& c) { upload(c, most, member); };
    x.record = [member, orders = std::array{order(member, false), order(member, true)}](RecordContext& c) {
      record(c, member, orders[c.nodes.front()->inputs[Overlay].size() > 1]);
    };
    x.fits = [glass](const FitContext& c) {
      return fits(c) && (glass || (raster_step::fits(c) && c.within("surfaces that change shape", changing_shapes(*regions::FrameContext::from(c.frame).description->scene3), 0)));
    };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {"shutter.lookup"}, &error));
}

}  // namespace palladion::render::view3d
