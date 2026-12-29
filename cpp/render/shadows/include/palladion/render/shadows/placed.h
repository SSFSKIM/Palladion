// The rays of engine.placed_light as passes of another node, which has the places itself: engine.materials, whose painted surfaces
// say where their light is asked (C12 N6, M12). Its numbers are that node's to the bit.
//
// Two passes for each group of up to kNodeLamps casting lamps, first `few` and then `many`. Of each dispatch the caller has: the
// frame's record (put, `frame_bytes`, from the CPU), the places (LightPlacesHead and then each LightPlace; its first words are
// `few`'s dispatch), the shares (8 bytes a place, whatever they held before), and a list (`list_bytes`, whose head of kListHead bytes
// is zero before `few`; its first words are `many`'s dispatch).
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/shadows/shadows.h"

namespace palladion::render::shadows::placed {

struct How {
  std::uint32_t step = 0;
  bool whole = false;                 // the mean over the shutter, or as the step has everything
  bool glass = false, moves = false;  // whether anything that casts, for some of the lamps, lets light through, and whether anything moves
};
/// How a frame's places are to be asked, with these scenes.
How how_of(const scene::FrameDescription&, std::span<const CastScenes>, std::uint32_t step, bool whole);

/// The most: what `few` is dispatched for in rows of 1024 groups, and all its lamps' of a group of lamps `many` in rows of as many.
inline constexpr std::uint64_t kListHead = 32, kMostPlaces = 1u << 24;
constexpr std::uint64_t list_bytes(std::uint64_t places) { return kListHead + 4 * kNodeLamps * places; }
constexpr std::uint64_t shares_bytes(std::uint64_t places) { return 8 * places; }
/// The groups of lamps, each a dispatch of either pass: view3d::share_nodes.
std::uint32_t groups(const scene::Scene3&);
std::uint64_t frame_bytes(const scene::FrameDescription&, const How&);
/// Of a group, for a frame's context (regions::FrameContext); `opaque` and `sheer`: which scenes it has (CastScenes).
void put(const void* frame, const How&, std::uint32_t group, bool opaque, bool sheer, std::byte* to);

struct Push {
  std::uint64_t frame, places, shares, list, copies = 0;  // addresses; `copies`: engine.copies' product, where copies move
  std::uint32_t room, group = 0;  // places; 1 + lamp group when the caller gives each place a mask in sides[0], else 0
  std::uint32_t from = 0, pad = 0;                        // the first group of a part of a pass, for a device that `parts` is for
  std::uint64_t scene, glass;                             // handles, the one there is for both where there is one, and zero where there is none
};
/// The modules, and of each its two entries: pipeline and the next are `few` and `many`.
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules();
std::vector<gpu::ComputePipelineDesc> pipelines();
/// Of a device that holds a dispatch to some milliseconds (rays/parts.h) a pass is cut into parts of its groups, each dispatched in one row and told
/// its first; what a group of either pass may take there, in picoseconds: 64 places, and one place and lamp.
inline constexpr std::uint64_t kFewPs = 64 * kNodeLamps * 128 * rays::parts::kRay, kManyPs = 512 * rays::parts::kRay;
constexpr std::uint32_t pipeline(const How& h, bool sheer) { return 2 * (std::uint32_t(sheer) + 2 * std::uint32_t(h.moves)); }

}  // namespace palladion::render::shadows::placed
