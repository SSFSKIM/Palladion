#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/copies.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/layer.h"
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
#include "codes_step.h"
#include "images_step.h"
#include "lines_step.h"
#include "moment_step.h"
#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

static_assert(sizeof(MotionPush) == shaders::push::view_motion::g::size && sizeof(MotionPush) <= gpu::kPushBytes);
static_assert(sizeof(GlassPush) == shaders::push::view_motion::layer::size);
static_assert(sizeof(PosedPush) == shaders::push::view_motion_posed::g::size && sizeof(PosedPush) <= gpu::kPushBytes);
static_assert(sizeof(PosedGlassPush) == shaders::push::view_motion_posed::layer::size);
struct FinishPush {
  Address tiles;
  U width, height;
  Address near, ow, s, sharp_ow, sharp_s;
};
static_assert(sizeof(FinishPush) == shaders::push::view_motion::finish::size);
static_assert(sizeof(ShapePush) == shaders::push::view_shape::g::size);
struct ShapeCopiesPush {
  Address ends, chunks, meshes, now, from, to;
  U first, bits;
  float scale;
  U under;
  float ahead = 0;
  U none = 0;
  Address nearest = 0, given = 0;
};
static_assert(sizeof(ShapeCopiesPush) == shaders::push::view_shape_copies::g::size);

// regions/shutter.slang's.
constexpr Address kRef = 112;
static_assert(sizeof(Push) == regions::shaders::push::shutter::g::size && sizeof(Push) <= gpu::kPushBytes);
struct RefPush {
  Address to = 0;
  Address ow = 0, s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, display = 0, raster = 0, sharp_ow = 0, sharp_s = 0;
  float at = 0, from = 0, until = 0, none = 0;
  Address samples = 0, more = 0;
};
static_assert(sizeof(RefPush) == regions::shaders::push::shutter::ref::size);
static_assert(sizeof(OverlayPush) == regions::shaders::push::shutter::put::size);
enum Param : U { Background, FrameSize, Look, View, Scene, Steps };
enum Port : U { Surfaces, Overlay, Pictures };
// Each view's own, twice; then the lookup's.
enum ViewSlot : U { Uniforms, Records, Motions, Ow, S, Motion, Near, Color, Depth, kViewSlots };
enum Slot : U { Tables = kViews * kViewSlots, Values, Refs, Own, Counts, Over, Given, Lists, Kinds, Queue, Second, Meshes, kSlots,
                Opened = kSlots, Hidden, UnderOw, UnderS, UnderMotion, UnderNear, kUnderSlots };
constexpr U slot(U view, ViewSlot s) { return view * kViewSlots + s; }
// One view in the middle has no second one, and no layer under the first. Two of the second one's places it has a use for: what
// each pixel shows, as shutter_pose.slang asks for it, and where something bends fsShapeWays' depths and the ways pixel by pixel
// (poses.slang). The others are absent.
constexpr U kShown = slot(1, Near), kShapeDeep = slot(1, Color), kWays = slot(1, Records);
// With transparent surfaces or cards, after all of those: each view's layer of them, twice; the first view's pixels that
// have them, as a frame of one step has them, and in the tiles listed last the others too; the tiles that have some; the
// motion of what changes its shape; then glass_step's own slots. What a frame has nothing for is one pixel or tile large.
enum GlassSlot : U { Light, Display, GlassNear, GlassMotion, kGlassSlots };
constexpr U kShared = kViews * kGlassSlots;
enum GlassShared : U { SharpOw = kShared, SharpS, Layers, Seen, Samples, Shapes, ShapeDepth, ShapeMeshes, Finished, kGlassFirst };
struct Glass {
  U base;
  U layer(U view, GlassSlot s) const { return base + view * kGlassSlots + s; }
  U shared(GlassShared s) const { return base + s; }
  glass_step::Own own(U view) const { return {base + kGlassFirst, slot(view, Uniforms), slot(view, Records), slot(view, Color), slot(view, Depth), Meshes}; }
  U end() const { return base + kGlassFirst + glass_step::kSlots; }
};
Glass glass_of(bool under) { return {under ? U(kUnderSlots) : U(kSlots)}; }
enum Pass : U { Raster, ClearHeads, InitPools, ClearSeen, ClearSamples, ClearGlass, ClearDisplay, BuildGlass, BlendFilms, ShapesOf, MotionOf, GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass, ReportGlass,
                Views, ClearCounts, ClearOver, ClearKinds, ClearQueue, ClearOwn, Sweep, Clear, Again, Distinct,
                // Which tiles the second view is drawn in, and nothing in the others.
                ClearSecond, ClearFinished, Need, Finish, ClearView, ClearViewS, Sort, ClearVaried, Shade, ShadeOver,
                // The layer under the nearest surfaces, over the samples that the still tiles have been copied from.
                RasterUnder, ShapesUnder, MotionUnder, ViewUnder, ShadeHidden, ClearOpened, ClearHidden, Codes,
                // The cards read as pictures (moment_step.h).
                CardAddresses, ClearBins, CardBins, ClearRanks, CardRanks, ClearCards, CardTiles, CardLight, CardRanksUnder,
                // The lines (lines_step.h).
                LinesLight, LinesShown, LinesRefs };
struct Member {
  ShutterOptions with;
  bool glass = false;
  bool middle = false;  // from one view there; else from two
  U views() const { return middle ? 1 : kViews; }
  U bits = 0;  // of an encoder's samples, which its form writes in the picture's place (codes_step.h); 0 for the node itself
};
/// A member with one view has no layer under it, and doesn't read cards at each moment.
Member member_of(ShutterOptions with, bool glass, bool middle, U bits = 0) {
  if (middle) with.under = with.cards = false;
  return {with, glass, middle, bits};
}
const char* id_of(const Member& m) {
  return m.middle ? (m.glass ? kShutterMiddle : "shutter.middle.opaque") : m.glass ? "shutter.lookup" : "shutter.lookup.opaque";
}
// The group's members: of kOneView's those with two views too, for the frames that one view doesn't draw.
const char* id_of(const Member& m, bool one) {
  return one && !m.middle ? m.glass ? "shutter.middle.two" : "shutter.middle.two.opaque" : id_of(m);
}
// After those the pixels that are drawn once more: where the steps' overlays differ, or a pixel's places.
U varied_slot(const Member& m) { return m.glass ? glass_of(m.with.under).end() : glass_of(m.with.under).base; }
U codes_slots(const Member& m) { return varied_slot(m) + 1; }
// With cards read as pictures, after all others: moment_step's.
U cards_slot(const Member& m) { return codes_slots(m) + (m.bits ? codes_step::kSlots : 0); }
// And then lines_step's.
U lines_slot(const Member& m, bool cards) { return cards_slot(m) + (cards ? moment_step::kSlots : 0); }
struct Placed {
  Pass pass;
  U view = 0;
};
// The passes in their order: all of the first view, and by what it shows the second one in the tiles where it is wanted.
std::vector<Placed> order(const Member& m, bool cards, bool lines) {
  std::vector<Placed> out;
  if (cards) for (Pass p : {CardAddresses, ClearBins, CardBins}) out.push_back({p});
  for (Pass p : {ClearCounts, ClearOver, ClearKinds, ClearQueue, ClearOwn, ClearSecond})
    if (!m.middle || (p != ClearOwn && p != ClearSecond)) out.push_back({p});  // every tile of the one view is written
  if (m.glass) out.push_back({ClearFinished});
  for (U v = 0; v < m.views(); ++v) {
    if (v == 1) for (Pass p : {ClearView, ClearViewS}) out.push_back({p, v});
    out.push_back({Raster, v});
    if (m.glass) {
      out.push_back({ClearHeads, v});
      if (v == 0) out.push_back({InitPools, v});
      if (v == 0) out.push_back({ClearSamples, v});
      for (Pass p : {ClearSeen, ClearGlass, ClearDisplay, BuildGlass, BlendFilms, ShapesOf}) out.push_back({p, v});
    }
    out.push_back({MotionOf, v});
    if (m.glass)
      for (Pass p : {GlassArguments, GlassLayers, GlassResolve, ShapesOfGlass, MotionOfGlass}) out.push_back({p, v});
    if (cards && v == 1) out.push_back({ClearRanks, v});
    if (cards) out.push_back({CardRanks, v});
    for (Pass p : {Views, Sweep, Clear, Again, Distinct}) out.push_back({p, v});
    if (v == 0) out.push_back({Need});
    if (v == 0 && m.glass) out.push_back({Finish});
  }
  if (m.glass) out.push_back({ReportGlass});
  if (cards) for (Pass p : {ClearCards, CardTiles, CardLight}) out.push_back({p});
  out.push_back({Sort});
  if (lines) for (Pass p : {LinesLight, LinesShown, LinesRefs}) out.push_back({p});
  if (m.with.under) for (Pass p : {ClearOpened, ClearHidden}) out.push_back({p});  // what the picture's kernels count in
  for (Pass p : {ClearVaried, Shade, ShadeOver}) out.push_back({p});  // while the first view's raster has its samples
  if (m.with.under)
    for (Pass p : {RasterUnder, ShapesUnder, MotionUnder, CardRanksUnder, ViewUnder, ShadeHidden})
      if ((p != ShapesUnder || m.glass) && (p != CardRanksUnder || cards)) out.push_back({p});
  if (m.bits) out.push_back({Codes});
  return out;
}

constexpr U kForms = 3;  // by the lights
enum Pipeline : U { DrawView, DrawCutView, DrawUnder, DrawCutUnder, DrawOpen, CsMotion, CsUnder = CsMotion + kForms, CsRefs = CsUnder + kForms, CsOverlays, Tiles,
                    Kernels = Tiles + tile_sort::kPipelines /* one for each kind, by the lights and then for bare tiles */,
                    CsHidden = Kernels + 2 * kForms * tile_sort::kBoth, CsHiddenGlass, CsOver, CsOverGlass, CsPlaces, CsPlacesGlass, kRest,
                    // Once more for each of the lights alone; then the glass member's.
                    CsMotionGlass = CsHidden + kForms * (kRest - CsHidden), CsGlassMotion = CsMotionGlass + kForms, CsFinish, CsFinishOne, DrawShape, DrawShapeCopies, GlassStep };
constexpr const char* kPixelKernels[] = {"csHidden", "csHiddenGlass", "csOver", "csOverGlass", "csPlaces", "csPlacesGlass"};
constexpr U kPixels = std::size(kPixelKernels);
static_assert(kPixels == kRest - CsHidden);
// Behind all of these.
U codes_pipelines(const Member& m) {
  static const U glass = U(glass_step::pipelines().size());
  return m.glass ? GlassStep + glass : U(CsMotionGlass);
}
// Behind those, where a frame's cards are read as pictures: moment_step's, then these.
enum CardPipeline : U { CsCards = moment_step::kPipelines, CsCovered, CsAmong, CsAmongStill, CsHiddenCards, CsOverCards, kOneCards = CsOverCards + 1 - CsCovered /* to the one for the next of the lights */ };
// The kernels of three modules, one for each of the lights, and those again for frames in which some card leans.
constexpr const char* kCardKernels[] = {"csCovered", "csAmong", "csAmongStill", "csHiddenCards", "csOverCards"};
static_assert(std::size(kCardKernels) == kOneCards && CsAmong - CsCovered == tile_sort::kAmongCards - tile_sort::kCovered && CsAmongStill - CsCovered == tile_sort::kAmongStill - tile_sort::kCovered);
U card_pipelines(const Member& m) { return codes_pipelines(m) + (m.bits ? codes_step::pipelines(kForms) : 0); }
// Where the sorted tiles' passes have what they read and write.
tile_sort::Where tiles_at(const Member& m, std::optional<SlotRef> cards) {
  tile_sort::Where at{SlotRef::own(Values), SlotRef::own(Own), SlotRef::own(Lists), SlotRef::own(Counts), SlotRef::own(Given), SlotRef::own(Over),
                      SlotRef::own(Kinds), SlotRef::own(Queue), SlotRef::own(Second), {}, {}, SlotRef::own(Refs)};
  if (m.middle) at.second.reset(), at.posed = SlotRef::own(slot(0, Motions));
  if (m.glass) at.finished = SlotRef::own(glass_of(m.with.under).shared(Finished));
  at.cards = cards;
  return at;
}
tile_sort::Pass tiles_of(Pass p) {
  switch (p) {
    case Sweep: return tile_sort::Pass::Sweep;
    case Clear: return tile_sort::Pass::Clear;
    case Again: return tile_sort::Pass::Again;
    case Distinct: return tile_sort::Pass::Lists;
    case Need: return tile_sort::Pass::Need;
    default: return tile_sort::Pass::Kinds;
  }
}

// A painted surface's answer may be a colour as it is shown, as what is display-referred gives.
bool painted(const scene::Draw3& d) { return d.shader && d.shader->point == schema::ShaderPoint::PaintedSurface; }
bool some_painted(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& placed) { return placed.run->shaded && std::ranges::any_of(placed.run->draws, painted); });
}
// Whether films are blended into what is opaque: all of that is radiance, as they are.
bool blends_films(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  return !some_painted(s) && std::ranges::none_of(s.runs, [](const auto& placed) {
    return placed.run->display && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return !d.translucent && d.domain == schema::RadiometricDomain::DisplayReferred; });
  });
}
bool has_glass(const void* frame) {
  const auto& f = *regions::FrameContext::from(frame).producers.view;
  return !f.view3d.list->translucent().empty() || !f.view3d.glyphs.empty() || f.front_copies(false) || f.front_copies(true);
}
// draw_code.slang's: a normal half, as a float.
float draw_code(U draw) { return std::ldexp(1.f + float(draw % 1024) / 1024, int(draw / 1024) - 14); }
constexpr float kChanges = 1e30f;  // DrawMotion's mark (moves.slang)
constexpr U kSharpOne = 32;  // shutter.slang's

// How wide the margin may become: of one view twice what each of two has, for from the middle of the shutter all goes twice as far.
U widest_margin(U width, U height, bool middle) {
  const U one = most_margin(height), two = 2 * one;
  return middle && Address(tiles(width + 2 * two)) * tiles(height + 2 * two) <= 65535 ? two : one;
}
// The size that has room for a margin.
U room_of(U width, U height, U margin, bool middle) {
  return margin <= usual_margin(height) ? usual_margin(height) : margin <= most_margin(height) ? most_margin(height) : widest_margin(width, height, middle);
}
// The views' textures have one of two sizes, one view's of three, whatever the frame's margin is, so that a shot whose motion changes keeps
// taking the ones it has.
raster_step::Target target(U width, U height, U margin) {
  const U room = room_of(width, height, margin, true);
  return {width + 2 * room, height + 2 * room, margin};
}

using Point = std::array<double, 4>;  // clip space
struct Face {  // a side of a box, with the most corners that six cuts leave it
  std::array<Point, 12> at;
  int corners = 0;
  void add(const Point& p) { at[std::size_t(corners++)] = p; }
};
// The part of a face where `inside` is not negative; it is linear.
template <class F>
void cut(Face& face, F&& inside) {
  Face out;
  for (int i = 0; i < face.corners; ++i) {
    const Point &a = face.at[std::size_t(i)], &b = face.at[std::size_t((i + 1) % face.corners)];
    const double at = inside(a), bt = inside(b);
    if (at >= 0) out.add(a);
    if ((at < 0) != (bt < 0)) {
      Point p;
      for (std::size_t k = 0; k < 4; ++k) p[k] = a[k] + (b[k] - a[k]) * (at / (at - bt));
      out.add(p);
    }
  }
  face = out;
}
// Where rows of what is added, times w, have a point, from there.
std::array<double, 2> shift(const float (&dx)[4], const float (&dy)[4], const float (&dw)[4], double x, double y, double z) {
  const auto dot = [&](const float (&r)[4]) { return r[0] * x + r[1] * y + r[2] * z + r[3]; };
  const double w = dot(dw);
  return {(dot(dx) - x * w) / std::max(1 + w, 1e-3), (dot(dy) - y * w) / std::max(1 + w, 1e-3)};
}
// The longest way, in px along either side, that a draw has where a view with the widest margin shows the faces of its
// box: `way` says it of a place there. A box round the camera has things nearer than its faces; they are left out.
// Of a box round others that the near plane cuts, any: what is in it may be nearer than its faces are.
template <class Way>
double longest_way(const regions::Box& box, const float (&mvp)[16], U width, U height, U margin, const Way& way, bool round_others = false) {
  const double across = 1 + 2. * margin / width, down = 1 + 2. * margin / height;
  std::array<Point, 8> corner;
  for (std::size_t i = 0; i < 8; ++i)
    for (std::size_t k = 0; k < 4; ++k)
      corner[i][k] = double(mvp[k]) * (i & 1 ? box.hi : box.lo)[0] + double(mvp[4 + k]) * (i & 2 ? box.hi : box.lo)[1] +
                     double(mvp[8 + k]) * (i & 4 ? box.hi : box.lo)[2] + mvp[12 + k];
  // How far inside each side of the view a point is, the near plane's first.
  const auto inside = [&](const Point& p) {
    return std::array{p[3] - p[2], p[3] - 1e-6, across * p[3] - p[0], across * p[3] + p[0], down * p[3] - p[1], down * p[3] + p[1]};
  };
  double longest = 0;
  const auto take = [&](const Point& p) {
    longest = std::max(longest, way((p[0] / p[3] * .5 + .5) * width, (.5 - p[1] / p[3] * .5) * height, p[2] / p[3]));
  };
  // Most boxes lie wholly in the view, where the faces' corners are the box's, or wholly beyond one of its sides.
  std::array<int, 6> out{};
  for (const Point& p : corner) {
    const auto in = inside(p);
    for (std::size_t k = 0; k < 6; ++k) out[k] += in[k] < 0;
  }
  if (std::ranges::find(out, 8) != out.end()) return 0;
  if (round_others && (out[0] || out[1])) return INFINITY;
  if (out == std::array<int, 6>{}) {
    for (const Point& p : corner) take(p);
    return longest;
  }
  constexpr std::size_t kFaces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
  for (const auto& f : kFaces) {
    Face face;
    for (const std::size_t i : f) face.add(corner[i]);
    for (std::size_t k = 0; k < 6; ++k)
      if (out[k]) cut(face, [&](const Point& p) { return inside(p)[k]; });
    for (int i = 0; i < face.corners; ++i) take(face.at[std::size_t(i)]);
  }
  return longest;
}

// The boxes in the scene's space of what stands still, and round them the boxes of sixteen that follow one another, and of
// sixteen of those, up to one. All of it has one motion, and the longest way in a box is no shorter than in one within it: where a
// box asks for no wider margin than there is, nothing in it does (longest_way's round_others). A frame has thousands, and a few boxes answer for them.
class StillBoxes {
 public:
  void add(const regions::Box& own, const std::array<double, 12>& place) {  // columns of three
    regions::Box out{{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    for (int k = 0; k < 3; ++k) {
      double lo = place[std::size_t(9 + k)], hi = lo;
      for (int c = 0; c < 3; ++c) {
        const double a = place[std::size_t(3 * c + k)] * own.lo[c], b = place[std::size_t(3 * c + k)] * own.hi[c];
        lo += std::min(a, b), hi += std::max(a, b);
      }
      out.lo[k] = std::nextafter(float(lo), -INFINITY), out.hi[k] = std::nextafter(float(hi), INFINITY);
    }
    levels_.front().push_back(out);
  }
  void close() {
    while (levels_.back().size() > 1) {
      const std::vector<regions::Box>& below = levels_.back();
      std::vector<regions::Box> next;
      for (std::size_t i = 0; i < below.size(); ++i) {
        if (i % kTogether == 0) next.push_back(below[i]);
        for (int k = 0; k < 3; ++k) next.back().lo[k] = std::min(next.back().lo[k], below[i].lo[k]), next.back().hi[k] = std::max(next.back().hi[k], below[i].hi[k]);
      }
      levels_.push_back(std::move(next));
    }
  }
  // each(i) of those that no box round them answers for; wider(box) says whether one asks for more than there is.
  template <class Wider, class Each>
  void visit(const Wider& wider, const Each& each) const {
    if (!levels_.front().empty()) visit(levels_.size() - 1, 0, wider, each);
  }

 private:
  static constexpr std::size_t kTogether = 16;
  template <class Wider, class Each>
  void visit(std::size_t level, std::size_t i, const Wider& wider, const Each& each) const {
    if (!wider(levels_[level][i])) return;
    if (!level) return each(i);
    for (std::size_t k = i * kTogether; k < std::min((i + 1) * kTogether, levels_[level - 1].size()); ++k) visit(level - 1, k, wider, each);
  }
  std::vector<std::vector<regions::Box>> levels_{1};
};

constexpr Address kCardsAt = (kViews + 1) * kRef + kRefsEnd;  // shutter.slang's

std::string name_of(Pass p, U view) {
  const auto of = [&](const char* name) { return "shutter." + std::string(name) + std::to_string(view); };
  switch (p) {
    case Raster: return of("view");
    case ClearHeads: return of("glass.clear.heads");
    case InitPools: return "shutter.glass.pools";
    case ClearSeen: return of("glass.clear.tiles");
    case ClearSamples: return of("glass.clear.samples");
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
    case Views: return of("views");
    case ClearOwn: return "shutter.clear.own";
    case ClearSecond: return "shutter.clear.second";
    case Need: return "shutter.need";
    case ClearFinished: return "shutter.clear.finished";
    case Finish: return "shutter.finish";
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
    case Codes: return "shutter.codes";
    case CardAddresses: return "shutter.cards.addresses";
    case ClearBins: return "shutter.cards.clear";
    case CardBins: return "shutter.cards.bins";
    case ClearRanks: return of("cards.clear.ranks");
    case CardRanks: return of("cards.ranks");
    case ClearCards: return "shutter.cards.clear.tiles";
    case CardTiles: return "shutter.cards.tiles";
    case CardLight: return "shutter.cards.light";
    case CardRanksUnder: return "shutter.cards.ranks.under";
    case LinesLight:
    case LinesShown:
    case LinesRefs: return std::string("shutter.") + lines_step::kNames[p - LinesLight];
  }
  return "";
}

lines_step::Where lines_at(const Member& m, bool cards, U product) {
  return {SlotRef::own(Tables), SlotRef::own(Values), SlotRef::own(Refs), SlotRef::own(Lists), SlotRef::own(Kinds), {SlotRef::own(slot(0, Motions)), SlotRef::own(slot(1, Motions))},
          std::array{SlotRef::own(slot(0, Depth)), SlotRef::own(slot(1, Depth))}, SlotRef::input(Surfaces, std::int32_t(product)), lines_slot(m, cards)};
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, const Member& member) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using Uses = std::vector<UseTemplate>;
  const bool under = member.with.under, glassy = member.glass;
  const Glass glass = glass_of(under);
  Fragment f;
  f.cpu = true;
  const auto raster = raster_step::slots();
  const auto texture = [](const char* role, gpu::Format format, U more = 0) {
    return SlotTemplate{role, Texture, Scratch, format, gpu::kTexSampled | gpu::kTexStorage | more};
  };
  constexpr U target = gpu::kTexColorTarget;  // cleared as a pass's targets, which costs a GPU next to nothing
  for (U v = 0; v < kViews; ++v) {
    const U cleared = v ? target : 0;
    f.slots.insert(f.slots.end(), {raster[0], raster[1], {"motions", Bytes, Stream}, texture("ow", gpu::Format::RGBA16Float, cleared),
                                   texture("s", gpu::Format::RGBA16Float, cleared), texture("motion", gpu::Format::RG16Float, cleared),
                                   texture("near", gpu::Format::RG16Float, cleared), raster[raster_step::kColor], raster[raster_step::kDepth]});
    f.slots.back().usage |= gpu::kTexSampled;
  }
  const bool middle = member.middle;
  if (middle) {
    f.slots[kShown] = texture("shown", gpu::Format::RG32Uint);
    f.slots[kWays] = {"ways"};
    f.slots[kShapeDeep] = {"shapes.deep", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4};
  }
  f.slots.insert(f.slots.end(), {{"colour", Bytes, Stream}, {"values", Bytes, Stream}, {"views"}, {"own"}, {"counts"},
                                 {"over"}, {"given"}, {"lists"}, {"kinds"}, {"queue"}, {"second"}, raster[raster_step::kMeshes]});
  if (under)
    f.slots.insert(f.slots.end(), {{"opened"}, {"hidden"}, texture("under.ow", gpu::Format::RGBA16Float),
                                   texture("under.s", gpu::Format::RGBA16Float), texture("under.motion", gpu::Format::RG16Float),
                                   texture("under.near", gpu::Format::RG16Float)});
  if (glassy) {
    // Cleared; only the pixels that have some are written.
    for (U v = 0; v < kViews; ++v)
      f.slots.insert(f.slots.end(), {texture("glass", gpu::Format::RGBA16Float, target), texture("glass.display", gpu::Format::RGBA16Float, target),
                                     texture("glass.near", gpu::Format::RG16Float, target), texture("glass.motion", gpu::Format::RG16Float)});
    f.slots.insert(f.slots.end(), {texture("sharp.ow", gpu::Format::RGBA16Float), texture("sharp.s", gpu::Format::RGBA16Float), {"glass.layers"}, {"glass.tiles"}, {"glass.samples"},
                                   {"shapes", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
                                   {"shapes.depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}, {"shapes.meshes", Bytes, Stream}, {"finished"}});
    std::ranges::copy(glass_step::slots(), std::back_inserter(f.slots));
    f.capacities = glass_step::capacities();
    f.judged = {{"glass pools", {glass.own(0)(glass_step::Report)}}};
  }
  const auto& overlays = nodes.front().inputs[Overlay];
  const bool several = overlays.size() > 1;
  f.slots.push_back({"varied"});
  const U codes = U(f.slots.size());
  if (member.bits) codes_step::add_slots(f);
  const SlotRef drawn = member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output();
  const auto& pictures = nodes.front().inputs[Pictures];
  const U cards = cards_slot(member);
  const tile_sort::Has has = tile_sort::with_overlays({glassy, !pictures.empty()}, overlays);
  const std::optional<SlotRef> tile_words = pictures.empty() ? std::nullopt : std::optional(SlotRef::own(cards + moment_step::Tiles));
  if (!pictures.empty()) std::ranges::copy(moment_step::slots(), std::back_inserter(f.slots));
  const std::optional<U> line_product = lines_step::product_of(nodes.front(), Surfaces);
  const auto lines = lines_at(member, !pictures.empty(), line_product.value_or(0));
  if (line_product) lines_step::add_slots(f, lines, false);
  // What a kernel reads the cards themselves by.
  const auto card_uses = [&](Uses& uses) {
    for (U s : {moment_step::Stream, moment_step::Ref, moment_step::Bins}) uses.push_back(own(cards + s, Read, cs));
    for (U e = 0; e < pictures.size(); ++e)
      if (pictures[e].first_same == e) uses.push_back({SlotRef::input(Pictures, std::int32_t(e)), Read, cs});
  };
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
    if (!pictures.empty()) for (U s : {moment_step::ranks(v), moment_step::front(v), moment_step::behind(v)}) uses.push_back(own(cards + s, Read, cs));
    uses.push_back(own(slot(v, Color), Read, cs));
    if (v) return;
    if (middle) uses.push_back(own(slot(v, Motions), Read, cs)), uses.push_back(own(kShown, Read, cs)), uses.push_back(own(Own, Read, cs));
    if (middle && glassy) uses.push_back(own(kWays, Read, cs));
    if (glassy) for (GlassShared s : {SharpOw, SharpS, Samples}) uses.push_back(own(glass.shared(s), Read, cs));
  };
  const auto with = [&](Uses uses, bool views) {
    uses.push_back(own(Values, Read, cs));
    uses.push_back(own(Refs, Read, cs));
    for (U v = 0; views && v < member.views(); ++v) seen(uses, v);
    return uses;
  };
  const auto picture = [&](U shades, gpu::Access to) {
    auto p = compute(with({own(Tables, Read, cs), own(Lists, Read, cs), own(Kinds, Read, cs), own(Queue, Read, indirect),
                           {drawn, to, cs}}, true), shades, 1'000'000);
    overlay_uses(p);
    if (!pictures.empty()) {
      card_uses(p.uses);
      for (U s : {cards + moment_step::Tiles, cards + moment_step::Light, slot(0, Depth)}) p.uses.push_back(own(s, Read, cs));
    }
    if (line_product) lines_step::picture_uses(p, lines);
    return p;
  };
  const auto draw = [&](U v) {
    auto p = raster_step::pass(pc.device_class, nodes.front());
    const U to[] = {slot(v, Uniforms), slot(v, Records), slot(v, Color), slot(v, Depth), Meshes};
    p.table = Meshes;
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
    p.uses.push_back(own(glass.shared(Samples), ReadWrite, cs));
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
      case ClearSamples: return fill(glass.shared(Samples));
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
      case BlendFilms: return glass_step::films(pc.device_class, nodes.front(), o);
      case MotionOf: {
        auto p = compute({own(slot(v, Motions), Read, cs), own(slot(v, Color), Read, cs), own(slot(v, Depth), Read, cs), own(slot(v, Ow), v ? ReadWrite : Write, cs), own(slot(v, S), v ? ReadWrite : Write, cs),
                          own(slot(v, Motion), v ? ReadWrite : Write, cs), own(slot(v, Near), v ? ReadWrite : Write, cs), own(Own, ReadWrite, cs)}, 1, v ? 50'000 : 200'000);
        if (v) p.uses.push_back(own(Second, Read, indirect));
        if (glassy)
          for (U s : {o(glass_step::Heads), o(glass_step::Pools), glass.shared(Seen)}) p.uses.push_back(own(s, ReadWrite, cs));
        if (glassy) p.uses.push_back(own(glass.shared(Shapes), Read, cs));
        if (middle) std::ranges::find(p.uses, SlotRef::own(Own), &UseTemplate::slot)->access = Write, p.uses.push_back(own(kShown, Write, cs));
        if (middle && glassy) p.uses.push_back(own(kShapeDeep, Read, cs)), p.uses.push_back(own(kWays, Write, cs));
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
      case MotionOfGlass: {
        auto p = compute({own(slot(v, Motions), Read, cs), own(Own, ReadWrite, cs), own(glass.shared(Seen), Read, indirect), own(glass.layer(v, GlassNear), Read, cs),
                          own(slot(v, Motion), Read, cs), own(glass.layer(v, GlassMotion), Write, cs), own(glass.shared(Shapes), Read, cs)}, 1, 100'000);
        if (middle) p.uses.push_back(own(kShapeDeep, Read, cs)), p.uses.push_back(own(kWays, ReadWrite, cs));
        return p;
      }
      case ShapesOf:
      case ShapesOfGlass:
      case ShapesUnder: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None,
                       {own(glass.shared(Shapes), Write, gpu::kStageColorTarget), own(glass.shared(ShapeDepth), Write, gpu::kStageDepthTarget),
                        own(slot(v, Motions), Read, gpu::kStageVertex), own(glass.shared(ShapeMeshes), Read, gpu::kStageVertex)}, {}, {}, glass.shared(ShapeMeshes)};
        if (middle) p.uses.insert(p.uses.begin() + 1, own(kShapeDeep, Write, gpu::kStageColorTarget));
        shape_uses(p, nodes.front());
        if (which == ShapesUnder) p.uses.push_back(own(slot(0, Near), Read, gpu::kStageFragment));
        p.cost = Cost{fixed, {}, {{"changing", Cost::Fs::fs(9'000'000)}}};
        return p;
      }
      case ReportGlass: return glass_step::report(o);
      case Views: {
        auto p = compute({own(Refs, v ? ReadWrite : Write, cs)}, (v ? 1 : 2 + U(overlays.size()) + U(middle)) + (pictures.empty() ? 0 : v ? 2 : 3), 0);
        seen(p.uses, v);
        if (!pictures.empty() && !v) p.uses.push_back(own(cards + moment_step::Ref, Read, cs)), p.uses.push_back(own(slot(v, Depth), Read, cs));
        if (!v) overlay_uses(p);
        return p;
      }
      case CardAddresses: {
        // Those that later passes fill are written as far as the graph is told: from here on they have to stay where they are.
        Uses uses{own(cards + moment_step::Stream, Read, cs)};
        for (U s : {moment_step::Ref, moment_step::Bins, moment_step::Tiles, moment_step::Light, moment_step::Spans}) uses.push_back(own(cards + s, Write, cs));
        for (U e = 0; e < pictures.size(); ++e)
          if (pictures[e].first_same == e) uses.push_back({SlotRef::input(Pictures, std::int32_t(e)), Read, cs});
        uses.push_back(own(cards + moment_step::Table, Read, cs));
        auto p = compute(std::move(uses), 1, 0);
        p.table = cards + moment_step::Table;
        return p;
      }
      case ClearBins: return fill(cards + moment_step::Bins);
      case CardBins: {
        Uses uses;
        card_uses(uses);
        uses[2].access = ReadWrite;
        auto p = compute(std::move(uses), moment_step::kMostSorts, 0);
        p.cost->counts = {{"card tiles", Cost::Fs::fs(400'000)}};
        return p;
      }
      case ClearRanks: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {own(cards + moment_step::ranks(v), Write, gpu::kStageColorTarget)}, {}, {}};
        p.cost = Cost{fixed, {}, {}};
        return p;
      }
      case CardRanks: {
        auto p = compute({own(cards + moment_step::Ref, Read, cs), own(cards + moment_step::Stream, Read, cs), own(cards + moment_step::Spans, v ? ReadWrite : Write, cs),
                          own(slot(v, Color), Read, cs), own(slot(v, Depth), Read, cs), own(cards + moment_step::ranks(v), v ? ReadWrite : Write, cs), own(cards + moment_step::front(v), Write, cs), own(cards + moment_step::behind(v), Write, cs)}, 1, v ? 10'000 : 50'000);
        if (v) p.uses.push_back(own(Second, Read, indirect));
        if (glassy) p.uses.push_back(own(glass.layer(v, GlassNear), Read, cs));
        return p;
      }
      case CardRanksUnder:
        return compute({own(cards + moment_step::Ref, Read, cs), own(cards + moment_step::Stream, Read, cs), own(slot(0, Color), Read, cs), own(slot(0, Depth), Read, cs),
                        own(Opened, Read, indirect), own(cards + moment_step::RanksUnder, Write, cs), own(cards + moment_step::BehindUnder, Write, cs)}, 1, 10'000);
      case ClearCards: return fill(cards + moment_step::Tiles);
      case CardTiles: {
        auto p = compute(with({own(Lists, Read, cs), own(Kinds, Read, cs), own(cards + moment_step::Tiles, ReadWrite, cs), own(cards + moment_step::Spans, Read, cs)}, false), 1, 10'000);
        card_uses(p.uses);
        return p;
      }
      case CardLight: {
        auto p = compute({own(cards + moment_step::Tiles, Read, indirect), own(cards + moment_step::Light, Write, cs)}, 1, 300'000);
        card_uses(p.uses);
        return p;
      }
      case LinesLight:
      case LinesShown:
      case LinesRefs: {
        Uses reads;
        for (U k = 0; k < kViews; ++k) seen(reads, k);
        if (!pictures.empty()) card_uses(reads), reads.push_back(own(cards + moment_step::Tiles, Read, cs));
        return lines_step::pass(lines_step::Which(which - LinesLight), lines, std::move(reads));
      }
      case ClearCounts: return fill(Counts);
      case ClearOver: return fill(Over);
      case ClearKinds: return fill(Kinds);
      case ClearQueue: return fill(Queue);
      case ClearOwn: return fill(Own);
      case ClearSecond: return fill(Second);
      case ClearFinished: return fill(glass.shared(Finished));
      case Finish: {
        auto p = compute({own(glass.shared(Finished), Read, indirect), own(glass.layer(0, GlassNear), Read, cs), own(slot(0, Ow), Read, cs), own(slot(0, S), Read, cs)}, 1, 50'000);
        for (GlassShared s : {SharpOw, SharpS}) p.uses.push_back(own(glass.shared(s), ReadWrite, cs));
        return p;
      }
      case ClearOpened: return fill(Opened);
      case ClearHidden: return fill(Hidden);
      case ClearVaried: return fill(varied_slot(member));
      case Sweep:
      case Clear:
      case Again:
      case Distinct:
      case Need:
      case Sort: {
        auto p = tile_sort::uses(tiles_of(which), tiles_at(member, tile_words), layers, v > 0);
        if (which == Sort) overlay_uses(p);
        return p;
      }
      case Shade: {
        auto p = picture(tile_sort::lists(has), Write);
        p.uses.push_back(own(varied_slot(member), ReadWrite, cs));
        if (member.bits) codes_step::add_uses(p, codes, Write);
        if (!under) return p;
        std::ranges::find(p.uses, SlotRef::own(Kinds), &UseTemplate::slot)->access = ReadWrite;
        p.uses.push_back(own(Opened, ReadWrite, cs));
        p.uses.push_back(own(Hidden, ReadWrite, cs));
        return p;
      }
      case ShadeOver: {
        auto p = picture(several ? 2 : 1, ReadWrite);
        p.uses.push_back(own(varied_slot(member), Read, indirect));
        if (!under) return p;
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
        auto p = compute({own(Refs, ReadWrite, cs)}, pictures.empty() ? 1 : 3, 0);
        p.uses.insert(p.uses.end(), layer.begin(), layer.end());
        p.uses.push_back(own(slot(0, Color), Read, cs));
        if (!pictures.empty()) for (U s : {moment_step::RanksUnder, moment_step::BehindUnder}) p.uses.push_back(own(cards + s, Read, cs));
        return p;
      }
      case ShadeHidden: {
        auto p = picture(1, ReadWrite);
        p.uses.insert(p.uses.end(), layer.begin(), layer.end());
        if (!pictures.empty()) for (U s : {moment_step::RanksUnder, moment_step::BehindUnder}) p.uses.push_back(own(cards + s, Read, cs));
        p.uses.push_back(own(Hidden, Read, indirect));
        return p;
      }
      case Codes: return codes_step::pass(codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(varied_slot(member)), {glassy, !pictures.empty(), !overlays.empty()});
    }
    throw std::logic_error("shutter: no such pass");
  };
  for (const auto& [which, v] : order(member, !pictures.empty(), line_product.has_value())) {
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
  if (!steps_fit(p[Steps].u)) return "the shutter takes two steps, three, four or a multiple of it";
  if (const std::size_t n = c.nodes.front()->inputs[Overlay].size(); !overlays_fit(n))
    return "the shutter takes one overlay, or two, four or eight";
  if (c.nodes.front()->inputs[Surfaces].size() != view->view3d.list->products()) return "the shutter's surfaces do not match the prepared description";
  return "";
}

Sizes sizes(const SizeContext& c, const Member& member) {
  const bool under = member.with.under;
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
  const bool one = lights_of(c.frame) != Lights::Two, several = c.nodes.front()->inputs[Overlay].size() > 1;
  if (several && !under && !member.middle) return s.error = "the shutter without its hidden layer takes one overlay", s;
  s.slots.push_back(pixels_bytes(c.width, c.height, n));
  s.extents.push_back({0, 0});
  if (member.bits) {
    const U first = codes_slots(member);
    s.slots.resize(first + codes_step::kSlots, 0), s.extents.resize(first + codes_step::kSlots, {0, 0});
    codes_step::sizes(c, member.bits, first, s);
    if (!s.error.empty()) return s;
  }
  const auto* pictures = pictures_of(c.frame);
  if (pictures) moment_step::sizes(*pictures, {c.width, c.height, margin, room.width, room.height}, cards_slot(member), s);
  for (U v = 0; v < member.views(); ++v) {
    s.slots[slot(v, Uniforms)] = sizeof(StepUniforms);
    s.slots[slot(v, Records)] = raster_step::records_bytes(*f.producers.view);
    s.slots[slot(v, Motions)] = motion_bytes(*f.producers.shutter, v);
    for (ViewSlot t : {Ow, S, Motion, Near, Color, Depth}) s.extents[slot(v, t)] = {room.width, room.height};
    if (one) s.extents[slot(v, S)] = {1, 1};
  }
  s.slots[Tables] = regions::composite_step::table_bytes(f);
  s.slots[Values] = sizeof(Params) + (member.bits ? codes_step::kCoding : 0);
  s.slots[Refs] = kCardsAt + kCardsRef + lines_step::kRefBytes;
  if (under) {
    s.slots[Opened] = 32 + n * 4;
    s.slots[Hidden] = pixels_bytes(c.width, c.height);
    for (U t : {UnderOw, UnderS, UnderMotion, UnderNear}) s.extents[t] = {room.width, room.height};
    if (one) s.extents[UnderS] = {1, 1};
  }
  if (member.middle) {
    for (ViewSlot t : {Uniforms, Records, Motions, Ow, S, Motion, Near, Color, Depth})
      if (const U other = slot(1, t); other != kShown && (!member.glass || (other != kShapeDeep && other != kWays))) s.absent.push_back(other);
    s.absent.push_back(Second);
    s.extents[kShown] = {room.width, room.height};
  }
  s.slots[Own] = n * kViews * 2 * kList;
  s.slots[Counts] = lists * 4;
  s.slots[Over] = 16 * kViews;
  s.slots[Given] = lists * kGiven * 4;
  s.slots[Lists] = lists * kList;
  s.slots[Kinds] = n * 4;
  s.slots[Queue] = tile_sort::queue_bytes(n);
  s.slots[Second] = 32 + n * 4;
  if (member.middle) {  // a list for each layer; the second one's own begins where the second view's would
    s.slots[Own] = n * 3 * kThings, s.slots[Lists] = 2 * n * kThings;
    s.slots[Counts] = 2 * n * 4, s.slots[Given] = 2 * n * kGiven * 4;
  }
  s.slots[Meshes] = raster_step::addresses_bytes(*f.producers.view);
  if (member.glass) {
    const bool display = display_glass(c.frame), any = has_glass(c.frame);
    using Extent = std::array<U, 2>;
    const Extent whole = {room.width, room.height}, none = {1, 1};
    for (U v = 0; v < member.views(); ++v) {
      for (GlassSlot t : {Light, GlassNear, GlassMotion}) s.extents[glass.layer(v, t)] = any ? whole : none;
      s.extents[glass.layer(v, Display)] = any && display ? whole : none;
    }
    if (member.middle) for (GlassSlot t : {Light, Display, GlassNear, GlassMotion}) s.absent.push_back(glass.layer(1, t));
    s.extents[glass.shared(SharpOw)] = any ? whole : none;
    s.extents[glass.shared(SharpS)] = any && !one ? whole : none;
    const auto& changing = f.producers.shutter->changing;
    s.extents[glass.shared(Shapes)] = s.extents[glass.shared(ShapeDepth)] = changing.empty() ? none : whole;
    if (member.middle) s.extents[kShapeDeep] = s.extents[glass.shared(Shapes)], s.slots[kWays] = changing.empty() ? 16 : 2 * kWay * width * height;
    s.slots[glass.shared(ShapeMeshes)] = shape_meshes(*f.producers.view);
    s.slots[glass.shared(Layers)] = kViews * kRef;
    s.slots[glass.shared(Seen)] = 16 + n * 4;
    s.slots[glass.shared(Finished)] = regions::tile_list::bytes(1, U(n));
    const Address pixels = Address(width) * height;
    s.slots[glass.shared(Samples)] = any ? 16 * (1 + (pixels + 3) / 4 + 4 * std::min(pixels, std::max<Address>(pixels / 8, 1 << 20))) : 16;  // glass_samples.slang
    if (!glass_step::sizes(c, any ? room.width : 1, any ? room.height : 1, member.views(), glass.own(0), s)) return s;
    Address corners = 0;
    for (U draw : changing) corners += f.producers.view->index_count(draw);
    s.counts.push_back({"changing", corners / 3, std::nullopt});
  }
  if (pictures) s.counts.push_back({"card tiles", pictures->tiles, std::nullopt});  // glass_step's come first, by their places
  if (!f.description->scene3->lines.empty()) lines_step::sizes(c, lines_at(member, pictures != nullptr, 0), false, s);
  if (!s.error.empty()) return s;
  if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "the shutter's lists exceed the contiguous byte limit";
  std::ranges::copy(raster_step::counts(c.frame, width, height), std::back_inserter(s.counts));
  return s;
}

void upload(const CpuContext& c, const Member& member) {
  if (member.glass) glass_step::upload(c, member.views(), glass_of(member.with.under).own(0));
  const auto& f = regions::FrameContext::from(c.frame);
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  for (U v = 0; v < member.views(); ++v) {
    const Part p = part(v, steps);
    const auto room = target(f.width(), f.height(), margin);
    raster_step::upload(c.frame, p.step, room, c.stream[slot(v, Uniforms)], c.stream[slot(v, Records)]);
    // Both by one light: most tiles are the first view's alone, and beside one that takes from both they would stand out
    // where a lamp dims. It is the step's after the shutter's middle, half a step late.
    raster_step::light_at(c.frame, steps / 2, c.stream[slot(v, Uniforms)]);
    put_motions(*f.producers.shutter, v, {room.width, room.height}, c.stream[slot(v, Motions)]);
  }
  if (const auto* pictures = pictures_of(c.frame))
    moment_step::upload(*pictures, {f.width(), f.height(), margin}, c.stream[cards_slot(member) + moment_step::Stream]);
  regions::composite_step::upload(c, Tables);
  Params p = params_of(c.frame, f.width() + 2 * margin, f.height() + 2 * margin, steps, member.with);
  if (member.glass && has_glass(c.frame)) p.flags |= kLayered;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
  if (member.bits) codes_step::put(f.width(), f.height(), member.bits, c.stream[Values].subspan(sizeof p));
}

void record(RecordContext& c, const Member& member, std::span<const Placed> order, U lines_first) {
  const auto [pass, view] = order[c.template_index];
  const auto& f = regions::FrameContext::from(c.frame);
  const bool under = member.with.under;
  const Glass glass = glass_of(under);
  const U steps = c.nodes.front()->params[Steps].u, margin = f.producers.shutter->margin;
  const U width = c.width + 2 * margin, height = c.height + 2 * margin;
  const auto room = target(c.width, c.height, margin);
  const U overlays = U(c.nodes.front()->inputs[Overlay].size());
  const Lights lights = lights_of(c.frame);
  const bool one = lights != Lights::Two, glassy = member.glass && has_glass(c.frame);
  const CardPictures* pictures = pictures_of(c.frame);
  const U cards = cards_slot(member), card_first = card_pipelines(member);
  const tile_sort::Has has{glassy, pictures != nullptr, overlays > 0};
  const moment_step::Shape cards_shape{c.width, c.height, margin, room.width, room.height};
  const auto glass_pipelines = [&] { return c.pipelines.subspan(GlassStep); };
  switch (pass) {
    case Raster: {
      const raster_step::Pipelines draws = images_step::of_draws(c.pipelines, DrawView, DrawCutView);
      if (view) return raster_step::record_under(c, draws, part(view, steps).step, room, {c.pipelines[DrawOpen], raster_step::kAll, c.use(SlotRef::own(Second))});
      return raster_step::record(c, draws, part(view, steps).step, room);
    }
    case ClearHeads: return glass_step::record_clear(c);
    case InitPools: return glass_step::record_initialize(c);
    case ReportGlass: return glass_step::record_report(c);
    case ClearSeen:
    case ClearSamples:
    case ClearFinished: c.list.fill(c.pass, 0, 16, 0); return;
    case ShapesOf:
    case ShapesOfGlass: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], view, steps, width, height, pass == ShapesOfGlass);
    case ShapesUnder: return record_shapes(c, c.pipelines[DrawShape], c.pipelines[DrawShapeCopies], 0, steps, width, height, false, 1);
    case BuildGlass:
      if (!glassy) {
        if (auto* e = c.list.render(c.pass, {&raster_step::kOverOpaque, 1}, {})) e->end();
        return;
      }
      return glass_step::record_build(c, images_step::of_draws(c.pipelines, GlassStep), c.pipelines[GlassStep + 1], view, part(view, steps).step, room, blends_films(c.frame));
    case BlendFilms:
      return glass_step::record_films(c, images_step::of_draws(c.pipelines, GlassStep + glass_step::kPipelines - 1), view, part(view, steps).step, room, blends_films(c.frame));
    case GlassArguments: return glass_step::record_arguments(c, glass_pipelines(), view);
    case ClearView:
    case ClearViewS:
    case ClearGlass:
    case ClearDisplay: {  // by itself: where no such light is, its texture is of one pixel
      gpu::Attachment targets[] = {{.use = 0}, {.use = 1}, {.use = 2}};
      if (pass == ClearView) {  // nothing there: the background, farther than any surface
        if (lights != Lights::Lit) std::ranges::copy(std::span(f.producers.view->view3d.steps[part(view, steps).step].background).first(3), targets[0].clear);
        targets[2].clear[0] = -1;
      }
      if (auto* e = c.list.render(c.pass, std::span(targets).first(c.uses.size()), {})) e->end();
      return;
    }
    case ClearCounts: c.list.fill(c.pass, 0, c.sizes.slots[Counts], 0); return;
    case ClearOver: c.list.fill(c.pass, 0, c.sizes.slots[Over], 0); return;
    case ClearKinds: c.list.fill(c.pass, 0, c.sizes.slots[Kinds], 0); return;
    case ClearQueue: c.list.fill(c.pass, 0, tile_sort::kHead, 0); return;
    case ClearOwn: c.list.fill(c.pass, 0, c.sizes.slots[Own], 0); return;
    case ClearSecond: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearOpened: c.list.fill(c.pass, 0, 32, 0); return;
    case ClearHidden:
    case ClearVaried: c.list.fill(c.pass, 0, kPixelHead, 0); return;
    case ClearBins: c.list.fill(c.pass, 0, moment_step::bin_bytes(*pictures, cards_shape), 0); return;
    case ClearCards: c.list.fill(c.pass, cards_shape.tiles() * sizeof(U), 16, 0); return;
    case ClearRanks: {  // nothing there: behind all of the cards
      gpu::Attachment target{.use = 0};
      target.clear[0] = float(moment_step::rank_of_nothing(*pictures));
      if (auto* e = c.list.render(c.pass, {&target, 1}, {})) e->end();
      return;
    }
    case LinesLight:
    case LinesShown:
    case LinesRefs: {
      const auto which = lines_step::Which(pass - LinesLight);
      const auto at = lines_at(member, pictures != nullptr, f.producers.view->view3d.list->surface_groups);
      return lines_step::record(c, which, at, which == lines_step::Refs ? c.pipelines[CsOverlays] : c.pipelines[lines_first + U(lights)],
                                (glassy && display_glass(c.frame) ? kDisplayGlass : 0) | (pictures ? lines_step::kCarded : 0));
    }
    default: break;
  }
  // Slots are asked for by their names: one that a pass doesn't name, or that isn't there, fails the recording.
  const auto use = [&](SlotRef s) { return c.use(s); };
  if (pass == RasterUnder)
    return raster_step::record_under(c, images_step::of_draws(c.pipelines, DrawUnder, DrawCutUnder), part(0, steps).step, room,
                                     {c.pipelines[DrawOpen], use(SlotRef::own(slot(0, Near))), use(SlotRef::own(Opened))});
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { return c.address(*e, s); };
  const auto handle = [&](U s) { return c.handle(*e, SlotRef::own(s)); };
  const auto overlay = [&](U k, U component) { return Named{c, e}.overlay(Overlay, k, component); };
  const float range = depth_range(c.frame, part(view, steps).step);
  if (pass == CardAddresses) {
    std::vector<Address> slots;
    for (U s = 0; s <= moment_step::Spans; ++s) slots.push_back(address(SlotRef::own(cards + s)));
    const float ranges[] = {depth_range(c.frame, part(0, steps).step), depth_range(c.frame, part(1, steps).step)};
    moment_step::record_addresses(*e, c.pipelines[card_first + moment_step::WriteAddresses], c.table(*e), *pictures, cards_shape, slots, moment_step::products(*pictures, {c, e}, Pictures), ranges);
    e->end();
    return;
  }
  if (pass == CardBins) {
    moment_step::record_bins(*e, c.pipelines[card_first + moment_step::SortBins], *pictures, address(SlotRef::own(cards + moment_step::Ref)));
    e->end();
    return;
  }
  if (pass == CardRanks || pass == CardRanksUnder) {
    // The first view is there whole; the second one, and what lies under the first, in some tiles.
    const U listed = pass == CardRanksUnder ? U(Opened) : U(Second);
    moment_step::RankPush p{address(SlotRef::own(cards + moment_step::Ref)), 0, width, height, view, range, glassy, 0, handle(slot(view, Color)), handle(slot(view, Depth)), 0, 0, 0, handle(cards + moment_step::behind(pass == CardRanks ? view : kViews))};
    if (pass == CardRanks) {
      if (p.glass) p.layer = handle(glass.layer(view, GlassNear));
      p.ranks = handle(cards + moment_step::ranks(view)), p.front = handle(cards + moment_step::front(view));
    } else p.ranks = handle(cards + moment_step::RanksUnder);
    auto* kernel = c.pipelines[card_first + (pass == CardRanks ? moment_step::RankPixels : moment_step::RankUnder)];
    if (pass == CardRanks && !view) e->dispatch(kernel, &p, sizeof p, tiles(width), tiles(height));
    else {
      p.tiles = address(SlotRef::own(listed)) + 32;
      e->dispatchIndirect(kernel, &p, sizeof p, use(SlotRef::own(listed)), 16);
    }
    e->end();
    return;
  }
  if (pass == CardTiles) {
    Push p;
    for (const auto& [s, to] : {std::pair{Values, &p.params}, {Refs, &p.views}, {Lists, &p.lists}, {Kinds, &p.kinds}}) *to = address(SlotRef::own(s));
    e->dispatch(c.pipelines[card_first + CsCards], &p, sizeof p, (tiles(width) * tiles(height) + 63) / 64);
    e->end();
    return;
  }
  if (pass == CardLight) {
    const Address at = address(SlotRef::own(cards + moment_step::Tiles)) + cards_shape.tiles() * sizeof(U);
    const moment_step::LightPush p{address(SlotRef::own(cards + moment_step::Ref)), at, tiles(width), tiles(height), margin, 0};
    e->dispatchIndirect(c.pipelines[card_first + moment_step::AskLight], &p, sizeof p, use(SlotRef::own(cards + moment_step::Tiles)), cards_shape.tiles() * sizeof(U));
    e->end();
    return;
  }
  // Two addresses or handles beside the views' own (shutter.slang's CardsRef): the cards and the first view's depth, then
  // each view's ranks, and the light of its nearer things.
  const auto put_cards = [&](U pair, Address first, Address second) {
    const OverlayPush p{address(SlotRef::own(Refs)) + kCardsAt + pair * kOverlayRef, first, second};
    e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
  };
  const Address own_lists = Address(view) * tiles(width) * tiles(height) * kList;
  if (pass == MotionOf && member.middle) {
    const auto o = glass.own(0);
    PosedPush p{address(SlotRef::own(slot(0, Motions))), address(SlotRef::own(Own))};
    p.color = handle(slot(0, Color)), p.depth = handle(slot(0, Depth)), p.ow = handle(slot(0, Ow)), p.s = one ? 0 : handle(slot(0, S));
    p.motion = handle(slot(0, Motion)), p.near = handle(slot(0, Near)), p.shown = handle(kShown);
    if (member.glass) p.shapes = handle(glass.shared(Shapes)), p.deep = handle(kShapeDeep), p.ways = address(SlotRef::own(kWays));
    if (glassy) {
      p.heads = address(SlotRef::own(o(glass_step::Heads)));
      p.queues = address(SlotRef::own(o(glass_step::Pools))) + glass_step::kQueues;
      p.seen = address(SlotRef::own(glass.shared(Seen)));
      glass_step::declare_queues(*e, use(SlotRef::own(o(glass_step::Pools))), 0, c.sizes);
    }
    e->dispatch(c.pipelines[(glassy ? CsMotionGlass : CsMotion) + U(lights)], &p, sizeof p, tiles(width), tiles(height));
    e->end();
    return;
  }
  if (pass == MotionOf) {
    const auto o = glass.own(view);
    MotionPush p{address(SlotRef::own(slot(view, Motions))), width, height, part(view, steps).scale, tolerance(c.height), address(SlotRef::own(Own)) + own_lists,
                 0, 0, 0, 0, 0, 0, handle(slot(view, Color)), handle(slot(view, Depth)), handle(slot(view, Ow)), one ? 0 : handle(slot(view, S)), handle(slot(view, Motion)), handle(slot(view, Near))};
    p.range = range;
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    if (glassy) {
      p.heads = address(SlotRef::own(o(glass_step::Heads)));
      p.queues = address(SlotRef::own(o(glass_step::Pools))) + view * glass_step::kHeader + glass_step::kQueues;
      p.seen = address(SlotRef::own(glass.shared(Seen)));
      p.target = room.height << 16 | room.width;
      glass_step::declare_queues(*e, use(SlotRef::own(o(glass_step::Pools))), view, c.sizes);
    }
    auto* kernel = c.pipelines[(glassy ? CsMotionGlass : CsMotion) + U(lights)];
    if (view) {
      p.tiles = address(SlotRef::own(Second)) + 32;
      e->dispatchIndirect(kernel, &p, sizeof p, use(SlotRef::own(Second)), 16);
    } else e->dispatch(kernel, &p, sizeof p, tiles(width), tiles(height));
    e->end();
    return;
  }
  if (pass == GlassLayers) {
    if (glassy) {
      // glass_pixel.slang's GlassLayer.
      const U flags = margin | (display_glass(c.frame) ? glass_step::kDisplay : 0) | (lights == Lights::Lit ? glass_step::kOne : lights == Lights::Shown ? glass_step::kShown : 0) |
                      (view ? 0 : glass_step::kSharp);
      RefPush p{address(SlotRef::own(glass.shared(Layers))) + view * kRef, 0, 0, handle(slot(view, Color)), handle(slot(view, Near)), handle(slot(view, Ow)), handle(slot(view, S)),
                handle(glass.layer(view, Light)), handle(glass.layer(view, Display)), handle(glass.layer(view, GlassNear)), 0, 0,
                std::bit_cast<float>(c.height << 16 | c.width), std::bit_cast<float>(flags), range};
      if (!view) {
        p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
        if (overlays < 2) p.ow = overlay(0, regions::OverlayPixels), p.s = overlay(0, regions::OverlayTiles);
        p.samples = address(SlotRef::own(glass.shared(Samples)));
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
  if (pass == MotionOfGlass && member.middle) {
    const PosedGlassPush p{address(SlotRef::own(slot(0, Motions))), address(SlotRef::own(Own)), address(SlotRef::own(glass.shared(Seen))), address(SlotRef::own(kWays)),
                           handle(glass.layer(0, GlassNear)), handle(slot(0, Motion)), handle(glass.layer(0, GlassMotion)), handle(glass.shared(Shapes)), handle(kShapeDeep)};
    e->dispatchIndirect(c.pipelines[CsGlassMotion], &p, sizeof p, use(SlotRef::own(glass.shared(Seen))), 0);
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
  if (pass == Finish) {
    const FinishPush p{address(SlotRef::own(glass.shared(Finished))), width, height, handle(glass.layer(0, GlassNear)), handle(slot(0, Ow)), handle(slot(0, S)),
                       handle(glass.shared(SharpOw)), handle(glass.shared(SharpS))};
    e->dispatchIndirect(c.pipelines[one ? CsFinishOne : CsFinish], &p, sizeof p, use(SlotRef::own(glass.shared(Finished))), 0);
    e->end();
    return;
  }
  if (pass == MotionUnder) {
    MotionPush p{address(SlotRef::own(slot(0, Motions))), width, height, part(0, steps).scale, tolerance(c.height), address(SlotRef::own(Opened)) + 32,
                       0, 0, 0, 0, 0, 0, handle(slot(0, Color)), handle(slot(0, Depth)), handle(UnderOw), one ? 0 : handle(UnderS), handle(UnderMotion), handle(UnderNear)};
    p.range = range;
    if (member.glass) p.shapes = handle(glass.shared(Shapes));
    e->dispatchIndirect(c.pipelines[CsUnder + U(lights)], &p, sizeof p, use(SlotRef::own(Opened)), 16);
    e->end();
    return;
  }
  if (pass == ViewUnder) {
    const Part q = part(0, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + kViews * kRef;
    p.ow = handle(UnderOw), p.s = handle(UnderS), p.motion = handle(UnderMotion), p.near = handle(UnderNear), p.raster = handle(slot(0, Color));
    p.at = q.at, p.from = q.begin, p.until = q.end;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    if (pictures) {
      put_cards(1 + kViews, handle(cards + moment_step::RanksUnder), 0);
      put_cards(1 + kViews + 1 + kViews, handle(cards + moment_step::BehindUnder), 0);
    }
    e->end();
    return;
  }
  if (pass == Views) {
    const Part q = part(view, steps);
    RefPush p;
    p.to = address(SlotRef::own(Refs)) + view * kRef;
    p.ow = handle(slot(view, Ow)), p.s = handle(slot(view, S)), p.motion = handle(slot(view, Motion)), p.near = handle(slot(view, Near));
    p.raster = handle(slot(view, Color));
    if (member.glass) {
      p.glass = handle(glass.layer(view, Light)), p.display = handle(glass.layer(view, Display));
      p.glass_near = handle(glass.layer(view, GlassNear)), p.glass_motion = handle(glass.layer(view, GlassMotion));
    }
    if (member.glass && !view) {
      p.sharp_ow = handle(glass.shared(SharpOw)), p.sharp_s = handle(glass.shared(SharpS));
      p.samples = address(SlotRef::own(glass.shared(Samples)));
    }
    p.at = q.at, p.from = q.begin, p.until = q.end;
    e->dispatch(c.pipelines[CsRefs], &p, sizeof p, 1);
    if (member.middle) {  // shutter_pose.slang's PosedRef, by the same words
      RefPush more;
      more.to = address(SlotRef::own(Refs)) + kViews * kRef;
      more.samples = address(SlotRef::own(slot(0, Motions)));
      more.display = handle(kShown);
      if (member.glass) more.ow = address(SlotRef::own(kWays));
      more.s = address(SlotRef::own(Own)) + 3 * Address(tiles(width)) * tiles(height) * kThings;
      e->dispatch(c.pipelines[CsRefs], &more, sizeof more, 1);
    }
    if (!view) {
      const OverlayPush p{address(SlotRef::own(Refs)) + (kViews + 1) * kRef + kOverlays * kOverlayRef, c.device.samplerHandle({})};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    if (pictures) {
      put_cards(1 + view, handle(cards + moment_step::ranks(view)), handle(cards + moment_step::front(view)));
      put_cards(1 + kViews + 1 + view, handle(cards + moment_step::behind(view)), 0);
    }
    if (pictures && !view) put_cards(0, address(SlotRef::own(cards + moment_step::Ref)), handle(slot(view, Depth)));
    for (U k = 0; !view && k < overlays; ++k) {
      const OverlayPush p{address(SlotRef::own(Refs)) + (kViews + 1) * kRef + k * kOverlayRef,
                          overlay(k, regions::OverlayPixels), overlay(k, regions::OverlayTiles)};
      e->dispatch(c.pipelines[CsOverlays], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  const Address overlay_refs = (kViews + 1) * kRef;
  const U codes = codes_slots(member);
  switch (pass) {
    case Sweep:
    case Clear:
    case Again:
    case Distinct:
    case Need:
    case Sort:
      tile_sort::record({c, e}, c.pipelines.subspan(Tiles, tile_sort::kPipelines), tiles_of(pass), tiles_at(member, pictures ? std::optional(SlotRef::own(cards + moment_step::Tiles)) : std::nullopt),
                        {.tiles = tiles(width) * tiles(height), .layers = glassy ? 2u : 1u, .view = view, .moments = overlays, .own = 0, .over = 16 * view, .overlays = overlay_refs});
      e->end();
      return;
    case Codes:
      codes_step::record({c, e}, c.pipelines[codes_pipelines(member) + codes_step::pipelines(kForms) - 1], codes, SlotRef::own(Values), SlotRef::own(Queue), SlotRef::own(varied_slot(member)), has);
      e->end();
      return;
    default: break;
  }
  // The picture's.
  Push p;
  p.flags = f.look() << 8 | 1 | (under ? kUnder : 0) | overlays << 16;
  if (!f.description->scene3->lines.empty()) p.flags |= lines_step::kLined;
  if (glassy) p.flags |= (display_glass(c.frame) ? kDisplayGlass : 0) | (one ? kSharpOne : 0);
  for (const auto& [s, to] : {std::pair{Tables, &p.tables}, {Values, &p.params}, {Refs, &p.views}, {Lists, &p.lists}, {Kinds, &p.kinds}, {Queue, &p.queue}}) *to = address(SlotRef::own(s));
  p.overlays = p.views + overlay_refs;
  if (overlays == 1) {
    p.overlay = overlay(0, regions::OverlayPixels), p.over = overlay(0, regions::OverlayTiles);
  }
  if (pass != ShadeHidden) p.varied = address(SlotRef::own(varied_slot(member)));
  p.picture = e->handle(use(member.bits ? SlotRef::own(codes + codes_step::kPicture) : SlotRef::output()));
  if (under) p.counts = address(SlotRef::own(Hidden));
  if (under && pass != ShadeHidden) p.given = address(SlotRef::own(Opened));
  const auto card_pipeline = [&](U k) { return c.pipelines[card_first + k + kOneCards * (U(lights) + kForms * U(moment_step::leans(*pictures)))]; };
  const auto pixels = [&](gpu::Pipeline* kernel, U list, Address at = 0) { e->dispatchIndirect(kernel, &p, sizeof p, use(SlotRef::own(list)), at); };
  const auto by_lights = [&](Pipeline k) { return c.pipelines[k + (glassy ? 1 : 0) + U(lights) * kPixels]; };
  if (pass == ShadeHidden) pixels(pictures ? card_pipeline(CsHiddenCards) : by_lights(CsHidden), Hidden);
  else if (pass == ShadeOver) {
    if (overlays > 1) pixels(pictures ? card_pipeline(CsOverCards) : by_lights(CsOver), varied_slot(member));
    if (lights != Lights::Shown) pixels(by_lights(CsPlaces), varied_slot(member), kPlaces);
  } else {
    Push coded;
    if (member.bits) coded = codes_step::at_once({c, e}, codes, p);
    const auto drawn = tile_sort::with_overlays(has, {c, e}, Overlay, overlays);
    for (U k = 0; k < tile_sort::kKinds; ++k)
      for (const bool bare : {false, true}) {
        if (!tile_sort::listed(k, bare, drawn)) continue;
        const bool codes_too = member.bits && codes_step::at_once(k, bare);
        Push& q = codes_too ? coded : p;
        q.which = bare ? tile_sort::kKinds + k : k;
        auto* kernel = k >= tile_sort::kBoth ? card_pipeline(CsCovered + k - tile_sort::kCovered)
                                             : c.pipelines[codes_too ? codes_pipelines(member) + codes_step::pipeline(k, U(lights)) : Kernels + tile_sort::picture(k, U(lights), bare, kForms)];
        e->dispatchIndirect(kernel, &q, sizeof q, use(SlotRef::own(Queue)), regions::tile_list::arguments(q.which));
      }
  }
  e->end();
}

bool fits(const FitContext& c) {
  return c.within("a draw, a surface or an extent that the shutter's lookup does not take",
                  shutter_draws(*regions::FrameContext::from(c.frame).description, c.width, c.height) ? 0 : 1, 0);
}

Executable executable(const Member& member) {
  const bool middle = member.middle;
  const auto raster = shaders::view_coded(), motion = middle ? shaders::view_motion_posed() : shaders::view_motion();
  const auto lookup = middle ? regions::shaders::shutter_posed() : regions::shaders::shutter(), lookup_one = middle ? regions::shaders::shutter_posed_one() : regions::shaders::shutter_one(),
             lookup_shown = middle ? regions::shaders::shutter_posed_shown() : regions::shaders::shutter_shown();
  const auto below = shaders::view_under(), open = shaders::view_open();
  Executable x;
  x.modules = {raster, motion, below, open, lookup, lookup_one, lookup_shown};
  auto draw = raster_step::pipeline("shutter.view");
  draw.module = raster;
  auto again = raster_step::under_pipeline("shutter.under"), opened = raster_step::open_pipeline("shutter.open");
  again.module = below, opened.module = open, opened.vertex = "vsOpenPlace";
  x.pipelines = {draw, raster_step::cut(draw), again, raster_step::cut(again), opened};
  const auto kernel = [&](const auto& module, const char* entry, const std::string& of = "shutter.") { x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, of + entry}); };
  // One view in the middle has nothing under it: its numbers are kept, and hold a kernel that it has.
  for (const char* entry : {"csMotion", "csMotionOne", "csMotionShown", middle ? "csMotion" : "csUnder", middle ? "csMotionOne" : "csUnderOne", middle ? "csMotionShown" : "csUnderShown"}) kernel(motion, entry);
  for (const char* entry : {"csRefs", "csOverlays"}) kernel(lookup, entry);
  std::ranges::copy(tile_sort::pipelines(middle), std::back_inserter(x.pipelines));
  const auto bare = middle ? regions::shaders::shutter_posed_bare() : regions::shaders::shutter_bare();
  const auto bare_one = middle ? regions::shaders::shutter_posed_one_bare() : regions::shaders::shutter_one_bare();
  const auto bare_shown = middle ? regions::shaders::shutter_posed_shown_bare() : regions::shaders::shutter_shown_bare();
  x.modules.insert(x.modules.end(), {tile_sort::module(middle), bare, bare_one, bare_shown});
  const std::string named = middle ? "shutter.posed." : "shutter.";
  for (const auto& [module, of] : {std::pair{lookup, named}, {lookup_one, named + "one."}, {lookup_shown, named + "shown."}, {bare, named + "bare."}, {bare_one, named + "one.bare."}, {bare_shown, named + "shown.bare."}})
    for (const char* entry : std::span(tile_sort::kPictures).first(tile_sort::kBoth)) kernel(module, entry, of);
  for (const auto& [module, of] : {std::pair{lookup, named}, {lookup_one, named + "one."}, {lookup_shown, named + "shown."}})
    for (const std::string_view entry : kPixelKernels)
      kernel(module, !middle ? entry.data() : entry == "csHidden" ? "csOver" : entry == "csHiddenGlass" ? "csOverGlass" : entry.data(), of);
  if (member.glass) {
    for (const char* entry : {"csMotionGlass", "csMotionGlassOne", "csMotionGlassShown", "csGlassMotion", "csFinish", "csFinishOne"}) kernel(motion, entry);
    x.pipelines.push_back(shape_pipeline(middle)), x.pipelines.push_back(shape_copies_pipeline(middle));
    x.modules.push_back(shaders::view_shape()), x.modules.push_back(shaders::view_shape_copies());
    if (x.pipelines.size() != GlassStep) throw std::logic_error("register_shutter: the pipelines' numbers");
    std::ranges::copy(glass_step::pipelines(), std::back_inserter(x.pipelines));
    std::ranges::copy(glass_step::modules(), std::back_inserter(x.modules));
    x.judge = [views = member.views()](U point, std::span<const std::span<const std::byte>> words) {
      if (point) return loop::judge_row_cells(point, words);
      return glass_step::judge(views, words.empty() ? std::span<const std::byte>{} : words[0]);
    };
  }
  if (member.bits) {
    if (x.pipelines.size() != codes_pipelines(member)) throw std::logic_error("register_shutter: the pipelines' numbers");
    codes_step::add_pipelines(x, member.bits, false, middle);
    if (!member.glass) x.judge = loop::judge_row_cells;
  }
  if (member.with.cards) {
    if (x.pipelines.size() != card_pipelines(member)) throw std::logic_error("register_shutter: the cards' pipelines");
    std::ranges::copy(moment_step::modules(), std::back_inserter(x.modules));
    std::ranges::copy(moment_step::pipelines(), std::back_inserter(x.pipelines));
    kernel(lookup, "csCards");
    const auto upright = regions::shaders::shutter_upright(), upright_one = regions::shaders::shutter_one_upright(), upright_shown = regions::shaders::shutter_shown_upright();
    x.modules.insert(x.modules.end(), {upright, upright_one, upright_shown});
    for (const auto& [module, of] : {std::pair{upright, "shutter."}, {upright_one, "shutter.one."}, {upright_shown, "shutter.shown."},
                                     {lookup, "shutter.leaning."}, {lookup_one, "shutter.one.leaning."}, {lookup_shown, "shutter.shown.leaning."}})
      for (const char* entry : kCardKernels) kernel(module, entry, of);
  }
  const U lines_first = U(x.pipelines.size());
  const std::shared_ptr<const gpu::ShaderModule> lines[] = {regions::shaders::shutter_lines(), regions::shaders::shutter_one_lines(), regions::shaders::shutter_shown_lines()};
  x.modules.insert(x.modules.end(), std::begin(lines), std::end(lines));
  std::ranges::copy(lines_step::pipelines(lines), std::back_inserter(x.pipelines));
  images_step::with_images(x);
  x.plan = [member](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(nodes, pc, member); };
  x.sizes = [member](const SizeContext& c) { return sizes(c, member); };
  x.cpu = [member](const CpuContext& c) { upload(c, member); };
  x.record = [member, lines_first, orders = std::array{order(member, false, false), order(member, true, false), order(member, false, true), order(member, true, true)}](RecordContext& c) {
    record(c, member, orders[(c.nodes.front()->inputs[Pictures].empty() ? 0 : 1) + (regions::FrameContext::from(c.frame).description->scene3->lines.empty() ? 0 : 2)], lines_first);
  };
  x.fits = [glass = member.glass, middle, cards = member.with.cards](const FitContext& c) {
    if (!fits_views(c, middle)) return false;
    if (middle && !c.within("copies in the shutter's own view", regions::FrameContext::from(c.frame).producers.view->view3d.list->copied.size(), 0)) return false;
    if (!cards && pictures_of(c.frame)) return c.within("cards read as pictures", 1, 0);
    return fits(c) && (glass || (raster_step::fits(c) && c.within("surfaces that change shape", changing_shapes(*regions::FrameContext::from(c.frame).description->scene3), 0)));
  };
  return x;
}

}  // namespace

namespace shutter_step {
namespace {
// Whether some card that the views have is display-referred.
bool display_cards(const void* frame) {
  const auto& f = regions::FrameContext::from(frame);
  const auto& cards = f.description->scene3->cards;
  const CardPictures* all = f.producers.view->pictures.at(0);
  for (U c = 0; c < cards.size(); ++c)
    if (cards[c].domain == schema::RadiometricDomain::DisplayReferred && !(all && all->has(c))) return true;
  return false;
}
}  // namespace
namespace {
// Whose colour is shown as it is: of a painted surface, too, whose draw sends light.
bool shown_as_it_is(const scene::Draw3& d) { return d.domain == schema::RadiometricDomain::DisplayReferred || (d.shader && d.shader->point == schema::ShaderPoint::PaintedSurface); }
}  // namespace
Lights lights_of(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  const auto lit = [](const auto& c) { return c.domain == schema::RadiometricDomain::SceneReferred; };
  if (std::ranges::none_of(s.runs, [](const auto& placed) { return placed.run->lit; }) && std::ranges::none_of(s.cards, lit) && std::ranges::none_of(s.lines, lit)) return Lights::Shown;
  const bool display = std::ranges::any_of(s.runs, [](const auto& placed) { return placed.run->display || (placed.run->shaded && std::ranges::any_of(placed.run->draws, shown_as_it_is)); }) || display_cards(frame);
  return display ? Lights::Two : Lights::Lit;
}
bool display_glass(const void* frame) {
  const auto& s = *regions::FrameContext::from(frame).description->scene3;
  return display_cards(frame) || std::ranges::any_of(s.runs, [&](const auto& placed) {
    return (placed.run->display || placed.run->shaded) && std::ranges::any_of(placed.run->draws, [&](const scene::Draw3& d) { return d.translucent && shown_as_it_is(d); });
  });
}
bool changes(const scene::Draw3& d) {
  if (d.copied) return scene::rows_move(d);
  return scene::shape_changes(d);
}
std::uint64_t changing_shapes(const scene::Scene3& s) {
  std::uint64_t n = 0;
  for (const auto& placed : s.runs)
    if ((placed.run->formula || placed.run->sampled || placed.run->copied) && placed.run->steps > 1) n += std::uint64_t(std::ranges::count_if(placed.run->draws, changes));
  return n;
}
const scene::CameraStep& camera_of(const void* frame, U step) {
  const auto& cameras = regions::FrameContext::from(frame).description->view->steps;
  return cameras[std::min<std::size_t>(step, cameras.size() - 1)];
}
bool fits_views(const FitContext& c, bool middle) {
  const auto& f = regions::FrameContext::from(c.frame);
  if (middle != (scene::moving_steps(*f.description) == 3)) return c.within("a frame described otherwise than for this many views", 1, 0);
  return true;
}
float range_of(const scene::CameraStep& c) {
  if (c.projection == schema::Projection::Perspective) return 0;
  return c.near > 0 ? std::clamp((c.far - c.near) / c.near, 1.f, 1e4f) : 1e4f;
}
float depth_range(const void* frame, U step) { return view3d::depth_range(*regions::FrameContext::from(frame).description->view, step); }
// How far a pixel's light may lie apart for one look to be its picture (alike.slang's apartOnScreen), where nothing moves far: in films'
// frames a look at each place then differs by 8 codes of 8 bits or more in under 1 % of the pixels, and no eye tells the two apart in motion.
constexpr float kApartOnScreen = 1;
// And how far that is, px over the shutter: where an edge goes farther a pixel's places have seen nearly the same light.
constexpr float kSlow = 2;
Params params_of(const void* frame, U width, U height, U steps, const ShutterOptions& with) {
  const auto& f = regions::FrameContext::from(frame);
  const float scale = float(f.height()) / 2160;  // the distances are a 4K picture's
  const bool middle = steps == 3;
  Params p{width, height, tiles(width), tiles(height), 5 * scale, tolerance(f.height()), kMost, middle ? 8u : 4u, middle ? 1 : kViews, with.follows || middle ? kFollows : 0, with.fits, (width - f.width()) / 2, 2 * scale, 0, {}, {}, {}, kApartOnScreen, kSlow, std::max(1.F, float(std::min(f.width(), f.height())) / 1080), 0};
  if (f.settings.moving_places == schema::MovingPlaces::full) p.slow = std::numeric_limits<float>::max();
  if (f.settings.moving_places == schema::MovingPlaces::none) p.slow = 0;
  const auto& eye = camera_of(frame, part(0, steps).step);
  if (eye.projection == schema::Projection::Perspective) p.far = eye.near / (eye.far - eye.near);  // prepare.cpp's projection
  for (U v = 0; v < kViews; ++v) {
    const Part of = part(v, steps);
    std::ranges::copy(raster_depth(camera_of(frame, of.step)), p.depth + 2 * v);
    p.range[v] = depth_range(frame, of.step);
    p.time[v][0] = of.at, p.time[v][1] = of.begin, p.time[v][2] = of.end;
  }
  return p;
}
// poses.slang's Posed, with which the stream of a view in the middle begins; a word for each draw after it, then the poses.
struct Posed {
  U rows, ends;
  float tolerance;
  U draws, width, height;
  float range;
  U target;
};
static_assert(sizeof(Posed) == 32);
Address rows_in(const ShutterData& s) { return (sizeof(Posed) + 4 * s.poses.draws.size() + 15) / 16 * 16; }
constexpr U kAtRest = 1u << 24, kBends = 255u << 24;  // poses.slang's
constexpr U kMostPoses = 254;
// Of one view the kernels read a Posed's head, also where no draw has poses: lines alone may move, or copies.
bool posed_of(const ShutterData& s) { return s.view->view3d.steps3d == 3; }
Address ends_in(const ShutterData& s, U view) {
  if (posed_of(s)) return rows_in(s) + s.poses.rows.size() * sizeof(PoseRows);
  return s.motions[view].size() * sizeof(DrawMotion);
}
Address motion_bytes(const ShutterData& s, U view) {
  return std::max<Address>(sizeof(DrawMotion), ends_in(s, view) + s.ends[view].size() * sizeof(DrawEnds));
}
void put_motions(const ShutterData& s, U view, std::array<U, 2> extent, std::span<std::byte> to) {
  const auto &motions = s.motions[view];
  auto ends = s.ends[view];
  for (DrawEnds& m : ends) {
    widen(m.clip, s.view->width, s.view->height, extent, s.margin);
    m.extent = extent[0] | extent[1] << 16;
  }
  if (posed_of(s)) {
    const Posed head{U(rows_in(s)), U(ends_in(s, view)), tolerance(s.view->height), U(s.poses.draws.size()), s.view->width + 2 * s.margin, s.view->height + 2 * s.margin, range_of(s.view->source->view->steps.at(1 % s.view->source->view->steps.size())), extent[1] << 16 | extent[0]};
    std::memcpy(to.data(), &head, sizeof head);
    std::vector<U> sets(s.poses.draws.size());
    for (std::size_t i = 0; i < sets.size(); ++i) {
      const auto& [first, count] = s.poses.draws[i];
      if (count > kMostPoses || first >> 24) throw std::length_error("shutter: more poses than a pixel's word tells");
      sets[i] = count ? count << 24 | first : kAtRest;
    }
    for (std::size_t k = 0; k < s.changing.size(); ++k) sets[s.changing[k]] = kBends | U(k);
    std::memcpy(to.data() + sizeof head, sets.data(), sets.size() * 4);
    // Where the frame begins `margin` px in, as ShutterData has it for the motions.
    std::vector<PoseRows> rows = s.poses.rows;
    for (PoseRows& r : rows) {
      for (float* row : {r.x, r.y})
        for (int k = 0; k < 4; ++k) row[k] = float(double(row[k]) + double(s.margin) * r.w[k]);
      for (float* row : {r.x, r.y, r.w, r.depth}) row[3] = float(double(row[3]) - double(s.margin) * (double(row[0]) + row[1]));
    }
    if (!rows.empty()) std::memcpy(to.data() + rows_in(s), rows.data(), rows.size() * sizeof(PoseRows));
    if (!ends.empty()) std::memcpy(to.data() + ends_in(s, view), ends.data(), ends.size() * sizeof(DrawEnds));
    return;
  }
  if (!motions.empty()) std::memcpy(to.data(), motions.data(), motions.size() * sizeof(DrawMotion));
  if (!ends.empty()) std::memcpy(to.data() + motions.size() * sizeof(DrawMotion), ends.data(), ends.size() * sizeof(DrawEnds));
}
void shape_uses(PassTemplate& p, const NodeShape& node, U stage) {
  const auto& surfaces = node.inputs[Surfaces];
  for (U e = 0; e < surfaces.size(); ++e)
    if (surfaces[e].first_same == e) p.uses.push_back({SlotRef::input(Surfaces, std::int32_t(e)), Read, stage});
}
gpu::RenderPipelineDesc shape_pipeline(bool ways) {
  auto p = raster_step::pipeline(ways ? "shutter.shape.ways" : "shutter.shape");
  p.module = shaders::view_shape(), p.vertex = "vsShape", p.fragment = ways ? "fsShapeWays" : "fsShape";
  if (ways) p.colors = {{gpu::Format::RGBA16Float}, {gpu::Format::RGBA16Float}};
  return p;
}
gpu::RenderPipelineDesc shape_copies_pipeline(bool ways) {
  auto p = shape_pipeline(ways);
  p.module = shaders::view_shape_copies(), p.label = "shutter.shape.copies";
  return p;
}
Address shape_meshes(const FrameData& f) { return std::max<Address>(1, f.set->meshes.size()) * sizeof(abi::Mesh); }
CopiedChunks copied_chunks(const RecordContext& c, const gpu::PassEncoder& e) {
  const auto& view = *regions::FrameContext::from(c.frame).producers.view;
  const auto& list = c.nodes.front()->inputs.at(Surfaces);
  if (view.view3d.list->copied.empty()) return {};
  const Address product = e.address(Named{c}.use(SlotRef::input(Surfaces, std::int32_t(list.size()) - 1)));
  return {view.chunk_count(), product + 4 * Address(Copies::of_frame(c.frame, view).head.chunks_at)};
}
// Where a surface's corners are: its points at each step, and the triangles among them; none where they cannot be pinned.
struct Streams { Address points = 0, corners = 0; };
static Streams streams_of(RecordContext& c, const gpu::PassEncoder& e, const DrawList::Surface& surface, U step) {
  const auto& data = *regions::FrameContext::from(c.frame).producers.view;
  const auto& list = c.nodes.front()->inputs.at(Surfaces);
  std::size_t same = 0;
  while (list[same].node != list[surface.group].node) ++same;
  const Address at = e.address(c.use(SlotRef::input(Surfaces, std::int32_t(same))));
  if (!surface.is_mesh()) return {at, at + surface.triangles(step)};
  const gpu::Pin faces = data.residents()->pin(c, data.residence->faces.at(surface.faces));
  return {at, faces.ok() ? faces.address : 0};
}
static bool put_shape_meshes(RecordContext& c, std::span<std::byte> to) {
  const auto& data = *regions::FrameContext::from(c.frame).producers.view;
  const std::span<const Address> kept = data.residents()->pin(c);
  if (kept.size() != data.residents()->size()) return false;
  for (std::size_t i = 0; i < data.set->meshes.size(); ++i) {
    const Address mesh = kept[data.residence->meshes[i]];
    const abi::Mesh m{mesh, mesh + data.set->meshes[i].packed.index_offset};
    std::memcpy(to.data() + i * sizeof m, &m, sizeof m);
  }
  return true;
}
Address bent_bytes(const ShutterData& s) { return std::max<Address>(1, s.changing.size()) * sizeof(ChangingShape) + shape_meshes(*s.view); }
bool put_bent(RecordContext& c, const gpu::PassEncoder& e, SlotRef motions, std::span<std::byte> table, Address at) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& s = *f.producers.shutter;
  const auto& data = *s.view;
  const Address meshes = s.changing.size() * sizeof(ChangingShape), ends = e.address(Named{c}.use(motions)) + ends_in(s, 0);
  bool copies = false;
  for (std::size_t i = 0; i < s.changing.size(); ++i) {
    const U draw = s.changing[i];
    ChangingShape b{.ends = ends + i * sizeof(DrawEnds), .ahead = -1};
    if (f.description->scene3->draw(draw).copied) {
      const Copies& all = Copies::of_frame(c.frame, data);
      const Address product = e.address(Named{c}.use(SlotRef::input(Surfaces, std::int32_t(c.nodes.front()->inputs.at(Surfaces).size()) - 1)));
      b.now = product + all.places_of(1), b.from = product + all.places_of(0), b.to = product + all.places_of(2), b.indices = at + meshes, b.first = ~0u;
      copies = true;
    } else {
      const auto* surface = data.view3d.list->surface(draw);
      const Streams in = streams_of(c, e, *surface, 1);
      if (!in.corners) return false;
      b.now = in.points + surface->vertices(1), b.from = in.points + surface->vertices(0), b.to = in.points + surface->vertices(2), b.indices = in.corners;
      b.first = std::max(1u, data.triangle_ids().first.at(draw)) - 1;
    }
    std::memcpy(table.data() + i * sizeof b, &b, sizeof b);
  }
  return !copies || put_shape_meshes(c, table.subspan(meshes));
}
void record_shapes(RecordContext& c, gpu::Pipeline* pipeline, gpu::Pipeline* copies, U view, U steps, U width, U height, bool translucent, U under) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& s = *f.producers.shutter;
  const auto& data = *f.producers.view;
  const bool ways = steps == 3;
  const gpu::Attachment both[] = {{.use = 0}, {.use = 1}, {.use = 2, .store = false}}, one[] = {{.use = 0}, {.use = 1, .store = false}};
  const std::span<const gpu::Attachment> targets = ways ? std::span<const gpu::Attachment>(both) : one;
  const bool any = std::ranges::any_of(s.changing, [&](U draw) { return f.description->scene3->draw(draw).translucent == translucent; });
  auto* e = c.list.render(c.pass, targets, s.changing.empty() ? gpu::RenderArea{} : gpu::RenderArea{0, 0, width, height});
  if (!e) return;
  const Part p = part(view, steps);
  const Address nearest = under ? e->handle(c.uses.back()[0]) : 0;
  for (std::size_t i = 0; any && i < s.changing.size(); ++i) {
    const U draw = s.changing[i];
    if (f.description->scene3->draw(draw).translucent != translucent || f.description->scene3->draw(draw).copied) continue;
    const auto* surface = data.view3d.list->surface(draw);
    const auto& models = f.description->scene3->draw(draw).model;
    const auto [streams, corners] = streams_of(c, *e, *surface, p.step);
    if (!corners) return;  // the recording is refused
    const bool mirrored = ClipOf(*f.description, data.width, data.height, p.step).mirrors(models[models.size() == 1 ? 0 : p.step]);
    const ShapePush push{e->address(c.uses[targets.size()][0]) + ends_in(s, view) + i * sizeof(DrawEnds),
                         streams + surface->vertices(p.step), streams + surface->vertices(p.from), streams + surface->vertices(p.to),
                         corners, p.scale, draw_code(draw),
                         data.view3d.double_sided(draw) ? 0u : 1u + mirrored, under, steps == 3 ? -1.f : steps == 2 ? .5f : 0.f, 0, under == 1 ? nearest : 0, under == 2 ? nearest : 0};
    e->draw(pipeline, &push, sizeof push, surface->indices());
  }
  // All copies there are, those that stand still too, each where its place at the three steps says.
  const auto moving = std::ranges::find_if(s.changing, [&](U draw) { return f.description->scene3->draw(draw).copied && f.description->scene3->draw(draw).translucent == translucent; });
  if (moving != s.changing.end()) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty() || !put_shape_meshes(c, row.bytes)) return;  // the recording is refused
    const Copies& all = Copies::of_frame(c.frame, data);
    const U product = Named{c}.use(SlotRef::input(Surfaces, std::int32_t(c.nodes.front()->inputs.at(Surfaces).size()) - 1));
    const Address at = e->address(product);
    ShapeCopiesPush push{e->address(c.uses[targets.size()][0]) + ends_in(s, view) + Address(moving - s.changing.begin()) * sizeof(DrawEnds),
                         at + 4 * Address(all.head.chunks_at), row.address, at + all.places_of(p.step), at + all.places_of(p.from), at + all.places_of(p.to),
                         0, all.head.bits, p.scale, under, ways ? -1.f : 0.f, 0, under == 1 ? nearest : 0, under == 2 ? nearest : 0};
    using Kind = DrawList::Copied::Kind;
    for (const Kind kind : {Kind::Opaque, Kind::Holes, Kind::Fading, Kind::Glass}) {
      if ((kind >= Kind::Fading) != translucent || all.head.first_unit[U(kind)] == all.head.first_unit[U(kind) + 1]) continue;
      push.first = all.head.first_chunk[U(kind)] << push.bits;
      e->drawIndirect(copies, &push, sizeof push, product, U(kind) * 16);
    }
  }
  e->end();
}
}  // namespace shutter_step

float depth_range(const scene::View& view, U step) {
  const auto& c = view.steps[std::min<std::size_t>(step, view.steps.size() - 1)];
  if (c.projection == schema::Projection::Perspective) return 0;
  return c.near > 0 ? std::clamp((c.far - c.near) / c.near, 1.f, 1e4f) : 1e4f;
}
std::array<U, 2> shutter_steps(U steps) { return {part(0, steps).step, part(1, steps).step}; }
std::uint32_t most_margin(std::uint32_t height) { return tiles((128 * height + 1079) / 1080) * kTile; }

std::string shutter_refuses(const scene::FrameDescription& d, U width, U height) {
  if (!d.scene3 || !d.view || !width || !height) return "it has no 3D";
  if (const std::size_t n = d.scene3->draw_count + d.scene3->cards.size(); n > kCodedDraws)
    return "it has " + std::to_string(n) + " things in 3D, and at most " + std::to_string(kCodedDraws) + " are told apart (copies of one thing count once)";
  // What lies in the air before a thing at a moment is not asked there yet.
  if (!d.scene3->densities.empty()) return "it has light or mist in the air, which isn't looked up in two views yet";
  const U margin = most_margin(height);
  // Every pixel may be listed then, 256 to a group of one dispatch.
  if (d.overlay.size() > 1 && Address(width) * height > Address(65535) * 256) return "the picture is too large under 2D that changes while the shutter is open";
  if (width > 32768 || height > 32768 || Address(tiles(width + 2 * margin)) * tiles(height + 2 * margin) > 65535) return "the picture is too large";
  return "";
}
bool shutter_draws(const scene::FrameDescription& d, U width, U height) { return shutter_refuses(d, width, height).empty(); }

ShutterData::ShutterData(std::shared_ptr<const FrameData> data, bool wide, bool glows, U more) : view(std::move(data)) {
  const auto& f = *view;
  const auto& v = f.view3d;
  const U views = v.steps3d == 3 ? 1 : kViews, widest = widest_margin(f.width, f.height, views == 1);
  double longest = 0;  // of the ways from a view's instant to its half's ends
  // Two px more, for the reads between pixels.
  const auto margin_of = [&](double way) { return std::min(widest, tiles(U(std::min(way + 2, 65535.))) * kTile); };
  bool unknown = false;
  const auto still = [](const DrawMotion& m) { return std::ranges::all_of(std::as_bytes(std::span(&m, 1)), [](std::byte b) { return b == std::byte{}; }); };
  const Part parts[kViews] = {part(0, v.steps3d), part(1, v.steps3d)};
  const ViewPart own[kViews] = {{parts[0].step, parts[0].from, parts[0].to}, {parts[1].step, parts[1].from, parts[1].to}};
  std::vector<U> moving_glass;
  if (wide && views == 2) {
    const auto differs = [&](const auto& call) {
      return call && call->moments() > 1 && call->values_at(own[0].at) != call->values_at(own[1].at);
    };
    for (const auto& placed : f.source->scene3->runs) {
      if (!placed.run->shaded || placed.run->steps == 1) continue;
      U draw = placed.first;
      for (const auto& d : placed.run->draws) {
        if (differs(d.shader) || differs(d.cut_shader)) {
          if (d.translucent && (f.source->view->steps.size() > 1 || d.model.size() > 1 || changes(d))) moving_glass.push_back(draw);
          auto& bits = paint[d.translucent];
          if (bits.empty()) bits.resize((f.source->scene3->draw_count + 31) / 32);
          bits[draw / 32] |= 1u << (draw % 32);
        }
        ++draw;
      }
    }
  }
  if (views == 1) poses = prepare_poses(*f.source, f.width, f.height);
  auto both = views == 1 ? std::vector<std::vector<DrawMotion>>{} : prepare_motions(*f.source, f.width, f.height, own);
  // Of what the camera alone moves.
  const bool camera = f.source->view->steps.size() > 1;
  std::vector<U> standing, going;
  StillBoxes boxes;
  for (const U draw : v.list->order) {
    const auto& model = f.source->scene3->draw(draw).model;
    if (v.list->surface(draw) || model.size() != 1) {
      going.push_back(draw);
      continue;
    }
    if (!camera) continue;
    const scene::Pose& at = model.front();
    std::array<double, 12> place;
    for (std::size_t c = 0; c < 3; ++c)
      for (std::size_t k = 0; k < 3; ++k) place[3 * c + k] = at.turn[4 * c + k];
    for (std::size_t k = 0; k < 3; ++k) place[9 + k] = at.at[k] - f.source->scene3->origin[k];
    standing.push_back(draw), boxes.add(f.mesh(draw).bounds, place);
  }
  boxes.close();
  for (U k = 0; k < views; ++k) {
    const Part& p = parts[k];
    if (views > 1) motions[k] = std::move(both[k]);
    const auto holds = [&](U draw) { return views == 1 ? !poses.draws[draw].count : still(motions[k][draw]); };
    const ClipOf clip(*f.source, f.width, f.height, p.step);
    const double reach = glows && k == 0 ? std::max(p.at, 1 - p.at) / (p.end - p.begin) : p.reach();
    const auto way_of = [&](const regions::Box& box, const float (&to)[16], U draw, bool round_others = false) {
      return longest_way(box, to, f.width, f.height, widest, [&](double x, double y, double z) {
        double most = 0;
        if (views == 1) {
          for (const PoseRows& r : std::span(poses.rows).subspan(poses.draws[draw].first, poses.draws[draw].count))
            for (const double by : shift(r.x, r.y, r.w, x, y, z)) most = std::max(most, std::fabs(by));
          return most;
        }
        const auto& end = motions[k][draw].end;
        const auto a = shift(end[0][0], end[0][1], end[0][2], x, y, z), b = shift(end[1][0], end[1][1], end[1][2], x, y, z);
        return std::max(std::fabs(b[0] - a[0]), std::fabs(b[1] - a[1])) * p.scale * reach;
      }, round_others);
    };
    const auto longest_of = [&](const regions::Box& box, const float (&to)[16], U draw) { longest = std::max(longest, way_of(box, to, draw)); };
    const auto place = [&](const scene::Pose& at, float (&to)[16]) { std::ranges::copy(clip(at), to); };
    float world[16];
    scene::Pose origin{scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    origin.at = f.source->scene3->origin;
    place(origin, world);
    if (!standing.empty() && !holds(standing.front()))
      boxes.visit([&](const regions::Box& box) { return margin_of(way_of(box, world, standing.front(), true)) > margin_of(longest); },
                  [&](std::size_t i) {
                    float to[16];
                    place(f.source->scene3->draw(standing[i]).model.front(), to), longest_of(f.mesh(standing[i]).bounds, to, standing[i]);
                  });
    for (U draw : going) {
      if (holds(draw) && !(v.list->surface(draw) && changes(f.source->scene3->draw(draw)))) continue;
      if (v.list->surface(draw)) {
        unknown = true;
        continue;
      }
      const auto& models = f.source->scene3->draw(draw).model;
      float to[16];
      place(models[models.size() == 1 ? 0 : p.step], to);
      longest_of(f.mesh(draw).bounds, to, draw);
    }
    for (const auto& card : v.cards) {
      if (holds(card.draw)) continue;
      regions::Box box{{INFINITY, INFINITY, 0}, {-INFINITY, -INFINITY, 0}};
      for (const auto& g : std::span(v.glyphs).subspan(card.first_glyph, card.glyphs))
        for (int corner = 0; corner < 4; ++corner)
          for (int axis = 0; axis < 2; ++axis) {
            const float at = g.xf[axis] * g.box[corner & 1 ? 2 : 0] + g.xf[2 + axis] * g.box[corner & 2 ? 3 : 1] + g.xfe[axis];
            box.lo[axis] = std::min(box.lo[axis], at), box.hi[axis] = std::max(box.hi[axis], at);
          }
      longest_of(box, v.card(p.step, card.draw).mvp, card.draw);
    }
  }
  for (const auto& c : v.list->copied)  // where they stand the GPU alone knows
    unknown |= changes(f.source->scene3->draw(c.draw)) || (views == 1 ? poses.draws[c.draw].count != 0 : !still(motions[0][c.draw]) || !still(motions[1][c.draw]));
  margin = margin_of(longest);
  // A lookup can follow the first view's motion through the whole shutter, up to three times as far
  // as through its own half. Where the margin was capped or the motion is unknown, assume no separation.
  if (const auto* pictures = f.pictures.at(0); pictures && pictures->planes.size() > CardPictures::kPlaneBits && (unknown || longest > 0 || !f.source->scene3->lines.empty())) {
    auto shared = std::make_shared<CardPictures>(*pictures);
    const bool bounded = !unknown && margin < most_margin(f.height) && f.source->scene3->lines.empty();
    allow_lookup(*shared, bounded ? 3 * margin : f.width + f.height + 2 * most_margin(f.height));
    shared_bits = std::move(shared);
  }
  if (unknown) margin = std::max(margin, usual_margin(f.height));
  if (wide) margin = room_of(f.width, f.height, margin, views == 1);
  margin += tiles(more) * kTile;
  // A pane can arrive clear of its first footprint, even from outside the frame. Mark both the
  // second view's source tiles and the places that read them. With fixed projected w the displacement
  // is affine in pixel and depth, so extrema over a clipped box are at the corners. Where the shape
  // is known only on the GPU, or perspective makes this bound unsafe, open the whole second view.
  if (!moving_glass.empty()) {
    const U across = tiles(f.width + 2 * margin), down = tiles(f.height + 2 * margin);
    const auto& p = parts[1];
    const ClipOf clip(*f.source, f.width, f.height, p.step);
    swept.resize((across * down + 31) / 32);
    for (U draw : moving_glass) {
      const auto& d = f.source->scene3->draw(draw);
      const auto& ends = motions[1][draw].end;
      const auto projective = [](const auto& e) { return e[2][0] != 0 || e[2][1] != 0 || e[2][2] != 0; };
      if (d.copied || d.kind != scene::Draw3::Kind::Mesh || projective(ends[0]) || projective(ends[1])) {
        std::ranges::fill(swept, ~0u);
        break;
      }
      float to[16];
      std::ranges::copy(clip(d.model[d.model.size() == 1 ? 0 : p.step]), to);
      double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
      const double bound = longest_way(f.mesh(draw).bounds, to, f.width, f.height, widest, [&](double x, double y, double z) {
        const auto a = shift(ends[0][0], ends[0][1], ends[0][2], x, y, z), b = shift(ends[1][0], ends[1][1], ends[1][2], x, y, z);
        for (U k = 0; k < 2; ++k) {
          const double at = (k ? y : x) + margin, reach = std::abs(b[k] - a[k]) * p.scale * p.reach() + 3;  // the filter too
          lo[k] = std::min(lo[k], at - reach), hi[k] = std::max(hi[k], at + reach);
        }
        return 0.;
      }, true);
      if (!std::isfinite(bound)) {
        std::ranges::fill(swept, ~0u);
        break;
      }
      for (U y = U(std::clamp(lo[1] / kTile, 0., double(down))); y < down && y * kTile <= hi[1]; ++y)
        for (U x = U(std::clamp(lo[0] / kTile, 0., double(across))); x < across && x * kTile <= hi[0]; ++x) {
          const U tile = y * across + x;
          swept[tile / 32] |= 1u << (tile % 32);
        }
    }
  }
  // The same motions where the frame begins `margin` px in: with x = x' - margin, and all of it moved by as much.
  for (auto& view_motions : motions) {
    const DrawMotion* after = nullptr;  // the last one's, which the next is often the same as
    DrawMotion was;
    for (auto& m : view_motions) {
      if (after && std::memcmp(&m, &was, sizeof m) == 0) {
        m = *after;
        continue;
      }
      was = m;
      for (auto& e : m.end) {
        for (int row : {0, 1})
          for (int k = 0; k < 4; ++k) e[row][k] = float(double(e[row][k]) + double(margin) * e[2][k]);
        for (auto& row : e) row[3] = float(double(row[3]) - double(margin) * (double(row[0]) + row[1]));
      }
      after = &m;
    }
  }
  for (const auto& surface : v.list->surfaces)
    if (surface.steps() > 1 && changes(f.source->scene3->draw(surface.draw))) changing.push_back(surface.draw);
  for (const auto& c : v.list->copied)
    if (changes(f.source->scene3->draw(c.draw))) changing.push_back(c.draw);
  std::ranges::sort(changing);
  for (U k = 0; k < views && !changing.empty(); ++k) {
    ends[k] = prepare_ends(*f.source, f.width, f.height, changing, own[k]);
    for (auto& m : ends[k])
      for (auto& e : m.end)
        for (int row : {0, 1})
          for (int c = 0; c < 4; ++c) e[row][c] = float(double(e[row][c]) + double(margin) * e[2][c]);
    if (views > 1)
      for (U draw : changing) motions[k][draw].end[0][2][3] = kChanges;
  }
}

void register_shutter(Registry& r, const ShutterOptions& with) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter: " + error); };
  const auto *view = r.kind("engine.view3d"), *composite = r.kind("engine.composite");
  if (!view || !composite || !with.fits || with.fits > kGiven) throw std::logic_error("register_shutter: after the view's and the composite's kinds, for 1 to 64 motions");
  NodeKind k;
  k.id = kShutter;
  k.stage = composite->stage;
  k.conversion = composite->conversion;
  k.inputs = {view->inputs.at(0), composite->inputs.at(1), view->inputs.at(1)};
  k.params = {composite->params.at(0), composite->params.at(1), composite->params.at(2), view->params.at(0), view->params.at(1), {"steps", ParamType::U32}};
  k.output = composite->output;
  require(r.add_kind(std::move(k), &error));

  ensure_surface_forms(r), regions::add_package_picture(r);
  // Two members, the first for the frames without a transparent surface, a card or a surface that changes its shape
  // (graph::Executable::fits).
  for (const bool one : {false, true}) for (const bool middle : {false, true}) for (const bool glass : {false, true}) {
    if ((one && !with.middle) || (middle && !one)) break;
    const Member member = member_of(with, glass, middle);
    Implementation i;
    i.kind = kShutter;
    i.id = id_of(member, one);
    i.group = one ? kOneView : kTwoViews;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
               {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
               {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }}};
    if (glass) {
      i.needs.push_back({"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }});
      i.needs.push_back({"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }});
    }
    i.forms = {regions::kPackagePicture, "", {surface_forms(), {regions::kOverlay, regions::kOverlayTiled}, {coverage2d::kLayerForm}}};
    i.exec = executable(member);
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kShutter, gpu::DeviceClass::VulkanCore, {with.middle ? kOneView : kTwoViews}, &error));
}

std::vector<FusedForm> shutter_codes(const Registry& r, const ShutterOptions& with) {
  std::vector<FusedForm> out;
  for (const U bits : codes_step::kBits) {
    for (const bool one : {false, true}) for (const bool middle : {false, true}) for (const bool other : {false, true}) {
      if ((one && !with.middle) || (middle && !one)) break;
      const Member member = member_of(with, other, middle, bits);
      out.push_back(codes_step::form(kShutter, one ? kOneView : kTwoViews, id_of(member, one), bits, executable(member)));
      if (r.kind(kShutterLookup))
        out.push_back(codes_step::form(kShutterLookup, one ? kOneViewGiven : kTwoViewsGiven, lookup_id(other, middle, one), bits, lookup_executable(other, middle, with, bits)));
    }
  }
  return out;
}
void register_shutter_codes(Registry& r, const ShutterOptions& with) {
  if (!r.kind(output_kind_id(OutputKind::Surface)) || !r.kind(output_kind_id(OutputKind::Surface10))) return;
  std::string error;
  for (FusedForm& f : shutter_codes(r, with))
    if (!r.add_fused(std::move(f), &error)) throw std::logic_error("register_shutter_codes: " + error);
}

}  // namespace palladion::render::view3d
