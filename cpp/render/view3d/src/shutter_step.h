// What engine.shutter, engine.shutter.motion and engine.shutter.lookup have in common: the constants and records of
// shaders/regions/shutter.slang, and what follows from a frame's description. Private to the three (shutter.h).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "palladion/graph/exec.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::shutter_step {
using U = std::uint32_t;
using Address = std::uint64_t;

inline constexpr U kViews = 2;
inline constexpr U kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kLists = 2 * 2;  // lists a tile: of layer and view, near and far
inline constexpr U kGeneral = 2;  // the kind of tile that searches
inline constexpr Address kList = 8 + 4 * kMost;
inline constexpr U kOverlays = 8;  // the most that a shutter has
inline constexpr Address kOverlayRef = 16;
struct Params {
  U width, height, tiles_across, tiles_down;
  float apart, tolerance;
  U most, least, views, glass, fits, margin;
  float close, far;
  float range[2];
  float depth[4];
};
static_assert(sizeof(Params) == 80);
struct Push {
  Address tables = 0, params = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  U flags = 0, which = 0;
  Address overlays = 0, varied = 0;
  Address picture = 0;
};
struct OverlayPush { Address to = 0, pixels = 0, tiles = 0; };
inline constexpr U kUnder = 8;  // flags
// csRefs' with given views, and what it writes: a view's ViewRef.
inline constexpr Address kGivenRef = 128;
struct GivenRef {
  Address to = 0, ow = 0;
  float at = 0, from = 0, until = 0, none = 0;
  Address samples = 0;
  U records = 0, index = 0;
  Address s = 0, motion = 0, glass_motion = 0, near = 0, glass_near = 0, glass = 0, display = 0, edge = 0, sharp_ow = 0, sharp_s = 0;
};
static_assert(sizeof(GivenRef) == 128);

// moved.slang's.
struct Moved {
  Address draws, chunks, rest, own;
  U width, height;
  float scale, tolerance, depth[2];
  U perspective, pad;
  Address k, s, more, near, motion, shapes;
};
static_assert(sizeof(Moved) == 112);

inline U tiles(U pixels) { return (pixels + kTile - 1) / kTile; }
// The widest margin of a view, 256 px at 4K, in whole tiles, and what one has that a surface of unknown extent is in.
inline U most_margin(U height) { return tiles((128 * height + 1079) / 1080) * kTile; }
inline U usual_margin(U height) { return tiles((48 * height + 1079) / 1080) * kTile; }
inline float tolerance(U height) { return 4 * float(height) / 2160; }  // px between motions that count as one
// Whether a pixel's light fits one texture, the rest of it being background (shutter.slang's ONE_LIGHT).
bool one_light(const void* frame);
// Whether a surface given as a formula has another shape at another step.
bool changes(const scene::Draw3&);

// A view in the middle of its half of the shutter. Step s opens at s / steps, so the shutter's end lies one past the last
// step: what moves goes on for that long as it went since the middle.
struct Part {
  U step, from, to;
  float scale, at, begin, end;
};
inline Part part(U view, U steps) {
  const U half = steps / 2;
  return {view * half + half / 2, view * half, view ? steps - 1 : half, view ? float(half) / float(half - 1) : 1.f,
          float(2 * view + 1) / 4, float(view) / 2, float(view + 1) / 2};
}
// A step's camera; and what draw_code.slang's depths of it are made with: of a range that begins at the eye, as fine as
// one 10,000 times as long as it is far away.
const scene::CameraStep& camera_of(const void* frame, U step);
float depth_range(const void* frame, U step);

// The Params of a node whose views have this size, margin and all.
Params params_of(const void* frame, U width, U height, U steps, U fits);

// A view's motions as its kernels read them: the draws', then the ends of those that change their shape.
Address motion_bytes(const ShutterData&, U view);
void put_motions(const ShutterData&, U view, std::span<std::byte> to);

// The pass that draws the motion of the draws that change their shape, those that are `translucent` or the others. Its uses
// in this order: the shapes and their depth, the motions, the view's records, each different surface given as a formula,
// and for `under` the texture of each pixel's nearest draw.
void record_shapes(graph::RecordContext&, gpu::Pipeline*, U view, U steps, U width, U height, bool translucent, bool under = false);
void shape_uses(graph::PassTemplate&, const graph::NodeShape&);  // the surfaces', after the first four
gpu::RenderPipelineDesc shape_pipeline();

/// A pass's uses by what they name.
struct Named {
  const graph::RecordContext& c;
  gpu::PassEncoder* e = nullptr;
  U use(graph::SlotRef s) const {
    const auto it = std::ranges::find(c.tmpl.uses, s, &graph::UseTemplate::slot);
    const auto i = std::size_t(it - c.tmpl.uses.begin());
    return it == c.tmpl.uses.end() || c.uses[i].empty() ? ~0u : c.uses[i][0];
  }
  Address address(graph::SlotRef s) const { const U u = use(s); return u == ~0u ? 0 : e->address(u); }
  Address handle(graph::SlotRef s) const { const U u = use(s); return u == ~0u ? 0 : e->handle(u); }
};

}  // namespace palladion::render::view3d::shutter_step

namespace palladion::render::view3d {
// engine.shutter.motion's kind, form and implementation (shutter_motion.cpp), register_shutter_lookup's first part.
void register_shutter_motion(graph::Registry&, std::uint32_t fits);
}  // namespace palladion::render::view3d
