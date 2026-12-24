// What a node's kernels read of the frame: trace.slang's records.
#pragma once
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>

#include "palladion/render/rays/rays.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::shadows {

inline constexpr std::uint32_t kPoints = 256, kMoments = 8;

struct CastLamp {
  float at[3];
  std::uint32_t kind;  // 0 a sun, 1 a rectangle, 2 one that shines both ways
  float u[3], half_u, v[3], half_v, away[3], pad;
};
static_assert(sizeof(CastLamp) == 64);
struct CastPoint {
  float lamp[2], pixel[2], moment, pad[3];
};
static_assert(sizeof(CastPoint) == 32);
struct Frame {
  view3d::SurfaceCamera camera;
  std::uint32_t lamps, rays, own, mask, room, list, turning, solid;
  float glass_lo[3];    // what everything translucent that casts lies within
  std::uint32_t apart;  // rays that ask it apart from what is opaque, or 0
  float glass_hi[3];
  std::uint32_t moves;  // bytes from here to put_after's second part
  CastLamp lamp[kMoments][kNodeLamps];
  CastPoint point[2][kPoints];
};
static_assert(sizeof(Frame) == 64 + 64 + 64 * 24 + 32 * 512);

/// A lamp as it stands at a shutter step.
CastLamp cast_lamp(const scene::Lamp&, std::size_t step);

/// What a node asks: of `lamps`, by their places in the frame's list, at a step or, `whole`, over all of them.
struct Asked {
  std::vector<std::uint32_t> lamps;
  std::uint32_t step = 0;
  bool whole = false;
};
void put_lamps(const scene::FrameDescription&, const Asked&, Frame&);
void put_points(std::uint32_t shared, Frame&);
/// Where what is translucent lies: of a frame's casters, by the CPU's data of them.
void put_glass(const rays::FrameData*, Frame&);
/// By draw, what a translucent caster takes of the light that goes through a side of it: 1 << 20 for each half, 1 << 30 for
/// all. Of any other draw 0; empty where none is.
std::vector<std::uint32_t> taken_by(const scene::Scene3&);
std::uint32_t takes(float opacity);

/// What of a view at `step` moves in the shutter, where it is asked about over all of it.
struct Movers {
  bool any = false;                  // a thing that casts or is lit: a ray is of one moment then
  std::vector<std::uint32_t> draws;  // those whose surfaces move with a transform
};
Movers movers(const scene::FrameDescription&, std::uint32_t step);
/// What follows Frame, as trace.slang has it: `taken` (taken_by's, or empty), and where `m.any` how each mover moves and
/// whose each of view3d::chunk_draws' chunks is. put_after sets Frame::moves and gives the bytes, a multiple of 16.
std::size_t after_bytes(std::size_t taken, const Movers& m, std::size_t chunks);
std::size_t put_after(const scene::FrameDescription&, std::uint32_t step, std::span<const std::uint32_t> taken, const Movers& m,
                      std::span<const std::uint32_t> chunks, Frame&, std::byte* to);

/// from_first.slang's: where the first view of a shutter had what the second shows. Then, where some draw moves between
/// their steps, twelve floats a draw, and view3d::chunk_draws.
struct Was {
  float place[3][4];
  view3d::SurfaceCamera camera;
  std::uint32_t moves, draws, pad[2];
};
static_assert(sizeof(Was) == 48 + 64 + 16);
bool moved(const scene::Scene3&, std::uint32_t step, std::uint32_t from);
/// Those twelve: three rows a draw that take a point of its from where it is at `step` to where it is at `from`.
void put_carries(const scene::Scene3&, std::uint32_t step, std::uint32_t from, std::byte* to);
void put_was(const view3d::SurfaceCamera& first, const scene::Scene3&, std::uint32_t step, std::uint32_t from,
             std::span<const std::uint32_t> chunks, std::byte* to);

}  // namespace palladion::render::shadows
