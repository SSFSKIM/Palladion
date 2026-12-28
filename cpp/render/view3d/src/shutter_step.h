// What engine.shutter, engine.shutter.motion and engine.shutter.lookup have in common: the constants and records of
// shaders/regions/shutter.slang, and what follows from a frame's description. Private to the three (shutter.h).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "palladion/graph/exec.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/card_pictures.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::shutter_step {
using U = std::uint32_t;
using Address = std::uint64_t;

inline constexpr U kViews = 2;
inline constexpr U kTile = 16, kMost = 8, kGiven = 64, kLists = 2 * 2;  // lists a tile: of layer and view, near and far
// MotionLists: `kLists` lists a tile, then `kOwn` lists of a tile's own.
inline constexpr Address kOwn = 2 * kViews;
inline constexpr Address kList = 8 + 4 * kMost;
inline constexpr Address kThings = 8 + 5 * 4 * kMost;  // things.slang's, of one view in the middle
// The bytes a tile of ViewLists, of one view in the middle: the things that come to it, layer after layer; from kOwnThings on its
// own, the transparent layer's where a second view's would be; and after all tiles' the ways of what bends, pixel by pixel.
inline constexpr Address kOwnThings = 2 * kThings, kAllThings = 5 * kThings;
inline constexpr Address kWay = 12;  // poses.slang's Ways, of a pixel and layer
inline constexpr U kOverlays = 8;  // the most that a shutter has
constexpr bool overlays_fit(std::size_t n) { return n < 3 || n == 4 || n == kOverlays; }
// Two: the frame is described at its views' own instants (scene/moments.h); three: and in the middle, where one view stands.
constexpr bool steps_fit(U n) { return n == 2 || n == 3 || (n && n % 4 == 0); }
inline constexpr Address kOverlayRef = 16;
inline constexpr Address kRefsEnd = kOverlays * kOverlayRef + 16;  // after the views': the overlays, then the filter between texels
// shape.slang's.
struct ShapePush {
  Address ends, now, from, to, indices;
  float scale, code;
  U cull, under;
  float ahead;
  U none = 0;
  Address nearest = 0, given = 0;
};
struct ShapeCopiesPush {
  Address ends, chunks, meshes, now, from, to;
  U first, bits;
  float scale;
  U under;
  float ahead;
  U pad;
  Address nearest = 0, given = 0;
};
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, flags, fits, margin;
  float close, far;
  float range[2];
  float depth[4];
  float time[2][4];
  float apart_on_screen, slow, unit, unused;
};
inline constexpr U kLayered = 1, kFollows = 2, kSwept = 4, kTimedPaint = 8;  // Params' flags
static_assert(sizeof(Params) == 128);
struct Push {
  Address tables = 0, params = 0, views = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address overlays = 0, varied = 0;
  Address picture = 0, drawn = 0;
};
struct OverlayPush { Address to = 0, pixels = 0, tiles = 0; };
inline constexpr U kUnder = 8, kDisplayGlass = 16, kKept = 64;  // flags
// The pixels that are drawn after the others (shutter.slang's list, askPlaces and fileLate), and where a list's dispatch is.
inline constexpr Address kPixelHead = 48, kLateTiles = 16, kPlaces = 32;
constexpr Address pixels_bytes(U width, U height, Address tiles = 0) { return kPixelHead + (Address(width) * height + tiles) * 4; }
// A given view's ViewRef.
struct GivenRef {
  float at = 0, from = 0, until = 0, none = 0;
  Address samples = 0;
  U records = 0, index = 0;
  U whole_records = 0, layered = 0;
  Address whole_samples = 0;
  Address sharp_ow = 0, sharp_s = 0;  // the finished picture, of the first view alone
  Address ow = 0, s = 0, edge = 0, motion = 0, near = 0, glass_motion = 0, glass_near = 0, glass = 0, display = 0, whole_ow = 0, whole_s = 0, whole_edge = 0;
};
inline constexpr Address kGivenRef = sizeof(GivenRef);
static_assert(kGivenRef == 160);
// csRefs' with given views: seven words of 16 bytes of a record. All of one, in as many dispatches as that takes.
struct RefWords {
  Address to = 0, pad = 0;
  std::array<U, 28> words{};
};
static_assert(sizeof(RefWords) == 128);
template <class T>
void put_record(gpu::PassEncoder& e, gpu::Pipeline* refs, Address to, const T& record) {
  static_assert(sizeof(T) % 16 == 0);
  constexpr std::size_t kPart = 112;
  for (std::size_t at = 0;; at += kPart) {
    if (at + kPart > sizeof(T)) at = sizeof(T) - kPart;  // the last overlaps the one before
    RefWords p{to + at};
    std::memcpy(p.words.data(), reinterpret_cast<const std::byte*>(&record) + at, kPart);
    e.dispatch(refs, &p, sizeof p, 1);
    if (at + kPart == sizeof(T)) return;
  }
}

// motion.slang's.
struct MotionPush {
  Address draws = 0;
  U width = 0, height = 0;
  float scale = 0, tolerance = 0;
  Address own = 0;
  Address heads = 0, queues = 0, seen = 0;  // csMotionGlass'
  U target = 0;
  float range = 0;
  Address tiles = 0;
  Address color = 0, depth = 0, ow = 0, s = 0, motion = 0, near = 0, shapes = 0;
};
struct GlassPush {
  Address draws;
  U width, height;
  float scale, tolerance;
  Address own, seen;
  float range;
  U pad;
  Address near, solid, motion, shapes = 0;
};

// motion.slang's where the view stands in the middle of the shutter (POSED).
struct PosedPush {
  Address posed = 0, own = 0, heads = 0, queues = 0, seen = 0, ways = 0;
  Address color = 0, depth = 0, ow = 0, s = 0, motion = 0, near = 0, shapes = 0, shown = 0, deep = 0;
};
struct PosedGlassPush {
  Address posed, own, seen, ways;
  Address near, solid, motion, shapes, deep;
};
struct FinishGivenPush {
  Address tiles;
  U width, height;
  Address near, ow, s, whole_ow, whole_s, out_ow, out_s;
};

// moved.slang's.
struct Moved {
  Address draws, chunks, rest, own;
  U width, height;
  float scale, tolerance, depth[2];
  U flags, count;  // 1: in perspective; bits 1–2: how many layers; 8: paint bits follow chunks. How many chunks are the set's and the cards'
  Address tiles, copies;
  Address k, s, more, near, motion, shapes;
};
static_assert(sizeof(Moved) == 128);
// way_of.slang's: one of the draws that ShutterData::changing names, by what record_shapes draws it with. Its triangles are
// counted from the first of `indices`. Copies, whose corners go through their places, have them alone in
// the table of one view (put_bent).
struct ChangingShape {
  Address ends;                    // its DrawEnds
  Address now, from, to, indices;  // its vertices at the part's three steps, and its triangles at the first of them
  float ahead;                     // of 3 steps 1, of 2 a half, and else 0, where the ends are the steps `from` and `to` (Part::scale); -1: along a parabola
  U first = 0;                     // the number of its first triangle, less one; of copies ~0, and their places and the meshes in place of the rest (bent.slang)
};
static_assert(sizeof(ChangingShape) == 48);

// The same for one view in the middle (POSED).
struct PosedMoved {
  Address posed, chunks, rest, own, ways;
  float depth[2];
  U flags, count;
  Address tiles;  // csMovedUnder's
  Address copies;
  Address bent;  // a ChangingShape for each of ShutterData::changing (put_bent), or null
  Address k, s, more, near, motion;
};
// shutter_pose.slang's PosedRef, of a given view.
struct PosedRef {
  U pad[4]{};
  Address posed = 0, ways = 0;
  U pad2[12]{};
  Address shown = 0;
  U pad3[6]{};
};
static_assert(sizeof(PosedRef) == 112);

inline U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }
// The widest margin of a view, 256 px at 4K, in whole tiles, and what one has that a surface of unknown extent is in.
inline U usual_margin(U height) { return tiles((48 * height + 1079) / 1080) * kTile; }
// px between motions that count as one, over a view's part of the shutter: twice as much took a fence and the sky behind it for
// one thing, and its bars went the sky's way.
inline float tolerance(U height) { return 2 * float(height) / 2160; }
// Which lights a frame's surfaces send: radiance and what is shown as it is; or radiance alone (shutter.slang's ONE_LIGHT)
// or the other alone (NO_LIGHT), and then a pixel's fits one texture.
enum class Lights : U { Two, Lit, Shown };
Lights lights_of(const void* frame);
inline bool one_light(const void* frame) { return lights_of(frame) == Lights::Lit; }
// Whether the views have a layer of transparent surfaces and cards.
inline bool has_layer(const void* frame) {
  const auto& f = regions::FrameContext::from(frame);
  const auto& s = *f.description->scene3;
  return cards_in_views(s, f.producers.view->pictures.at(0)) || std::ranges::any_of(s.runs, [](const auto& placed) { return placed.run->seen_through(); });
}
// The frame's cards that no view has. Null too where none of them shows anything: then no product is an input.
inline const CardPictures* pictures_of(const void* frame) {
  const auto& of = regions::FrameContext::from(frame).producers;
  const CardPictures* all = of.shutter && of.shutter->shared_bits ? of.shutter->shared_bits.get() : of.view->pictures.at(0);
  return all && all->products() ? all : nullptr;
}
inline constexpr Address kCardsRef = (1 + 2 * (kViews + 1)) * kOverlayRef;  // shutter.slang's, after kRefsEnd
// Whether some transparent surface or card is display-referred.
bool display_glass(const void* frame);
// Whether a frame is described for as many views as a member draws it from: with a step in the middle of its shutter for one there.
bool fits_views(const graph::FitContext&, bool middle);
// Whether its motion follows from no matrix: a surface given as a formula that has another shape at another step, or copies whose
// rows place them otherwise then.
bool changes(const scene::Draw3&);
std::uint64_t changing_shapes(const scene::Scene3&);  // how many do

// A view's half of the shutter. Step s stands at (s + 1/2) / steps: of two steps each is in the middle of its half, and of
// a multiple of four none is, so the first view takes the one after its half's middle and the second the one before
// (graph::view_step). The half's first and last steps are half a step inside its ends: what moves goes on to them as it went between the two.
struct Part {
  U step, from, to;
  float scale, at, begin, end;
  // The longer of its ways from its instant to its half's ends, of the whole half.
  float reach() const { return std::max(at - begin, end - at) / (end - begin); }
};
constexpr U step_of(U view, U steps) { return view ? steps - 1 - steps / 4 : steps / 4; }
inline Part part(U view, U steps) {
  const U half = steps / 2, step = graph::view_step(view, steps);
  const float at = (float(step) + .5f) / float(steps), begin = float(view) / 2, end = float(view + 1) / 2;
  // prepare_motions() finds where the half's ends have a thing; what changes its shape goes as far as between the views.
  if (steps == 2) return {step, 0, 1, 1.f, at, begin, end};
  if (steps == 3) return {1, 0, 2, 1.f, .5f, 0, 1};  // one view in the middle of the whole (scene::with_middle)
  return {step, view * half, view * half + half - 1, float(half) / float(half - 1), at, begin, end};
}
// A step's camera; and what draw_code.slang's depths of it are made with: of a range that begins at the eye, as fine as
// one 10,000 times as long as it is far away.
const scene::CameraStep& camera_of(const void* frame, U step);
float depth_range(const void* frame, U step);

// The Params of a node whose views have this size, margin and all.
Params params_of(const void* frame, U width, U height, U steps, const ShutterOptions&);

// A view's motions as its kernels read them: the draws', then the ends of those that change their shape.
Address motion_bytes(const ShutterData&, U view);
Address ends_in(const ShutterData&, U view);  // where the latter begin
// `extent`: of the pictures that the view is drawn into, in which the frame begins a margin in.
void put_motions(const ShutterData&, U view, std::array<U, 2> extent, std::span<std::byte> to);

// The pass that draws the motion of the draws that change their shape, those that are `translucent` or the others. Its uses
// in this order: the shapes and their depth, the motions, its table, each different surface given as a formula and the copies,
// and for `under` the texture of each pixel's nearest draw: its code (1), or one more than it (2). For one view in the
// middle of the shutter (3 steps), which no frame with copies has, the shapes are two textures, fsShapeWays' of shape.slang,
// and the surfaces' pipeline is that one's.
void record_shapes(graph::RecordContext&, gpu::Pipeline* surfaces, gpu::Pipeline* copies, U view, U steps, U width, U height, bool translucent, U under = 0);
void shape_uses(graph::PassTemplate&, const graph::NodeShape&, U stage = gpu::kStageVertex | gpu::kStageIndirect);  // the surfaces', after the first four
gpu::RenderPipelineDesc shape_pipeline(bool ways = false), shape_copies_pipeline(bool ways = false);
/// Of a frame's copies, where the chunks are that follow `count` others in the triangles' numbers. All there are where nothing is copied.
struct CopiedChunks {
  U count = ~0u;
  Address chunks = 0;
};
CopiedChunks copied_chunks(const graph::RecordContext&, const gpu::PassEncoder&);
/// Bytes of the table that record_shapes writes: where the meshes are.
Address shape_meshes(const FrameData&);
/// For one view in the middle, whose pixels say their triangles: where the corners of each draw that changes its shape are at its three
/// steps. The table of the pass, which has shape_uses. False where something cannot be pinned: the recording is refused.
Address bent_bytes(const ShutterData&);
bool put_bent(graph::RecordContext&, const gpu::PassEncoder&, graph::SlotRef motions, std::span<std::byte> table, Address at);

/// A pass's slots by their names: one that it doesn't name, or that isn't there, fails the recording (RecordContext::use).
struct Named {
  const graph::RecordContext& c;
  gpu::PassEncoder* e = nullptr;
  U use(graph::SlotRef s) const { return c.use(s); }
  Address address(graph::SlotRef s) const { return c.address(*e, s); }
  Address handle(graph::SlotRef s) const { return c.handle(*e, s); }
  /// For a block that many passes push: 0 where this one doesn't name the slot. That its kernel doesn't read it either,
  /// nothing here checks.
  Address if_named(graph::SlotRef s) const { return c.names(s) ? address(s) : 0; }
  /// Of an element of `port`, an overlay in a pass that shows it: its pixels, or 0 where it is empty, and with them the tiles
  /// of a tiled one.
  Address overlay(U port, U element, U component) const {
    const auto of = [&](U k) { return graph::SlotRef::input(port, std::int32_t(element), k); };
    if (c.nodes.front()->inputs[port].size() <= element || (component == regions::OverlayTiles && !c.names(of(component)))) return 0;
    const graph::SlotAsk maybe{.may_be_missing = true};
    return component != regions::OverlayTiles || c.use(of(regions::OverlayPixels), maybe) == c.kNoUse ? c.address(*e, of(component), maybe) : address(of(component));
  }
};

}  // namespace palladion::render::view3d::shutter_step

namespace palladion::render::view3d {
// engine.shutter.glass' kind, form and implementation (shutter_glass.cpp).
void register_shutter_glass(graph::Registry&);
// engine.shutter.need's and engine.shutter.motion's kinds and implementations (shutter_motion.cpp), register_shutter_lookup's first part.
void register_shutter_motion(graph::Registry&, const ShutterOptions&);
// engine.shutter.lookup's members (shutter_lookup.cpp), or with `bits` their forms that end in an encoder's samples (codes_step.h).
graph::Executable lookup_executable(bool shapes, bool middle, const ShutterOptions&, std::uint32_t bits = 0);
const char* lookup_id(bool shapes, bool middle, bool one);  // `one`: of kOneViewGiven
// engine.crowd.asks' implementation (crowd_asks.cpp), register_crowd's first part.
void register_crowd_asks(graph::Registry&);
// engine.crowd.marks' (crowd_marks.cpp), register_crowd_marks' first part.
void register_crowd_marks_node(graph::Registry&);
// And engine.crowd.light's (crowd_light.cpp) and engine.crowd.cards' (crowd_cards.cpp).
void register_crowd_light(graph::Registry&);
void register_crowd_cards(graph::Registry&);
}  // namespace palladion::render::view3d
