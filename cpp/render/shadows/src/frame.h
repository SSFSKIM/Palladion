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
  float glass_hi[3], pad;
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
/// By draw, what a translucent caster lets through; empty where none is.
std::vector<float> lets_through(const scene::Scene3&);

/// from_first.slang's: where the first view of a shutter had what the second shows. Then, where some draw moves between
/// their steps, twelve floats a draw, and view3d::chunk_draws.
struct Was {
  float place[3][4];
  view3d::SurfaceCamera camera;
  std::uint32_t moves, draws, pad[2];
};
static_assert(sizeof(Was) == 48 + 64 + 16);
bool moved(const scene::Scene3&, std::uint32_t step, std::uint32_t from);
void put_was(const view3d::SurfaceCamera& first, const scene::Scene3&, std::uint32_t step, std::uint32_t from,
             std::span<const std::uint32_t> chunks, std::byte* to);

}  // namespace palladion::render::shadows
