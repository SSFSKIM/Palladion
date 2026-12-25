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
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/shadows/shadows.h"

namespace palladion::render::shadows::placed {

struct How {
  std::uint32_t step = 0;
  bool whole = false;               // the mean over the shutter, or as the step has everything
  bool glass = false, moves = false;  // Reads: whether anything that casts lets light through, and whether anything moves
};
/// How a frame's places are to be asked, with these scenes.
How how_of(const scene::FrameDescription&, const CastScenes&, std::uint32_t step, bool whole);

inline constexpr std::uint64_t kListHead = 32, kMostPlaces = 1u << 22;
constexpr std::uint64_t list_bytes(std::uint64_t places) { return kListHead + 4 * kNodeLamps * places; }
constexpr std::uint64_t shares_bytes(std::uint64_t places) { return 8 * places; }
/// The groups of lamps, each a dispatch of either pass, in add_shares' order.
std::uint32_t groups(const scene::Scene3&);
std::uint64_t frame_bytes(const scene::FrameDescription&, const How&);
/// Of a group, for a frame's context (regions::FrameContext); `opaque`: whether any scene is of what is opaque.
void put(const void* frame, const How&, std::uint32_t group, bool opaque, std::byte* to);

struct Push {
  std::uint64_t frame, places, shares, list, copies = 0;  // addresses; `copies`: engine.copies' product, where copies move
  std::uint32_t room, pad = 0;                            // places
  std::uint64_t scene, glass;                             // handles, the one there is for both where there is one
};
/// The modules, and of each its two entries: pipeline(how) and the next are `few` and `many`.
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules();
std::vector<gpu::ComputePipelineDesc> pipelines();
constexpr std::uint32_t pipeline(const How& h) { return 2 * (std::uint32_t(h.glass) + 2 * std::uint32_t(h.moves)); }

}  // namespace palladion::render::shadows::placed
