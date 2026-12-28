// What a node's kernels read of the frame: around.slang's records.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/takes.h"

namespace palladion::render::sky {

inline constexpr std::uint32_t kPoints = 256, kBoxes = 64, kMoments = rays::kMoments, kMostKeys = 2;
inline constexpr std::uint32_t kMoved = 1, kOpen = 2, kParts = 4, kFront = 8, kKnotted = 16, kNoSky = 32, kFromFirst = 64, kOverShutter = 128;  // Frame::flags
inline constexpr std::uint32_t kNowBy = 2;  // of a key view's pixels, what moves is asked about at every second each way

struct SkyPoint {
  float way[3], x, y, weight;
  std::uint32_t moment;  // of the shutter's kMoments, a ray's where the light is asked for over all of it
  float pad;
};
static_assert(sizeof(SkyPoint) == 32);
struct KeyPlace {
  view3d::SurfaceCamera camera;
  float from[3], pad;
  float ahead[4], x[4], y[4];
};
static_assert(sizeof(KeyPlace) == 128);
struct MoverBox {
  float row[3][4], half[3], felt;
};
static_assert(sizeof(MoverBox) == 64);
struct Frame {
  view3d::SurfaceCamera camera;
  std::uint32_t rays, own, mask, room, list, keys, boxes, draws;
  float reach, weight;
  std::uint32_t through, flags, by, carry;
  float fine;
  std::uint32_t starts;
  float glass_lo[3];
  std::uint32_t moves;
  float glass_hi[3], pad2;
  KeyPlace key[kMostKeys], now, first;
  MoverBox box[kBoxes];
  SkyPoint point[kPoints];
};
static_assert(sizeof(Frame) == 160 + 512 + 4096 + 8192);

/// The shutter's moments that a view of `step`, of `steps`, shows; or all.
std::uint32_t moments_of(std::uint32_t step, std::uint32_t steps, bool whole);
/// Those of `step`, or where no moment shows it, as in the middle of three, the one next to it.
std::uint32_t moments_by(std::uint32_t step, std::uint32_t steps);
/// What moves at a step, as boxes in the frame's space, no more than kBoxes: past that, those near one another in one.
/// `whole`: each as large as what it goes through in the shutter.
std::vector<MoverBox> boxes_at(const scene::FrameDescription&, std::uint32_t step, bool whole);
/// A key view as a frame reads it, `width` by `height`.
KeyPlace key_place(const scene::KeyView&, std::uint32_t width, std::uint32_t height);
KeyPlace place_of(const view3d::SurfaceCamera&);
/// The camera whose pixels have their middles where every `by`th of another's has its own, `width` by `height`.
view3d::SurfaceCamera every(std::uint32_t by, view3d::SurfaceCamera, std::uint32_t width, std::uint32_t height);
/// The directions that a surface asks, by the cosine, with parts.slang's functions weighted so that 64 in a row give an open
/// surface's sums exactly.
void put_points(Frame&);
/// What everything translucent that is in the way at a step the view is described at lies within; nothing where none is.
/// Under kOverShutter also at each of the shutter's moments.
void put_glass(const view3d::FrameData&, Frame&);
/// The bytes of a node's first slot.
std::size_t frame_bytes(const graph::Node&, const view3d::FrameData&);
/// All that a node's kernels read in its first slot, from its context; its third is the list of surfaces that ask alone.
void put_frame(const graph::CpuContext&, const Quality&);
/// By draw, what a translucent caster takes of the light that crosses a side of it: 1 << 20 for each half, 1 << 30 for all.
/// Empty where none is.
view3d::Takes taken_by(const scene::Scene3&);

}  // namespace palladion::render::sky
