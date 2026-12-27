// The light that comes to a view's places other than from their lamps, read from key instants (scene/light_keys.h): it is dear to find,
// soft, and slow to change, and it is known at one place in cells of 4 x 4 or 8 x 8 pixels (view3d/arrived.h).
//
//   engine.arrived_key    one instant's: arrived.v1 of a view of all that stands there then, with a margin, and where each place is.
//                         Shared by all frames that read it. Whoever found the light can be exchanged.
//   engine.arrived_kept   of one view of a frame: the light of those of its places that two keys tell of, finished, and which places
//                         are left to be asked. Who finds light then finds it for the listed places alone, into a product of its own in
//                         arrived.v1, in which nothing is said of the others.
//   engine.arrived_joined  arrived.v1 of all of a view's places: what was found, with what those about a place have, and what was known.
//
// The scene of a key has everything that the frame shows in 3D (scene::LightOf::Arriving): another colour is other light here.
#pragma once
#include <cstdint>
#include <optional>
#include <span>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/kept/there.h"
#include "palladion/render/view3d/arrived.h"

namespace palladion::render::kept {

inline constexpr char kArrivedKey[] = "engine.arrived_key", kArrivedKeyForm[] = "arrived_key.v1";
inline constexpr char kArrivedJoined[] = "engine.arrived_joined";
inline constexpr char kArrivedKept[] = "engine.arrived_kept", kArrivedKeptForm[] = "arrived_kept.v1";

/// Of a key, a cell of its picture by rows: the twelve words of arrived.v1, then the place's point in the key's space and its smooth normal.
inline constexpr std::uint32_t kArrivedKeyBytes = 64;
/// Of a view that has read them:
///   places  as arrived.v1: finished where not asked. Of an asked one only which pixel it is.
///   asked   kArrivedHead words, 0 to 3 a dispatch of 64 tiles a group, 4 to 7 one of a group a tile, {tiles, 1, 1, tiles}; then for each
///           tile of 8 x 8 places of the view, by rows, three words: bit x + 8 y of the place in the tile, the low word first, and how
///           many there are; then the tiles that have any, column | row << 16 (shaders/kept/asked_arrived.slang)
enum ArrivedKeptComponent : std::uint32_t { ArrivedKeptPlaces, ArrivedKeptAsked };
inline constexpr std::uint32_t kArrivedHead = 8, kArrivedOne = 4, kArrivedTile = 3;
constexpr std::uint64_t arrived_asked_bytes(std::uint32_t width, std::uint32_t height, std::uint32_t cell) {
  const std::uint64_t across = (width + cell - 1) / cell, down = (height + cell - 1) / cell;
  return (4 * (kArrivedHead + (kArrivedTile + 1) * ((across + 7) / 8) * ((down + 7) / 8)) + 15) / 16 * 16;
}
/// That form, for the registry: of who goes on from it, whoever comes first adds it.
inline graph::Form arrived_kept_form() {
  graph::Form f;
  f.id = kArrivedKeptForm, f.rounding = "", f.for_later = true;
  graph::Component places, asked;
  places.name = "places", places.kind = gpu::SlotKind::Bytes, places.record_bytes = view3d::kArrivedBytes;
  asked.name = "asked", asked.kind = gpu::SlotKind::Bytes, asked.record_bytes = 4;
  f.components = {std::move(places), std::move(asked)};
  return f;
}

/// `found`: a maker's of `surfaces`, in view3d::kArrivedForm; `kept`: engine.arrived_kept's of the same surfaces, where it was asked for what that left.
graph::NodeRef add_arrived_joined(graph::GraphBuilder&, graph::NodeRef surfaces, graph::NodeRef found, std::uint32_t cell, std::uint32_t step, std::optional<graph::NodeRef> kept = {});
/// `cell`: pixels on a side of its cells. `surfaces`: of the key's view; `arrived`: what comes to them, in view3d::kArrivedForm.
graph::NodeRef add_arrived_key(graph::GraphBuilder&, graph::NodeRef surfaces, graph::NodeRef arrived, std::uint32_t cell);
struct ArrivedRules {
  float apart = .25f;    // by how much of the brighter one two keys may differ and what lies between them is theirs still
  float little = .002f;  // and by how much more in any case, of the light at exposure 1
};
/// The frame's data has the keys, FrameData in Producers::kept: one level, the first, and `lights` are its keys' engine.arrived_key.
graph::NodeRef add_arrived_kept(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::uint32_t step, const FrameData& keys, std::span<const graph::NodeRef> lights,
                                std::optional<graph::NodeRef> copies, std::uint32_t cell, const ArrivedRules& = {});

/// How many ways of each place a preset may ask for at a key, by naming the group for kArrivedKey, "64": none does of itself, and then no key is
/// made. Who finds the light is the preset's too, by a group of its kind, and that says how many a frame's own places have.
inline constexpr std::uint32_t kArrivedKeyWays[] = {8, 16, 32, 64, 128, 256, 512, 1024};
/// The three kinds; after view3d's, its surfaces', rows' and those that make view3d::kArrivedForm. Vulkan alone.
void register_arrived(graph::Registry&);

}  // namespace palladion::render::kept
