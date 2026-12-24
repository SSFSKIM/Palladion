#include "palladion/render/view3d/shutter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "glass_step.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(MotionPush) == shaders::push::view_motion::g::size && sizeof(MotionPush) <= gpu::kPushBytes);
static_assert(sizeof(GlassPush) == shaders::push::view_motion::layer::size);
// shape.slang's.
struct ShapePush {
  Address clip, ends, now, from, to, indices;
  float scale, code;
  U cull, under;
  Address nearest = 0, given = 0;
};
static_assert(sizeof(ShapePush) == shaders::push::view_shape::g::size);

// regions/shutter.slang's.
constexpr Address kRef = 128, kPixelsRef = (kViews + 1) * kRef + kOverlays * kOverlayRef;  // the second: the trial fold's
static_assert(sizeof(Push) == regions::shaders::push::shutter::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0;
  Address ow = 0, s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, display = 0, raster = 0, sharp_ow = 0, sharp_s = 0, each_ow = 0, each_s = 0;
  float at = 0, from = 0, until = 0, none = 0;
};
static_assert(sizeof(RefPush) == regions::shaders::push::shutter::ref::size);
static_assert(sizeof(OverlayPush) == regions::shaders::push::shutter::put::size);
// The trial's variants, for all of a process.
struct Trial {
  static U of(const char* name) { const char* s = std::getenv(name); return s ? U(std::atoi(s)) : 0; }
  U lookup = of("PLD_LOOKUP");       // shutter_fold.slang's MOMENTS to ONE_TEXEL
  U lean = of("PLD_LEAN");           // 1: light and look, codes; 2: light, look, codes; each for all of the picture
  U bands = of("PLD_BANDS");         // or band after band
  bool show = of("PLD_FOLD_SHOW"), split = of("PLD_FOLD_SPLIT"), general = of("PLD_FOLD_GENERAL");
  bool laden = of("PLD_LADEN");       // the general kernels with the overlay's code for all of their tiles
  bool serial = of("PLD_SERIAL_LISTS");  // csListsSerial, in today's chain too
  bool unclear = of("PLD_UNCLEARED"); // the first view's textures are not cleared before their tiles are stored
  bool fitted = of("PLD_FITTED");     // a tile's fit for all of its pixels, however far it is off
  bool all = of("PLD_STORE_ALL");     // every pixel of the first view is stored where the raster is read for the motions
  bool unsorted = of("PLD_NO_MASK");  // today's chain, every tile from both views
};
const Trial& trial() { static const Trial t; return t; }
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum Port : U { Surfaces, Overlay };
// Each view's own, twice; then the lookup's.
enum ViewSlot : U { Uniforms, Records, Motions, Ow, S, Motion, Near, Color, Depth, kViewSlots };
enum Slot : U { Tables = kViews * kViewSlots, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue, Second, kSlots,
                Opened = kSlots, Hidden, UnderOw, UnderS, UnderMotion, UnderNear, kUnderSlots };
constexpr U slot(U view, ViewSlot s) { return view * kViewSlots + s; }
// With transparent surfaces or cards, after all of those: each view's layer of them, twice; the first view's pixels that
// have them, as a frame of one step has them; the tiles that have some; the motion of what changes its shape; then
// glass_step's own slots. What a frame has nothing for is one pixel or tile large.
enum GlassSlot : U { Light, Display, GlassNear, GlassMotion, kGlassSlots };
constexpr U kShared = kViews * kGlassSlots;
enum GlassShared : U { SharpOw = kShared, SharpS, EachOw, EachS, Layers, Seen, Shapes, ShapeDepth, kGlassFirst };
// With an overlay for each step, after all others: the pixels where they differ.
struct Glass {
  U base;
  U layer(U view, GlassSlot s) const { return base + view * kGlassSlots + s; }
  U shared(GlassShared s) const { return base + s; }
  glass_step::Own own(U view) const { return {base + kGlassFirst, slot(view, Uniforms), slot(view, Records), slot(view, Color), slot(view, Depth)}; }
  U end() const { return base + kGlassFirst + glass_step::kSlots; }
};
Glass glass_of(bool under) { return {under ? U(kUnderSlots) : U(kSlots)}; }
enum Pass : U { Raster, ClearHeads, InitPools, ClearSeen, ClearGlass, ClearDisplay, BuildGlass, ShapesOf, MotionOf, GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass, ReportGlass,
                Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, ClearOwn, Sweep, Clear, Again, Distinct,
                // Which tiles the second view is drawn in, and nothing in the others.
                ClearSecond, Need, ClearView, ClearViewS, Sort, ClearVaried, Shade, ShadeOver,
                // The layer under the nearest surfaces, over the samples that the still tiles have been copied from.
                RasterUnder, ShapesUnder, MotionUnder, ViewUnder, ShadeHidden, ClearOpened, ClearHidden,
                // The trial fold's.
                ClearWhole, ClearLight, NamePixels, StoreWhole, StoreLight, FoldAll, FoldStill, FoldOne, LeanLight, LeanLook, LeanCodes, Codes };
struct Member {
  bool under = true, glass = false;
  bool fold = false;  // shutter_fold.slang
  bool host = false;  // the codes in memory of the host, for a comparison: engine.out.nv12's
};
U varied_slot(const Member& m) { return m.glass ? glass_of(m.under).end() : glass_of(m.under).base; }
// The fold's slots, after all others: the picture of the tiles that it leaves to the general kernels; the tiles of the first
// view whose pixels are stored, all of them or their light alone; and what the pass that writes a linear plane says of it.
enum FoldSlot : U { FoldPicture, FoldWhole, FoldLight, FoldCells, FoldMean, FoldMeanS, FoldPixels, FoldPixelsS, kFoldSlots };  // the last two are the lean kernels'
U fold_slot(const Member& m, bool several, FoldSlot s) { return varied_slot(m) + several + s; }
// The fold's part of Values, after Params.
struct FoldParams {
  float rows[12];
  U extent[2], stride, overlays;
  U bands, band_rows;
  float room[2];
};
struct FoldPush {
  Address tables = 0, params = 0, queue = 0, kinds = 0, fits = 0, overlays = 0;
  U flags = 0, which = 0;
  Address more[8]{};
};
static_assert(sizeof(FoldPush) == regions::shaders::push::shutter_fold::g::size);
static_assert(sizeof(FoldPush) == regions::shaders::push::shutter_fold_light::g::size);
// motion.slang's, for csWhole.
struct WholePush {
  Address tiles = 0;
  U width = 0, height = 0, glass = 0, pad = 0;
  Address color = 0, near = 0, sharp_ow = 0, sharp_s = 0, ow = 0, s = 0;
};
static_assert(sizeof(WholePush) == shaders::push::view_motion::whole::size);
struct Placed {
  Pass pass;
  U view = 0;
};
// The passes in their order: all of the first view, and by what it shows the second one in the tiles where it is wanted.
std::vector<Placed> order(const Member& m, bool overlays) {
  std::vector<Placed> out;
  for (Pass p : {ClearCounts, ClearOver, ClearKinds, ClearQueue, ClearOwn, ClearSecond}) out.push_back({p});
  if (m.fold) out.push_back({ClearWhole}), out.push_back({ClearLight});
  if (m.fold && trial().all) out.push_back({NamePixels});
  for (U v : {0u, 1u}) {
    if (v == 1 || (m.fold && !trial().unclear)) for (Pass p : {ClearView, ClearViewS}) out.push_back({p, v});
    out.push_back({Raster, v});
    if (m.glass) {
      out.push_back({ClearHeads, v});
      if (v == 0) out.push_back({InitPools, v});
      for (Pass p : {ClearSeen, ClearGlass, ClearDisplay, BuildGlass, ShapesOf}) out.push_back({p, v});
    }
    out.push_back({MotionOf, v});
    if (m.glass)
      for (Pass p : {GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass}) out.push_back({p, v});
    for (Pass p : {Views, Sweep, Clear, Again, Distinct}) out.push_back({p, v});
    if (v == 0) out.push_back({Need});
    if (v == 0 && m.fold) out.push_back({StoreWhole}), out.push_back({StoreLight});
  }
  if (m.glass) out.push_back({ReportGlass});
  out.push_back({Sort});
  if (m.under) for (Pass p : {ClearOpened, ClearHidden}) out.push_back({p});  // what the picture's kernels count in
  if (overlays) out.push_back({ClearVaried});
  if (const U lean = trial().lean; m.fold && lean) {
    for (U b = 0; b < std::max(trial().bands, 1u); ++b) {
      out.push_back({LeanLight, b});
      if (lean > 1) out.push_back({LeanLook, b});
      out.push_back({LeanCodes, b});
    }
  } else if (m.fold && trial().split) out.push_back({FoldStill}), out.push_back({FoldOne});
  else if (m.fold) out.push_back({FoldAll});
  out.push_back({Shade});
  if (overlays) out.push_back({ShadeOver});  // while the first view's raster has its samples
  if (m.under)
    for (Pass p : {RasterUnder, ShapesUnder, MotionUnder, ViewUnder, ShadeHidden})
      if (p != ShapesUnder || m.glass) out.push_back({p});
  if (m.fold) out.push_back({Codes});
  return out;
}

constexpr U kShades = 5;  // still, plain, general, and with transparent surfaces general and plain
enum Pipeline : U { DrawView, CsMotion, CsMotionOne, DrawUnder, DrawOpen, CsUnder, CsUnderOne, CsRefs, CsSweep, CsClear, CsAgain, CsLists, CsNeed, CsKinds, CsStill,
                    CsHidden = CsStill + kShades, CsHiddenGlass, CsOver, CsOverGlass,
                    CsOne = kShades + 4 /* from a picture's kernel to the one for one light */,
                    // The glass member's alone.
                    CsMotionGlass = CsStill + 2 * CsOne, CsMotionGlassOne, CsGlassMotion, DrawShape, GlassStep };
// The last pipeline of either member.
U overlays_pipeline(bool glass) { return glass ? GlassStep + glass_step::kPipelines : U(CsMotionGlass); }
// The fold's pipelines, after all of the member's.
// Those of shutter_fold.slang in each of its modules, first for one light, then for two.
constexpr const char* kFolds[] = {"csFoldStill", "csFoldStillOver", "csFoldOneMoments", "csFoldOneReads", "csFoldOneFiltered", "csFoldOneTexel", "csFoldOneOver", "csFoldOneOff"};
enum FoldKernel : U { Still, StillOver, One, OneOver = One + 4, OneOff, kFoldKernels };
static_assert(std::size(kFolds) == kFoldKernels);
enum FoldPipeline : U { CsTiles, CsTilesOne, CsTilesGlass, CsTilesGlassOne, CsLight, CsLightOne, CsNeedFold, CsKindsFold, CsPlainBoth, CsStillGlass, CsPlainBothOne, CsStillGlassOne,
                        CsBareGeneral, CsBareGlass, CsBareBoth, CsBareGeneralOne, CsBareGlassOne, CsBareBothOne,
                        CsFoldCodes, CsFold, CsPicture = CsFold + 2 * kFoldKernels, CsMean = CsPicture + 2 * kFoldKernels, CsLook = CsMean + 2 * kFoldKernels, CsLookTwo };
U fold_pipeline(const Member& m, FoldPipeline p) { return overlays_pipeline(m.glass) + 3 + p; }
constexpr const char* kKernels[] = {"csRefs", "csSweep", "csClear", "csAgain", "csLists", "csNeed", "csKinds", "csStill", "csPlain", "csGeneral", "csGlass", "csPlainGlass", "csHidden", "csHiddenGlass", "csOver", "csOverGlass"};

bool has_glass(const void* frame) {
  const auto& v = regions::FrameContext::from(frame).producers.view->view3d;
  return !v.translucent.empty() || !v.glyphs.empty();
}
// draw_code.slang's: a normal half, as a float.
float draw_code(U draw) { return std::ldexp(1.f + float(draw % 1024) / 1024, int(draw / 1024) - 14); }
constexpr float kChanges = 1e30f;  // DrawMotion's mark (moves.slang)
constexpr U kSharpOne = 32;  // shutter.slang's

// The views' textures have one of two sizes, whatever the frame's margin is, so that a shot whose motion changes keeps
// taking the ones it has.
raster_step::Target target(U width, U height, U margin) {
  const U room = margin <= usual_margin(height) ? usual_margin(height) : most_margin(height);
  return {width + 2 * room, height + 2 * room, margin};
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
    case ShapesOf: return of("shapes");
    case ShapesOfGlass: return of("glass.shapes");
    case MotionOf: return of("motion");
    case GlassArguments: return of("glass.arguments");
    case GlassLayers: return of("glass.layer");
    case GlassResolve: return of("glass.lists");
    case MotionOfGlass: return of("glass.motion");
    case ReportGlass: return "shutter.glass.report";
    case Views: return of("views");
    case ClearOwn: return "shutter.clear.own";
    case ClearSecond: return "shutter.clear.second";
    case Need: return "shutter.need";
    case ClearView: return of("clear.view");
    case ClearViewS: return of("clear.light");
    case ClearCounts: return "shutter.clear.counts";
    case ClearOver: return "shutter.clear.over";
    case ClearKinds: return "shutter.clear.kinds";
    case ClearQueue: return "shutter.clear.queue";
    case Sweep: return of("sweep");
    case Clear: return of("clear.full");
    case Again: return of("again");
    case Distinct: return of("lists");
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
    case ClearWhole: return "fold.clear.whole";
    case ClearLight: return "fold.clear.light";
    case NamePixels: return "fold.names";
    case StoreWhole: return "fold.store.whole";
    case StoreLight: return "fold.store.light";
    case FoldAll: return "fold";
    case FoldStill: return "fold.still";
    case FoldOne: return "fold.one";
    case LeanLight: return "lean.light." + std::to_string(view);
    case LeanLook: return "lean.look." + std::to_string(view);
    case LeanCodes: return "lean.codes." + std::to_string(view);
    case Codes: return "fold.codes";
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
  constexpr U target = gpu::kTexColorTarget;  // cleared as a pass's targets, which costs a GPU next to nothing
  for (U v = 0; v < kViews; ++v) {
    const U cleared = v || member.fold ? target : 0;
    f.slots.insert(f.slots.end(), {raster[0], raster[1], {"motions", Bytes, Stream}, texture("ow", gpu::Format::RGBA16Float, cleared),
                                   texture("s", gpu::Format::RGBA16Float, cleared), texture("motion", gpu::Format::RG16Float, cleared),
                                   texture("near", gpu::Format::RG16Float, cleared), raster[raster_step::kColor], raster[raster_step::kDepth]});
    f.slots.back().usage |= gpu::kTexSampled;
  }
  f.slots.insert(f.slots.end(), {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"own"}, {"counts"},
                                 {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}, {"second"}});
  if (under)
    f.slots.insert(f.slots.end(), {{"opened"}, {"hidden"}, texture("under.ow", gpu::Format::RGBA16Float),
                                   texture("under.s", gpu::Format::RGBA16Float), texture("under.motion", gpu::Format::RG16Float),
                                   texture("under.near", gpu::Format::RG16Float)});
  if (glassy) {
    // Cleared; only the pixels that have some are written.
    for (U v = 0; v < kViews; ++v)
      f.slots.insert(f.slots.end(), {texture("glass", gpu::Format::RGBA16Float, target), texture("glass.display", gpu::Format::RGBA16Float, target),
                                     texture("glass.near", gpu::Format::RG16Float, target), texture("glass.motion", gpu::Format::RG16Float)});
    f.slots.insert(f.slots.end(), {texture("sharp.ow", gpu::Format::RGBA16Float), texture("sharp.s", gpu::Format::RGBA16Float), texture("each.ow", gpu::Format::RGBA16Float), texture("each.s", gpu::Format::RGBA16Float), {"glass.layers"}, {"glass.tiles"},
                                   {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}});
    std::ranges::copy(glass_step::slots(), std::back_inserter(f.slots));
    f.capacities = glass_step::capacities();
    f.judged = {{"glass pools", {glass.own(0)(glass_step::Report)}}};
  }
  const auto& overlays = nodes.front().inputs[Overlay];
  const bool several = overlays.size() > 1;
  if (several) f.slots.push_back({"varied"});
  const auto fold = [&](FoldSlot s) { return fold_slot(member, several, s); };
  if (member.fold) {
    f.slots.insert(f.slots.end(), {texture("picture", gpu::Format::RGBA16Float), {"whole"}, {"light"}, loop::row_cells_slot(loop::kSquareCells),
                                   texture("mean", gpu::Format::RGBA16Float), texture("mean.s", gpu::Format::RGBA16Float),
                                   texture("pixels", gpu::Format::RGBA16Float), texture("pixels.s", gpu::Format::RGBA16Float)});
    if (!member.host) f.judged.push_back({loop::kSquareCells.point, {fold(FoldCells)}});
  }
  const SlotRef shown = member.fold ? SlotRef::own(fold(FoldPicture)) : SlotRef::output(), coded = SlotRef::output(graph::Port::Main, SlotRef::kAll, 1);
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
  // What a view's ViewRef names.
  const auto seen = [&](Uses& uses, U v) {
    for (ViewSlot s : {Ow, S, Motion, Near}) uses.push_back(own(slot(v, s), Read, cs));
    if (glassy) for (GlassSlot s : {Light, Display, GlassNear, GlassMotion}) uses.push_back(own(glass.layer(v, s), Read, cs));
    if (v) return;
    uses.push_back(own(slot(v, Color), Read, cs));
    if (glassy) for (GlassShared s : {SharpOw, SharpS, EachOw, EachS}) uses.push_back(own(glass.shared(s), Read, cs));
  };
  const auto with = [&](Uses uses, bool views) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    for (U v = 0; views && v < kViews; ++v) seen(uses, v);
    return uses;
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute(with({own(Tables, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                           {shown, to, cs}}, true), shades, 1'000'000);
    overlay_uses(p);
    return p;
  };
  const auto draw = [&](U v) {
    auto p = raster_step::pass(pc.device_class, nodes.front());
    const U to[] = {slot(v, Uniforms), slot(v, Records), slot(v, Color), slot(v, Depth)};
    for (auto& use : p.uses)
      if (use.slot.space == SlotRef::Space::Own) use.slot.index = to[use.slot.index];
    return p;
  };
  // What a view's transparent layer is made of and written to; for the kernel that stores where that is, too.
  const auto glass_layer = [&](PassTemplate& p, U v, gpu::Access sharp) {
    for (U s : {glass.layer(v, Light), glass.layer(v, Display), glass.layer(v, GlassNear), slot(v, Ow), slot(v, S)}) p.uses.push_back(own(s, ReadWrite, cs));
    p.uses.push_back(own(slot(v, Near), Read, cs));
    if (v) return;
    for (GlassShared s : {SharpOw, SharpS, EachOw, EachS}) p.uses.push_back(own(glass.shared(s), sharp, cs));
    if (!several) overlay_uses(p);
  };
  const Uses layer{own(UnderOw, Read, cs), own(UnderS, Read, cs), own(UnderMotion, Read, cs), own(UnderNear, Read, cs)};
  const U layers = glassy ? 2 : 1;
  const auto pass = [&](Pass which, U v) -> PassTemplate {
    const auto o = glass.own(v);
    switch (which) {
      case Raster: {
        auto p = draw(v);
        if (v) p.uses.push_back(own(Second, Read, gpu::kStageVertex | gpu::kStageIndirect));
        return p;
      }
      case ClearHeads: return glass_step::clear(o);
      case InitPools: return glass_step::initialize(o);
      case ClearSeen: return fill(glass.shared(Seen));
      case ClearView:
      case ClearViewS:
      case ClearGlass:
      case ClearDisplay: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {}, {}, {}};
        const std::vector<U> cleared = which == ClearView ? std::vector{slot(v, Ow), slot(v, Motion), slot(v, Near)} : which == ClearViewS ? std::vector{slot(v, S)}
                                     : which == ClearGlass ? std::vector{glass.layer(v, Light), glass.layer(v, GlassNear)} : std::vector{glass.layer(v, Display)};
        for (U s : cleared) p.uses.push_back(own(s, Write, gpu::kStageColorTarget));
        p.cost = Cost{fixed, {}, {}};
        return p;
      }
      case BuildGlass: return glass_step::build(pc.device_class, nodes.front(), o);
      case MotionOf: {
        if (!v && member.fold && !glassy) {
          auto p = compute({own(slot(v, Motions), Read, cs), own(slot(v, Color), Read, cs), own(slot(v, Depth), Read, cs), own(Own, ReadWrite, cs), own(fold(FoldPixels), Write, cs), own(fold(FoldPixelsS), Write, cs)}, 1, 100'000);
          if (trial().all) p.uses.push_back(own(Refs, Read, cs));
          return p;
        }
        auto p = compute({own(slot(v, Motions), Read, cs), own(slot(v, Color), Read, cs), own(slot(v, Depth), Read, cs), own(slot(v, Ow), v || (member.fold && !trial().unclear) ? ReadWrite : Write, cs), own(slot(v, S), v || (member.fold && !trial().unclear) ? ReadWrite : Write, cs),
                          own(slot(v, Motion), v || (member.fold && !trial().unclear) ? ReadWrite : Write, cs), own(slot(v, Near), v || (member.fold && !trial().unclear) ? ReadWrite : Write, cs), own(Own, ReadWrite, cs)}, 1, v ? 50'000 : 200'000);
        if (v) p.uses.push_back(own(Second, Read, indirect));
        if (!v && member.fold) p.uses.push_back(own(fold(FoldPixels), Write, cs)), p.uses.push_back(own(fold(FoldPixelsS), Write, cs));
        if (!v && member.fold && trial().all) p.uses.push_back(own(Refs, Read, cs));
        if (glassy)
          for (U s : {o(glass_step::Heads), o(glass_step::Pools), glass.shared(Seen)}) p.uses.push_back(own(s, ReadWrite, cs));
        if (glassy) p.uses.push_back(own(glass.shared(Shapes), Read, cs));
        return p;
      }
      case GlassArguments: return glass_step::arguments(o);
      case GlassLayers: {
        auto p = compute({own(glass.shared(Layers), v ? ReadWrite : Write, cs), own(slot(v, Color), Read, cs)}, 1, 0);
        glass_layer(p, v, Write);
        return p;
      }
      case GlassResolve: {
        auto p = glass_step::resolve(o);
        p.uses.push_back(own(glass.shared(Layers), Read, cs));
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
        shape_uses(p, nodes.front());
        if (which == ShapesUnder) p.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
        p.cost = Cost{fixed, {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case ReportGlass: return glass_step::report(o);
      case Views: {
        const bool lists = (several || member.fold) && !v;
        auto p = compute({own(Refs, v || (member.fold && trial().all) ? ReadWrite : Write, cs)}, 1 + (lists ? U(overlays.size()) : 0), 0);
        seen(p.uses, v);
        if (lists) overlay_uses(p);
        return p;
      }
      case ClearCounts: return fill(Counts);
      case ClearOver: return fill(Over);
      case ClearKinds: return fill(Kinds);
      case ClearQueue: return fill(Queue);
      case ClearOwn: return fill(Own);
      case ClearSecond: return fill(Second);
      case Need: {
        auto p = compute(with({own(Own, member.fold ? ReadWrite : Read, cs), own(Lists, Read, cs), own(Kinds, ReadWrite, cs), own(Second, ReadWrite, cs)}, false), 1, 10'000);
        if (member.fold) p.uses.push_back(own(fold(FoldWhole), ReadWrite, cs)), p.uses.push_back(own(fold(FoldLight), ReadWrite, cs)), overlay_uses(p);
        return p;
      }
      case ClearWhole: return fill(fold(FoldWhole));
      case NamePixels: return compute({own(Refs, Write, cs), own(fold(FoldPixels), Write, cs), own(fold(FoldPixelsS), Write, cs)}, 1, 0);
      case ClearLight: return fill(fold(FoldLight));
      case StoreLight: {
        auto p = compute({own(slot(0, Color), Read, cs), own(fold(FoldLight), Read, indirect), own(fold(FoldPixels), ReadWrite, cs), own(fold(FoldPixelsS), ReadWrite, cs)}, 1, 50'000);
        if (glassy) for (U x : {glass.layer(0, GlassNear), glass.shared(SharpOw), glass.shared(SharpS)}) p.uses.push_back(own(x, Read, cs));
        return p;
      }
      case StoreWhole: {
        auto p = compute({own(slot(0, Motions), Read, cs), own(slot(0, Color), Read, cs), own(slot(0, Depth), Read, cs), own(slot(0, Ow), ReadWrite, cs), own(slot(0, S), ReadWrite, cs)}, 1, 50'000);
        p.uses.push_back(own(slot(0, Motion), ReadWrite, cs)), p.uses.push_back(own(slot(0, Near), ReadWrite, cs));
        if (glassy) p.uses.push_back(own(glass.shared(Shapes), Read, cs));
        p.uses.push_back(own(fold(FoldWhole), Read, indirect));
        return p;
      }
      case FoldAll:
      case FoldStill:
      case FoldOne:
      case Codes: {
        auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect)}, which == Codes ? 8 : which == FoldAll ? 6 : which == FoldOne ? 4 : 2, 200'000);
        const bool first = which == FoldAll || which == FoldStill;
        if (which == Codes) p.uses.push_back(own(fold(FoldPicture), Read, cs));
        else {
          p.uses.push_back(own(Refs, Read, cs)), overlay_uses(p);
          p.uses.push_back(own(slot(0, Color), Read, cs));
          if (which != FoldStill) for (U x : {slot(0, Depth), slot(0, Motions)}) p.uses.push_back(own(x, Read, cs));
          if (which != FoldStill || trial().all) for (U x : {U(Own), fold(FoldPixels), fold(FoldPixelsS)}) p.uses.push_back(own(x, Read, cs));
        }
        p.uses.push_back(own(fold(FoldCells), first ? Write : ReadWrite, cs));
        p.uses.push_back({coded, first ? Write : ReadWrite, cs});
        return p;
      }
      case LeanLight:
      case LeanLook:
      case LeanCodes: {
        auto p = compute({own(Tables, Read, cs), own(Values, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect)}, 6, 200'000);
        const gpu::Access to = v ? ReadWrite : Write;
        if (which == LeanCodes) {
          p.uses.push_back(own(fold(FoldPicture), Read, cs));
          p.uses.push_back(own(fold(FoldCells), to, cs));
          p.uses.push_back({coded, to, cs});
          return p;
        }
        p.uses.push_back(own(Refs, Read, cs)), overlay_uses(p);
        if (which == LeanLight) for (U x : {slot(0, Color), slot(0, Depth), slot(0, Motions), U(Own), fold(FoldPixels), fold(FoldPixelsS)}) p.uses.push_back(own(x, Read, cs));
        if (trial().lean > 1) for (FoldSlot x : {FoldMean, FoldMeanS}) p.uses.push_back(own(fold(x), which == LeanLook ? Read : to, cs));
        if (trial().lean == 1 || which == LeanLook) p.uses.push_back(own(fold(FoldPicture), to, cs));
        return p;
      }
      case ClearOpened: return fill(Opened);
      case ClearHidden: return fill(Hidden);
      case ClearVaried: return fill(varied_slot(member));
      case Sweep:
        return compute(with({own(Own, Read, cs), own(Counts, ReadWrite, cs), own(Over, ReadWrite, cs), own(Given, v ? ReadWrite : Write, cs), own(Kinds, ReadWrite, cs)}, false),
                       layers, 10'000);
      case Clear:
      case Again:
        return compute(with({own(Own, Read, cs), own(Counts, Read, cs), own(Over, Read, indirect), own(Given, ReadWrite, cs), own(Kinds, ReadWrite, cs)}, false),
                       layers, 10'000);
      case Distinct:
        return compute(with({own(Own, Read, cs), own(Counts, Read, cs), own(Given, Read, cs), own(Kinds, Read, cs), own(Lists, v ? ReadWrite : Write, cs)}, false), layers, 40'000);
      case Sort: return compute(with({own(Own, Read, cs), own(Lists, Read, cs), own(Kinds, ReadWrite, cs), own(Queue, ReadWrite, cs)}, false), 1, 10'000);
      case Shade: {
        auto p = picture(member.fold ? 8 : glassy ? kShades : kGeneral + 1, member.fold && trial().lean ? ReadWrite : Write);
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
        std::ranges::find(p.uses, SlotRef::own(slot(0, Color)), &UseTemplate::slot)->access = ReadWrite;
        p.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
        p.uses.push_back(own(Opened, Read, gpu::kStageVertex | gpu::kStageIndirect));
        return p;
      }
      case MotionUnder:
      {
        auto p = compute({own(slot(0, Motions), Read, cs), own(slot(0, Color), Read, cs), own(slot(0, Depth), Read, cs), own(Opened, Read, indirect),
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
    s.slots[slot(v, Uniforms)] = sizeof(StepUniforms);
    s.slots[slot(v, Records)] = std::max<Address>(1, f.producers.view->view3d.record_count) * sizeof(DrawRecord);
    s.slots[slot(v, Motions)] = motion_bytes(*f.producers.shutter, v);
    for (ViewSlot t : {Ow, S, Motion, Near, Color, Depth}) s.extents[slot(v, t)] = {room.width, room.height};
    if (one) s.extents[slot(v, S)] = {1, 1};
  }
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params);
  s.slots[Refs] = (kViews + 1) * kRef + kOverlays * kOverlayRef + (member.fold ? kRef : 0);
  if (under) {
    s.slots[Opened] = 32 + n * 4;
    s.slots[Hidden] = 16 + Address(c.width) * c.height * 4;
    for (U t : {UnderOw, UnderS, UnderMotion, UnderNear}) s.extents[t] = {room.width, room.height};
    if (one) s.extents[UnderS] = {1, 1};
  }
  s.slots[Own] = n * kViews * 2 * kList;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16 * kViews;
  s.slots[Given] = lists * kGiven * 4;
  s.slots[Lists] = lists * kList;
  s.slots[Kinds] = n * 4;
  s.slots[Queue] = (4 + n) * kKinds * 4;
  s.slots[Second] = 32 + n * 4;
  if (member.fold) {
    s.slots[Own] += n * 12;  // distinct.slang's Fit
    s.slots[Queue] += (8 * trial().bands + 2 * n) * 4;
    s.slots[Values] += sizeof(FoldParams);
    s.slots.insert(s.slots.end(), {0, 32 + n * 4, 32 + n * 4, loop::row_cells_bytes(loop::kSquareCells, c.width, c.height), 0, 0, 0, 0});
    s.extents.push_back({c.width, c.height});
    for (int k = 0; k < 3; ++k) s.extents.push_back({0, 0});
    const bool mean = trial().lean > 1;
    s.extents.push_back(mean ? std::array<U, 2>{c.width, c.height} : std::array<U, 2>{1, 1});
    s.extents.push_back(mean && !one ? std::array<U, 2>{c.width, c.height} : std::array<U, 2>{1, 1});
    s.extents.push_back({room.width, room.height});
    s.extents.push_back(one ? std::array<U, 2>{1, 1} : std::array<U, 2>{room.width, room.height});
  }
  if (member.glass) {
    const bool display = display_glass(c.frame), any = has_glass(c.frame);
    using Extent = std::array<U, 2>;
    const Extent whole = {room.width, room.height}, none = {1, 1};
    for (U v = 0; v < kViews; ++v) {
      for (GlassSlot t : {Light, GlassNear, GlassMotion}) s.extents[glass.layer(v, t)] = any ? whole : none;
      s.extents[glass.layer(v, Display)] = any && display ? whole : none;
    }
    const Extent each = several ? Extent{2 * room.width, 2 * room.height} : none;
    s.extents[glass.shared(SharpOw)] = any ? whole : none;
    s.extents[glass.shared(SharpS)] = any && !one ? whole : none;
    s.extents[glass.shared(EachOw)] = any ? each : none;
    s.extents[glass.shared(EachS)] = any && !one ? each : none;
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
    // Both by the light and with the colours of the shutter's middle: most tiles are the first view's alone, and beside one
    // that takes from both they would stand out where a lamp dims or something fades.
    raster_step::light_at(c.frame, steps / 2, c.stream[slot(v, Uniforms)]);
    raster_step::materials_at(c.frame, steps / 2, c.stream[slot(v, Records)]);
    put_motions(*f.producers.shutter, v, c.stream[slot(v, Motions)]);
  }
  regions::composite_step::upload(c, Tables);
  Params p = params_of(c.frame, f.width() + 2 * margin, f.height() + 2 * margin, steps, fits);
  p.glass = member.glass && has_glass(c.frame);
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (!member.fold) return;
  FoldParams g{{}, {f.width(), f.height()}, (member.host ? f.width() : loop::surface_pitch(f.width())) / 4, U(c.nodes.front()->inputs[Overlay].size()),
               trial().bands, trial().bands ? (p.tiles_down + trial().bands - 1) / trial().bands : 0, {}};
  const auto room = target(f.width(), f.height(), margin);
  g.room[0] = 1.f / float(room.width), g.room[1] = 1.f / float(room.height);
  const auto rows = loop::video_rows();
  std::ranges::copy(rows.y, g.rows), std::ranges::copy(rows.cb, g.rows + 4), std::ranges::copy(rows.cr, g.rows + 8);
  std::memcpy(c.stream[Values].data() + sizeof p, &g, sizeof g);
}

void record(RecordContext& c, const Member& member, std::span<const Placed> order) {
  const auto [pass, view] = order[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const bool under = member.under;
  const Glass glass = glass_of(under);
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  const U width = c.width + 2 * margin, height = c.height + 2 * margin;
  const auto room = target(c.width, c.height, margin);
  const Address pixels = Address(room.width) * room.height;
  const U overlays = U(c.nodes.front()->inputs[Overlay].size());
  const bool one = one_light(c.frame), glassy = member.glass && has_glass(c.frame);
  const auto glass_pipelines = [&] { return c.pipelines.subspan(GlassStep); };
  switch (pass) {
    case Raster: {
      const raster_step::Pipelines draws{c.pipelines[DrawView], c.pipelines[overlays_pipeline(member.glass) + 1]};
      if (view) return raster_step::record_under(c, draws, part(view, steps).step, room, {c.pipelines[DrawOpen], raster_step::kAll, Named{c}.use(SlotRef::own(Second))});
      return raster_step::record(c, draws, part(view, steps).step, room);
    }
    case ClearHeads: return glass_step::record_clear(c);
    case InitPools: return glass_step::record_initialize(c);
    case ReportGlass: return glass_step::record_report(c);
    case ClearSeen: c.list.fill(c.pass, 0, 16, 0); return;
    case ShapesOf:
    case ShapesOfGlass: return record_shapes(c, c.pipelines[DrawShape], view, steps, width, height, pass == ShapesOfGlass);
    case ShapesUnder: return record_shapes(c, c.pipelines[DrawShape], 0, steps, width, height, false, 1);
    case BuildGlass:
      if (!glassy) {
        const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
        if (auto* e = c.list.render(c.pass, {&extent, 1}, {})) e->end();
        return;
      }
      return glass_step::record_build(c, glass_pipelines(), view, part(view, steps).step, room);
    case GlassArguments: return glass_step::record_arguments(c, glass_pipelines(), view);
    case ClearView:
    case ClearViewS:
    case ClearGlass:
    case ClearDisplay: {  // by itself: where no such light is, its texture is of one pixel
      gpu::Attachment targets[] = {{.use = 0}, {.use = 1}, {.use = 2}};
      if (pass == ClearView) {  // nothing there: the background, farther than any surface
        if (!one) std::ranges::copy(std::span(f.producers.view->view3d.steps[part(view, steps).step].background).first(3), targets[0].clear);
        targets[2].clear[0] = -1;
      }
      if (auto* e = c.list.render(c.pass, std::span(targets).first(c.uses.size()), {})) e->end();
      return;
    }
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, member.fold && trial().bands ? c.sizes.slots[Queue] : 16 * kKinds, 0); return;
    case ClearOwn: c.list.fill(c.pass, 0, c.sizes.slots[Own], 0); return;
    case ClearSecond:
    case ClearWhole:
    case ClearLight: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearOpened: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearHidden:
    case ClearVaried: c.list.fill(c.pass, 0, 16, 0); return;
    default: break;
  }
  const auto use = [&](SlotRef s) { return Named{c}.use(s); };
  if (pass == RasterUnder)
    return raster_step::record_under(c, {c.pipelines[DrawUnder], c.pipelines[overlays_pipeline(member.glass) + 2]}, part(0, steps).step, room,
                                     {c.pipelines[DrawOpen], use(SlotRef::own(slot(0, Near))), use(SlotRef::own(Opened))});
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { const U u = use(s); return u == ~0u ? 0 : e->address(u); };
  const auto handle = [&](U s) { return e->handle(use(SlotRef::own(s))); };
  const float range = depth_range(c.frame, part(view, steps).step);
  const Address own_lists = Address(view) * tiles(width) * tiles(height) * kList;
  if (pass == MotionOf) {
    const auto o = glass.own(view);
    const auto had = [&](ViewSlot x) { return use(SlotRef::own(slot(view, x))) == ~0u ? 0 : handle(slot(view, x)); };
    MotionPush p{address(SlotRef::own(slot(view, Motions))), width, height, part(view, steps).scale, tolerance(c.height), address(SlotRef::own(Own)) + own_lists,
                 0, 0, 0, 0, 0, 0, handle(slot(view, Color)), handle(slot(view, Depth)), had(Ow), one ? 0 : had(S), had(Motion), had(Near)};
    p.range = range;
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    if (glassy) {
      p.heads = address(SlotRef::own(o(glass_step::Heads)));
      p.queues = address(SlotRef::own(o(glass_step::Pools))) + view * glass_step::kHeader + glass_step::kQueues;
      p.seen = address(SlotRef::own(glass.shared(Seen)));
      p.target = room.height << 16 | room.width;
      glass_step::declare_queues(*e, use(SlotRef::own(o(glass_step::Pools))), view, c.sizes);
    }
    auto* kernel = c.pipelines[glassy ? (one ? CsMotionGlassOne : CsMotionGlass) : one ? CsMotionOne : CsMotion];
    if (member.fold && !view) kernel = c.pipelines[fold_pipeline(member, glassy ? (one ? CsTilesGlassOne : CsTilesGlass) : one ? CsTilesOne : CsTiles)];
    if (view) {
      p.tiles = address(SlotRef::own(Second)) + 32;
      e->dispatchIndirect(kernel, &p, sizeof p, use(SlotRef::own(Second)), 16);
    } else {
      if (member.fold && trial().all) p.tiles = address(SlotRef::own(Refs)) + kPixelsRef;
      e->dispatch(kernel, &p, sizeof p, tiles(width), tiles(height));
    }
    e->end();
    return;
  }
  if (pass == GlassLayers) {
    if (glassy) {
      // glass_pixel.slang's GlassLayer.
      const U flags = margin | (display_glass(c.frame) ? glass_step::kDisplay : 0) | (one ? glass_step::kOne : 0) |
                      (view ? 0 : glass_step::kSharp | (overlays > 1 ? glass_step::kEach : 0));
      RefPush p{address(SlotRef::own(glass.shared(Layers))) + view * kRef, 0, 0, handle(slot(view, Color)), handle(slot(view, Near)), handle(slot(view, Ow)), handle(slot(view, S)),
                handle(glass.layer(view, Light)), handle(glass.layer(view, Display)), handle(glass.layer(view, GlassNear)), 0, 0, 0, 0,
                std::bit_cast<float>(c.height << 16 | c.width), std::bit_cast<float>(flags), range};
      if (!view) {
        p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
        p.each_ow = handle(glass.shared(EachOw)), p.each_s = handle(glass.shared(EachS));
        if (overlays < 2) p.ow = address(SlotRef::input(Overlay, 0, regions::OverlayPixels)), p.s = address(SlotRef::input(Overlay, 0, regions::OverlayTiles));
      }
      e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  if (pass == GlassResolve) {
    glass_step::record_resolve(c, *e, glass_pipelines(), view, pixels, address(SlotRef::own(glass.shared(Layers))) + view * kRef);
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
    MotionPush p{address(SlotRef::own(slot(0, Motions))), width, height, part(0, steps).scale, tolerance(c.height), address(SlotRef::own(Opened)) + 32,
                       0, 0, 0, 0, 0, 0, handle(slot(0, Color)), handle(slot(0, Depth)), handle(UnderOw), one ? 0 : handle(UnderS), handle(UnderMotion), handle(UnderNear)};
    p.range = range;
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    e->dispatchIndirect(c.pipelines[one ? CsUnderOne : CsUnder], &p, sizeof p, use(SlotRef::own(Opened)), 16);
    e->end();
    return;
  }
  const auto fold = [&](FoldSlot s) { return fold_slot(member, overlays > 1, s); };
  if (pass == NamePixels) {
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + kPixelsRef;
    p.ow = handle(fold(FoldPixels)), p.s = one ? 0 : handle(fold(FoldPixelsS));
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    e->end();
    return;
  }
  if (pass == StoreLight) {
    WholePush p{address(SlotRef::own(fold(FoldLight))) + 32, width, height, glassy, 0, handle(slot(0, Color)), 0, 0, 0, handle(fold(FoldPixels)), one ? 0 : handle(fold(FoldPixelsS))};
    if (glassy) p.near = handle(glass.layer(0, GlassNear)), p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = one ? 0 : handle(glass.shared(SharpS));
    e->dispatchIndirect(c.pipelines[fold_pipeline(member, one ? CsLightOne : CsLight)], &p, sizeof p, use(SlotRef::own(fold(FoldLight))), 16);
    e->end();
    return;
  }
  if (pass == StoreWhole) {
    const U tiles_of = fold(FoldWhole);
    MotionPush p{address(SlotRef::own(slot(0, Motions))), width, height, part(0, steps).scale, tolerance(c.height), address(SlotRef::own(tiles_of)) + 32,
                 0, 0, 0, 0, 0, 0, handle(slot(0, Color)), handle(slot(0, Depth)), handle(slot(0, Ow)), one ? 0 : handle(slot(0, S))};
    p.range = range;
    p.motion = handle(slot(0, Motion)), p.near = handle(slot(0, Near));
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    auto* kernel = c.pipelines[one ? CsUnderOne : CsUnder];
    e->dispatchIndirect(kernel, &p, sizeof p, use(SlotRef::own(tiles_of)), 16);
    e->end();
    return;
  }
  if (pass == FoldAll || pass == FoldStill || pass == FoldOne || pass == Codes || pass == LeanLight || pass == LeanLook || pass == LeanCodes) {
    const U n = tiles(width) * tiles(height);
    const Trial& t = trial();
    const bool still = pass == FoldAll || pass == FoldStill || pass == LeanLight, moved = pass == FoldAll || pass == FoldOne || pass == LeanLight;
    const bool coded = pass != LeanLight && pass != LeanLook, codes = pass == Codes || pass == LeanCodes;
    FoldPush p;
    p.tables = address(SlotRef::own(Tables)), p.params = address(SlotRef::own(Values)), p.queue = address(SlotRef::own(Queue)), p.kinds = address(SlotRef::own(Kinds));
    p.flags = f.view() << 8 | 1 | U(t.show) << 18;
    Address* to = p.more;  // as its fields follow each other there
    if (coded) *to++ = address(SlotRef::output(graph::Port::Main, SlotRef::kAll, 1)), *to++ = address(SlotRef::own(fold(FoldCells)));
    if (pass != LeanLook) {
      *to++ = moved ? address(SlotRef::own(slot(0, Motions))) : 0;
      *to++ = c.device.samplerHandle({});
      *to++ = still || moved ? handle(slot(0, Color)) : 0;
      *to++ = codes ? handle(fold(FoldPicture)) : moved || t.all ? handle(fold(FoldPixels)) : 0;
      *to++ = (moved || (t.all && !codes)) && !one ? handle(fold(FoldPixelsS)) : 0;
      *to++ = moved ? handle(slot(0, Depth)) : 0;
    }
    if (t.lean > 1 && !coded) *to++ = handle(fold(FoldMean)), *to++ = handle(fold(FoldMeanS));
    if (!coded && (t.lean == 1 || pass == LeanLook)) *to++ = handle(fold(FoldPicture));
    if (!codes) p.overlays = address(SlotRef::own(Refs)) + (kViews + 1) * kRef;
    if (moved || (t.all && !codes)) p.fits = address(SlotRef::own(Own)) + Address(n) * kViews * 2 * kList;
    const bool banded = pass != Codes && t.lean && t.bands;
    const auto go = [&](U queue, U kernel) {
      const bool part = banded && queue < 2;
      if (banded && !part && view) return;  // the few others all at once
      p.which = queue | (part ? view << 8 : 0);
      e->dispatchIndirect(c.pipelines[fold_pipeline(member, FoldPipeline(kernel))], &p, U(reinterpret_cast<std::byte*>(to) - reinterpret_cast<std::byte*>(&p)), use(SlotRef::own(Queue)),
                          part ? Address(4 * kKinds + kKinds * n + 4 * (queue * t.bands + view)) * 4 : 16 * queue);
    };
    if (still || moved) {
      const U set = (pass != LeanLight ? CsFold : t.lean == 1 ? CsPicture : CsMean) + (one ? 0 : kFoldKernels);
      if (still) go(0, set + (t.all ? One + 3 : U(Still))), go(7, set + StillOver);
      if (moved) go(1, set + One + t.lookup), go(8, set + OneOver), go(9, set + One + 3), go(13, set + OneOff);
    }
    if (pass == LeanLook || pass == LeanCodes)
      for (U queue : {0u, 1u, 7u, 8u, 9u, 13u}) go(queue, pass == LeanCodes ? U(CsFoldCodes) : one ? CsLook : CsLookTwo);
    if (pass == Codes)
      for (U queue : {10u, 12u, 2u, 5u, 11u, 3u, 6u})
        if (glassy || queue % 8 == 2 || queue == 5 || queue == 12) go(queue, CsFoldCodes);
    e->end();
    return;
  }
  if (pass == ViewUnder) {
    const Part q = part(0, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + kViews * kRef;
    p.ow = handle(UnderOw), p.s = handle(UnderS), p.motion = handle(UnderMotion), p.near = handle(UnderNear);
    p.at = q.at, p.from = q.begin, p.until = q.end;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    e->end();
    return;
  }
  if (pass == Views) {
    const Part q = part(view, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + view * kRef;
    p.ow = handle(slot(view, Ow)), p.s = handle(slot(view, S)), p.motion = handle(slot(view, Motion)), p.near = handle(slot(view, Near));
    if (!view) p.raster = handle(slot(view, Color));
    if (member.glass) {
      p.glass = handle(glass.layer(view, Light)), p.display = handle(glass.layer(view, Display));
      p.glass_near = handle(glass.layer(view, GlassNear)), p.glass_motion = handle(glass.layer(view, GlassMotion));
    }
    if (member.glass && !view) {
      p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
      p.each_ow = handle(glass.shared(EachOw)), p.each_s = handle(glass.shared(EachS));
    }
    p.at = q.at, p.from = q.begin, p.until = q.end;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    for (U k = 0; !view && (overlays > 1 || member.fold) && k < overlays; ++k) {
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
    for (U layer = 0; layer < (glassy ? 2 : 1); ++layer) p.which = layer * 2 + view, go();
  };
  if (pass == Sweep || pass == Clear || pass == Again) p.over += 16 * view;
  switch (pass) {
    case Sweep: each([&] { e->dispatch(c.pipelines[CsSweep], &p, sizeof p, (n + 63) / 64); }); break;
    case Clear: each([&] { e->dispatchIndirect(c.pipelines[CsClear], &p, sizeof p, use(SlotRef::own(Over)), 16 * view); }); break;
    case Again: each([&] { e->dispatchIndirect(c.pipelines[CsAgain], &p, sizeof p, use(SlotRef::own(Over)), 16 * view); }); break;
    case Distinct: each([&] { trial().serial ? e->dispatch(c.pipelines[CsLists], &p, sizeof p, (2 * n + 63) / 64) : e->dispatch(c.pipelines[CsLists], &p, sizeof p, n, 2); }); break;
    case Need:
      p.given = address(SlotRef::own(Second));
      if (member.fold) p.which = U(trial().general) | U(trial().all) << 1 | U(trial().fitted) << 2, p.overlays = address(SlotRef::own(Refs)) + (kViews + 1) * kRef, p.counts = address(SlotRef::own(fold(FoldWhole))), p.varied = address(SlotRef::own(fold(FoldLight)));
      else p.which = trial().unsorted;
      e->dispatch(c.pipelines[member.fold ? fold_pipeline(member, CsNeedFold) : U(CsNeed)], &p, sizeof p, (n + 63) / 64);
      break;
    case Sort:
      if (member.fold) p.which = U(trial().general) | U(trial().laden) << 1 | (trial().lean ? trial().bands << 8 | (trial().bands ? (tiles(height) + trial().bands - 1) / trial().bands : 0) << 16 : 0);
      e->dispatch(c.pipelines[member.fold ? fold_pipeline(member, CsKindsFold) : U(CsKinds)], &p, sizeof p, (n + 63) / 64);
      break;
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
      p.picture = e->handle(use(member.fold ? SlotRef::own(fold(FoldPicture)) : SlotRef::output()));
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
      if (member.fold) {
        const auto go = [&](U queue, U kernel) { e->dispatchIndirect(c.pipelines[kernel], &p, sizeof p, use(SlotRef::own(Queue)), 16 * queue); };
        go(10, fold_pipeline(member, one ? CsBareGeneralOne : CsBareGeneral)), go(12, fold_pipeline(member, one ? CsBareBothOne : CsBareBoth));
        go(kGeneral, CsStill + kGeneral + (one ? CsOne : 0)), go(5, fold_pipeline(member, one ? CsPlainBothOne : CsPlainBoth));
        if (glassy) go(11, fold_pipeline(member, one ? CsBareGlassOne : CsBareGlass)), go(3, CsStill + 3 + (one ? CsOne : 0)), go(6, fold_pipeline(member, one ? CsStillGlassOne : CsStillGlass));
        break;
      }
      for (U k = 0; k < (glassy ? kShades : kGeneral + 1); ++k)
        e->dispatchIndirect(c.pipelines[CsStill + k + (one ? CsOne : 0)], &p, sizeof p, use(SlotRef::own(Queue)), 16 * k);
      break;
    default: break;
  }
  e->end();
}

Executable executable(const Member&, U most);

bool fits(const FitContext& c) {
  return c.within("a draw, a surface or an extent that the shutter's lookup does not take",
                  shutter_draws(*regions::FrameContext::from(c.frame).description, c.width, c.height) ? 0 : 1, 0);
}

}  // namespace

namespace shutter_step {
bool one_light(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  const auto display = [](const auto& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; };
  if (std::getenv("PLD_TWO_LIGHTS")) return false;
  return std::ranges::none_of(s.draws, display) && std::ranges::none_of(s.cards, display);
}
bool display_glass(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  const auto display = [](const auto& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; };
  return std::ranges::any_of(s.cards, display) || std::ranges::any_of(s.draws, [&](const scene::Draw3& d) { return d.translucent && display(d); });
}
bool changes(const scene::Draw3& d) {
  if (d.kind != scene::Draw3::Kind::Kernel) return false;
  const auto& k = d.kernel;
  for (std::size_t i = k.leaf_count; i < k.params.size(); ++i)
    if (std::memcmp(&k.params[i], &k.params[i - k.leaf_count], sizeof k.params[i])) return true;
  return false;
}
const scene::CameraStep& camera_of(const void* frame, U step) {
  const auto& cameras = regions::FrameContext::from(frame).description->view->steps;
  return cameras[std::min<std::size_t>(step, cameras.size() - 1)];
}
float depth_range(const void* frame, U step) {
  const auto& c = camera_of(frame, step);
  if (c.projection == schema::Projection::Perspective) return 0;
  return c.near > 0 ? std::clamp((c.far - c.near) / c.near, 1.f, 1e4f) : 1e4f;
}
Params params_of(const void* frame, U width, U height, U steps, U fits) {
  const auto& f = regions::FrameContext::from(frame);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  Params p{width, height, tiles(width), tiles(height), 5 * scale, tolerance(f.height()), kMost, 4, kViews, 0, fits, (width - f.width()) / 2, 2 * scale, 0, {}, {}};
  const auto& eye = camera_of(frame, part(0, steps).step);
  if (eye.projection == schema::Projection::Perspective) p.far = eye.near / (eye.far - eye.near);  // prepare.cpp's projection
  for (U v = 0; v < kViews; ++v) {
    const U step = part(v, steps).step;
    std::ranges::copy(raster_depth(camera_of(frame, step)), p.depth + 2 * v);
    p.range[v] = depth_range(frame, step);
  }
  return p;
}
Address motion_bytes(const ShutterData& s, U view) {
  return std::max<Address>(1, s.motions[view].size()) * sizeof(DrawMotion) + s.ends[view].size() * sizeof(DrawEnds);
}
void put_motions(const ShutterData& s, U view, std::span<std::byte> to) {
  const auto &motions = s.motions[view];
  const auto &ends = s.ends[view];
  if (!motions.empty()) std::memcpy(to.data(), motions.data(), motions.size() * sizeof(DrawMotion));
  if (!ends.empty()) std::memcpy(to.data() + motions.size() * sizeof(DrawMotion), ends.data(), ends.size() * sizeof(DrawEnds));
}
void shape_uses(PassTemplate& p, const NodeShape& node) {
  const auto& surfaces = node.inputs[Surfaces];
  for (U e = 0; e < surfaces.size(); ++e)
    if (surfaces[e].first_same == e) p.uses.push_back({SlotRef::input(Surfaces, std::int32_t(e)), Read, gpu::kStageVertex});
}
gpu::RenderPipelineDesc shape_pipeline() {
  auto p = raster_step::pipeline("shutter.shape");
  p.module = shaders::view_shape(), p.vertex = "vsShape", p.fragment = "fsShape";
  return p;
}
void record_shapes(RecordContext& c, gpu::Pipeline* pipeline, U view, U steps, U width, U height, bool translucent, U under) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& s = *f.producers.shutter;
  const auto& data = *f.producers.view;
  const gpu::Attachment targets[] = {{.use = 0}, {.use = 1, .store = false}};
  const bool any = std::ranges::any_of(s.changing, [&](U draw) { return f.description->scene3->draws[draw].translucent == translucent; });
  auto* e = c.list.render(c.pass, targets, s.changing.empty() ? gpu::RenderArea{} : gpu::RenderArea{0, 0, width, height});
  if (!e) return;
  const auto& list = c.nodes.front()->inputs.at(Surfaces);
  const Part p = part(view, steps);
  const Address nearest = under ? e->handle(c.uses.back()[0]) : 0;
  for (std::size_t i = 0; any && i < s.changing.size(); ++i) {
    const U draw = s.changing[i];
    if (f.description->scene3->draws[draw].translucent != translucent) continue;
    const auto* surface = data.view3d.surface(draw);
    std::size_t same = 0;
    while (list[same].node != list[surface->group].node) ++same;
    const Address streams = e->address(Named{c}.use(SlotRef::input(Surfaces, std::int32_t(same))));
    const ShapePush push{e->address(c.uses[3][0]) + draw * sizeof(DrawRecord), e->address(c.uses[2][0]) + s.motions[view].size() * sizeof(DrawMotion) + i * sizeof(DrawEnds),
                         streams + surface->vertices(p.step), streams + surface->vertices(p.from), streams + surface->vertices(p.to),
                         streams + surface->triangles(p.step), p.scale, draw_code(draw),
                         data.view3d.double_sided[draw] ? 0u : 1u + data.view3d.mirrored(p.step, draw), under, under == 1 ? nearest : 0, under == 2 ? nearest : 0};
    e->draw(pipeline, &push, sizeof push, surface->indices());
  }
  e->end();
}
}  // namespace shutter_step

bool shutter_draws(const scene::FrameDescription& d, U width, U height) {
  if (!d.scene3 || !d.view || !width || !height || d.scene3->draws.size() + d.scene3->cards.size() > kCodedDraws) return false;
  const U margin = most_margin(height);
  // Each sample of a pixel with glass has a texel of its own under overlays that differ.
  if (d.overlay.size() > 1 && 2 * (std::max(width, height) + 2 * margin) > 16384) return false;
  // Every pixel may be listed then, 256 to a group of one dispatch.
  if (d.overlay.size() > 1 && Address(width) * height > Address(65535) * 256) return false;
  if (width > 32768 || height > 32768 || Address(tiles(width + 2 * margin)) * tiles(height + 2 * margin) > 65535) return false;
  return true;
}

ShutterData::ShutterData(std::shared_ptr<const FrameData> data, bool wide) : view(std::move(data)) {
  const auto& f = *view;
  const auto& v = f.view3d;
  double longest = 0;
  bool unknown = false;
  const auto still = [](const DrawMotion& m) { return std::ranges::all_of(std::as_bytes(std::span(&m, 1)), [](std::byte b) { return b == std::byte{}; }); };
  for (U k = 0; k < kViews; ++k) {
    const Part p = part(k, v.steps3d);
    motions[k] = prepare_motion(*f.source, f.width, f.height, p.step, p.from, p.to);
    for (const auto* draws : {&v.opaque, &v.translucent})
      for (U draw : *draws) {
        const auto& m = motions[k][draw];
        if (still(m) && !changes(f.source->scene3->draws[draw])) continue;
        if (v.surface(draw)) unknown = true;
        else longest = std::max(longest, longest_motion(f.mesh(draw).bounds, v.records[std::size_t(p.step) * v.record_count + draw].mvp, m, p.scale, f.width, f.height));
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
      longest = std::max(longest, longest_motion(box, v.records[std::size_t(p.step) * v.record_count + card.draw].mvp, m, p.scale, f.width, f.height));
    }
  }
  // A view stands for as long before its instant as after it. Two px more, for the reads between pixels.
  margin = std::min(most_margin(f.height), tiles(U(std::min(longest / 2 + 2, 65535.))) * kTile);
  if (unknown) margin = std::max(margin, usual_margin(f.height));
  if (wide) margin = margin <= usual_margin(f.height) ? usual_margin(f.height) : most_margin(f.height);
  // The same motions where the frame begins `margin` px in: with x = x' - margin, and all of it moved by as much.
  for (auto& view_motions : motions)
    for (auto& m : view_motions)
      for (auto& e : m.end) {
        for (int row : {0, 1})
          for (int k = 0; k < 4; ++k) e[row][k] = float(double(e[row][k]) + double(margin) * e[2][k]);
        for (auto& row : e) row[3] = float(double(row[3]) - double(margin) * (double(row[0]) + row[1]));
      }
  for (U draw = 0; draw < f.source->scene3->draws.size(); ++draw)
    if (v.surface(draw) && changes(f.source->scene3->draws[draw])) changing.push_back(draw);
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

namespace {
Executable executable(const Member& member, U most) {
  const auto raster = shaders::view_coded(), motion = shaders::view_motion(), lookup = regions::shaders::shutter(), lookup_one = regions::shaders::shutter_one();
  const auto below = shaders::view_under(), open = shaders::view_open();
  Executable x;
  x.modules = {raster, motion, below, open, lookup, lookup_one};
  auto draw = raster_step::pipeline("shutter.view");
  draw.module = raster;
  x.pipelines = {draw, gpu::ComputePipelineDesc{motion, "csMotion", "shutter.motion"}, gpu::ComputePipelineDesc{motion, "csMotionOne", "shutter.motion.one"}};
  auto again = raster_step::under_pipeline("shutter.under"), opened = raster_step::open_pipeline("shutter.open");
  again.module = below, opened.module = open;
  x.pipelines.insert(x.pipelines.end(), {again, opened, gpu::ComputePipelineDesc{motion, "csUnder", "shutter.under.motion"},
                                         gpu::ComputePipelineDesc{motion, "csUnderOne", "shutter.under.motion.one"}});
  for (std::string entry : kKernels) {
    if (entry == "csLists" && trial().serial) entry = "csListsSerial";
    x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, "shutter." + entry});
  }
  for (const char* entry : std::span(kKernels).last(CsOne))
    x.pipelines.push_back(gpu::ComputePipelineDesc{lookup_one, entry, std::string("shutter.one.") + entry});
  if (member.glass) {
    for (const char* entry : {"csMotionGlass", "csMotionGlassOne", "csGlassMotion"})
      x.pipelines.push_back(gpu::ComputePipelineDesc{motion, entry, std::string("shutter.") + entry});
    x.pipelines.push_back(shape_pipeline());
    x.modules.push_back(shaders::view_shape());
    std::ranges::copy(glass_step::pipelines(), std::back_inserter(x.pipelines));
    std::ranges::copy(glass_step::modules(), std::back_inserter(x.modules));
    if (x.pipelines.size() != overlays_pipeline(true)) throw std::logic_error("register_shutter: the pipelines' numbers");
    x.judge = [](U point, std::span<const std::span<const std::byte>> words) {
      if (point) return loop::judge_row_cells(point, words);
      return glass_step::judge(kViews, words.empty() ? std::span<const std::byte>{} : words[0]);
    };
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, "csOverlays", "shutter.csOverlays"});
  x.pipelines.push_back(raster_step::cut(draw)), x.pipelines.push_back(raster_step::cut(again));
  if (member.fold) {
    const auto folds = regions::shaders::shutter_fold();
    x.modules.push_back(folds);
    for (const char* entry : {"csTiles", "csTilesOne", "csTilesGlass", "csTilesGlassOne", "csWhole", "csWholeOne"}) x.pipelines.push_back(gpu::ComputePipelineDesc{motion, entry, std::string("fold.") + entry});
    for (const char* entry : {"csNeedFold", "csKindsFold", "csPlainBoth", "csStillGlass"}) x.pipelines.push_back(gpu::ComputePipelineDesc{lookup, entry, std::string("fold.") + entry});
    for (const char* entry : {"csPlainBoth", "csStillGlass"}) x.pipelines.push_back(gpu::ComputePipelineDesc{lookup_one, entry, std::string("fold.one.") + entry});
    const auto bare = regions::shaders::shutter_bare(), bare_one = regions::shaders::shutter_one_bare();
    x.modules.insert(x.modules.end(), {bare, bare_one});
    for (const auto& m : {bare, bare_one})
      for (const char* entry : {"csBareGeneral", "csBareGlass", "csBareBoth"}) x.pipelines.push_back(gpu::ComputePipelineDesc{m, entry, std::string(m == bare ? "fold." : "fold.one.") + entry});
    x.pipelines.push_back(gpu::ComputePipelineDesc{folds, "csFoldCodes", "fold.csFoldCodes"});
    const auto kernels = [&](const std::shared_ptr<const gpu::ShaderModule>& m, const char* of) {
      for (const char* two : {"", "Two"})
        for (const char* entry : kFolds) x.pipelines.push_back(gpu::ComputePipelineDesc{m, std::string(entry) + two, std::string(of) + entry + two});
    };
    kernels(folds, "fold.");
    if (trial().lean) {
      const auto picture = regions::shaders::shutter_fold_picture(), light = regions::shaders::shutter_fold_light(), look = regions::shaders::shutter_fold_look();
      x.modules.insert(x.modules.end(), {picture, light, look});
      kernels(picture, "lean.picture."), kernels(light, "lean.light.");
      for (const char* entry : {"csFoldLook", "csFoldLookTwo"}) x.pipelines.push_back(gpu::ComputePipelineDesc{look, entry, std::string("lean.") + entry});
    }
  }
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [most, member](const CpuContext& c) { upload(c, most, member); };
  x.record = [member, orders = std::array{order(member, false), order(member, true)}](RecordContext& c) {
    record(c, member, orders[c.nodes.front()->inputs[Overlay].size() > 1]);
  };
  x.fits = [glass = member.glass](const FitContext& c) {
    return fits(c) && (glass || (raster_step::fits(c) && c.within("surfaces that change shape", std::ranges::count_if(regions::FrameContext::from(c.frame).description->scene3->draws, changes), 0)));
  };
  if (member.fold && !member.glass) x.judge = loop::judge_row_cells;
  return x;
}
}  // namespace

void register_shutter_fold(Registry& r) {
  if (!r.kind(kShutter) || !r.kind(output_kind_id(OutputKind::Surface))) return;
  for (const bool glass : {false, true}) for (const bool host : {false, true}) {
    const Member member{true, glass, true, host};
    const auto to = host ? OutputKind::Nv12 : OutputKind::Surface;
    if (!r.kind(output_kind_id(to))) continue;
    FusedForm f;
    f.id = std::string(glass ? "shutter.fold" : "shutter.fold.opaque") + (host ? ".host" : "");
    f.chain = {{kShutter, "shutter.lookup", 0, 0, {}, glass ? "shutter.lookup" : "shutter.lookup.opaque"},
               {output_kind_id(to), host ? loop::output_implementation(to) : loop::kLinearSurfaceImplementation, 0, 0}};
    f.classes = {gpu::DeviceClass::VulkanCore};
    f.exec = executable(member, 64);
    if (std::string error; !r.add_fused(std::move(f), &error)) throw std::logic_error("register_shutter_fold: " + error);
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

  exprnodes::ensure_streams_form(r), regions::add_package_picture(r);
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
    i.forms = {regions::kPackagePicture, "", {std::vector<std::string>{exprnodes::kForm}, {regions::kOverlay, regions::kOverlayTiled}}};
    i.exec = executable(member, most);
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {"shutter.lookup"}, &error));
}

}  // namespace palladion::render::view3d
