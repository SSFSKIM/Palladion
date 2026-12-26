// What a node's kernels read of the frame: around.slang's records.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/takes.h"

namespace palladion::render::sky {

inline constexpr std::uint32_t kPoints = 256, kMostBoxes = 1024, kMoments = rays::kMoments, kMostKeys = 2;
inline constexpr std::uint32_t kLoose = 1, kParts = 4, kFront = 8, kKnotted = 16;  // Frame::flags
inline constexpr std::uint32_t kNowBy = 2;  // of a key view's pixels, see-through surfaces ask at every second each way

struct SkyPoint {
  float way[3], x, y, weight, pad[2];
};
static_assert(sizeof(SkyPoint) == 32);
struct KeyPlace {
  view3d::SurfaceCamera camera;
  float from[3], pad;
  float ahead[4], x[4], y[4];
};
static_assert(sizeof(KeyPlace) == 128);
struct MoverBox {
  float row[3][4], half[3];
  std::uint32_t there = 0;
};
static_assert(sizeof(MoverBox) == 64);
struct MoverWay {
  float middle0[3], size, middle1[3], turns, middle2[3];
  std::uint32_t known = 0;
};
static_assert(sizeof(MoverWay) == 48);
struct Carried {  // a draw in a key view
  float row[3][4];
  std::uint32_t there = 0, copied = 0, pad[2]{};  // 2: its copies have other places there, by `copied`
};
static_assert(sizeof(Carried) == 64);
struct CopiedThere {  // where its copies stand in a key view
  std::uint64_t which = 0, matrices = 0;  // addresses, of engine.rows' values for that view
  float space[3][4], below[3][4];         // from what those lead to, to the frame's space; from the mesh's own to what is copied
  std::uint32_t child = 0, rows = 0, pad[2]{};
};
static_assert(sizeof(CopiedThere) == 128);
struct Frame {
  view3d::SurfaceCamera camera;
  std::uint32_t rays, own, mask, room, list, keys, boxes, draws;
  float reach, weight;
  std::uint32_t through, flags, by, carry;
  float fine;
  std::uint32_t then;
  float glass_lo[3], pad1, glass_hi[3], pad2;
  std::uint32_t box, pad[3];
  KeyPlace key[kMostKeys], now;
  SkyPoint point[kPoints];
};
static_assert(sizeof(Frame) == 176 + 384 + 8192);

/// The shutter's moments that a view of `step`, of `steps`, shows; or all.
std::uint32_t moments_of(std::uint32_t step, std::uint32_t steps, bool whole);
/// What moves between a frame's key views, as boxes in the frame's space: all of them as they stand at a step of the frame, and
/// then in the first and in the second of the key views; and what holds still beside them, which stands otherwise to a place on
/// one of them. Past kMostBoxes those near one another are in one.
std::vector<MoverBox> boxes_of(const scene::FrameDescription&, std::uint32_t step);
/// By box, how it goes.
std::vector<MoverWay> ways_of(std::span<const MoverBox> boxes);
/// The most bytes of the two.
std::size_t most_boxes(const scene::FrameDescription&);
/// By draw, for each key view one after another, where the draws' places at a step of the frame are in it.
std::vector<Carried> carried(const scene::FrameDescription&, std::uint32_t step);
/// Those of its copies that have other places in a key view: what Carried::copied counts, and whose rows they are. The addresses are left out.
struct CopiedIn {
  CopiedThere there;
  std::uint32_t key;
  std::shared_ptr<const eval::RowWork> rows;
};
std::vector<CopiedIn> copied_there(const scene::FrameDescription&, std::uint32_t step);
/// A key view as a frame reads it, `width` by `height`.
KeyPlace key_place(const scene::KeyView&, std::uint32_t width, std::uint32_t height);
KeyPlace place_of(const view3d::SurfaceCamera&);
/// The camera whose pixels have their middles where every `by`th of another's has its own, `width` by `height`.
view3d::SurfaceCamera every(std::uint32_t by, view3d::SurfaceCamera, std::uint32_t width, std::uint32_t height);
/// The directions that a surface asks, by the cosine, with parts.slang's functions weighted so that 64 in a row give an open
/// surface's sums exactly.
void put_points(Frame&);
/// What everything translucent that is in the way at a step the view is described at lies within; nothing where none is.
void put_glass(const view3d::FrameData&, Frame&);
/// The bytes of a node's first slot.
std::size_t frame_bytes(const graph::Node&, const view3d::FrameData&);
/// All that a node's kernels read in its first slot, from its context; its third is the list of surfaces that ask alone.
void put_frame(const graph::CpuContext&, const Quality&);
/// By draw, what a translucent caster takes of the light that crosses a side of it: 1 << 20 for each half, 1 << 30 for all.
/// Empty where none is.
view3d::Takes taken_by(const scene::Scene3&);

}  // namespace palladion::render::sky
