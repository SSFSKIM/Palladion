// Light from key instants: how much of each lamp and of the light from all round arrives changes slowly, so it is found at a
// few instants of the scene (scene/light_keys.h says which), with many rays, and a frame between two of them takes it from
// both and asks by itself only where the two don't tell (docs/doperpowers/ledgers/2026-12-26-3d-picture-study-16-lit-films.md,
// sections 4 to 8 and "as built").
//
//   engine.light_key    one instant's light, packed for those that look it up: of a view of all that stands there then, with a
//                       margin. Shared by all frames that read it. Whoever made the light it is packed from can be exchanged:
//                       the node reads view3d's forms of arriving light (kLampSharesForm, kAroundForm, kKnottedForm) and
//                       sky's kKeyForm, and any node with this product's form can stand in its place.
//   engine.light_span   what two such instants say of the time between them, once for all frames there: by tiles of 8 x 8 of the
//                       picture of the one that was made later, and by part of the light, where they differ, what lies between such
//                       places, and where something went by meanwhile.
//   engine.light_kept   of one view of a frame: its surfaces found in the keys, the light of those that they tell of, finished,
//                       and which places are left to be asked. The lamps' shares and the light from all round read it on their
//                       port `kept`, begin with what it holds and ask the rest.
//
// A finer key is lit as a frame is: it reads the coarser pair about it, asks what that doesn't tell, and is then whole.
//
// A part of the light is a lamp that casts, by its place in the key's list, or the light from all round.
#pragma once
#include <array>
#include <cstdint>

#include "palladion/graph/registry.h"

namespace palladion::render::kept {

inline constexpr char kLightKey[] = "engine.light_key", kLightKeyForm[] = "light_key.v1";
inline constexpr char kLightSpan[] = "engine.light_span", kLightSpanForm[] = "light_span.v1";
inline constexpr char kLightKept[] = "engine.light_kept", kLightKeptForm[] = "light_kept.v1";

/// What a view's kept light holds, all of it bytes, by rows (y * width + x) of the view with its margin; what a frame hasn't
/// is of size 0. Node: a node of the lamps' shares, in the order of view3d::share_nodes (shaders/kept/product.slang reads it).
///   asked        by node, and then of the light from all round, a section: kAskedHead words, the bits, the tiles that have any
///   shares       by node width * height words, ten bits a lamp (shadows' packLight): finished where not asked, all light where
///                the pixel shows nothing. What stands at an asked place is undefined.
///   shares_rest  by node `room` words, of the pixels' other surfaces by Surface::index
///   knots        of the light from all round, view3d::kKnottedForm's: a place that waits stands apart, and a knot whose own
///                pixel waits is 0
///   round        of a pixel that stands apart 16 bytes, packAround and then packOpens; kWaits overhead where it is asked, and
///                of the others nothing is said
///   round_rest   16 bytes by Surface::index, finished, waiting, or no light
enum KeptComponent : std::uint32_t { KeptAsked, KeptShares, KeptSharesRest, KeptKnots, KeptRound, KeptRoundRest, kKeptComponents };
/// That form, for the registry: of who goes on from it, whoever comes first adds it.
inline graph::Form kept_form() {
  graph::Form f;
  f.id = kLightKeptForm, f.lies_as_inputs = true;
  for (const char* name : {"asked", "shares", "shares_rest", "knots", "round", "round_rest"}) {
    graph::Component c;
    c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
    // What stands at an asked place, and past its lists' ends, is nothing: the bits tell. The lamps copy their rest whole, whatever stands there.
    if (!f.components.empty() && c.name != "shares_rest") c.defined_by = "asked";
    f.components.push_back(std::move(c));
  }
  return f;
}

/// A section of `asked`, in words: 0 to 3 a dispatch of 64 tiles a group, {(tiles + 63) / 64, 1, 1, 0}; 4 to 7 one of a group a
/// tile, {tiles, 1, 1, tiles}; then for each tile of the view, by rows, kBitsOfLamps words (two a lamp of the node; bit
/// x + 8 y of the pixel in the tile, the low word first; set: ask it, for all surfaces of the pixel) or kBitsOfRound (two);
/// then the tiles that have any, by rows, column | row << 16.
inline constexpr std::uint32_t kAskedHead = 8, kAskedOne = 4, kAskedCount = 7, kBitsOfLamps = 6, kBitsOfRound = 2;

constexpr std::uint64_t tiles_of(std::uint32_t width, std::uint32_t height) { return std::uint64_t((width + 7) / 8) * ((height + 7) / 8); }
constexpr std::uint64_t asked_bytes(std::uint32_t width, std::uint32_t height, std::uint32_t bits) {
  return (4 * (kAskedHead + (bits + 1) * tiles_of(width, height)) + 15) / 16 * 16;
}
/// Where in `asked` a node's section begins, in bytes; and the one of the light from all round, of a frame with so many nodes.
constexpr std::uint64_t asked_of_lamps(std::uint32_t width, std::uint32_t height, std::uint32_t node) { return node * asked_bytes(width, height, kBitsOfLamps); }
constexpr std::uint64_t asked_of_round(std::uint32_t width, std::uint32_t height, std::uint32_t nodes) { return asked_of_lamps(width, height, nodes); }
constexpr std::uint64_t shares_of_node(std::uint32_t width, std::uint32_t height, std::uint32_t node) { return 4 * std::uint64_t(node) * width * height; }
/// Records of the pixels' other surfaces that a product has room for, from the bytes of its component.
constexpr std::uint64_t shares_room(std::uint64_t shares_rest_bytes, std::uint32_t nodes) { return nodes ? shares_rest_bytes / 4 / nodes : 0; }
constexpr std::uint64_t round_room(std::uint64_t round_rest_bytes) { return round_rest_bytes / 16; }

}  // namespace palladion::render::kept
