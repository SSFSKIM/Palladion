// The engine's forms (C12 N3, contract NX6, "Product types and forms"): how the engine's products are stored. A form
// belongs to the executable half and reaches no key; its id is stable, and a changed layout takes a new id.
//
//   y10.v1  the 3D view's main product (engine.view3d), Tier 1's Y10 as cpp/render/tier1/include/palladion/render/tier1/
//           tier1.h states it, less its entity texture, which is the view's ids port:
//             ow     RGBA16Float  O3 (rgb), W3 (a)
//             s      RGBA16Float  S3 (rgb), 0
//             edge   R32Uint      0 when the pixel's 4 samples are equal, else 1 + its index in `store`
//             depth  R32Float     the opaque depth at sample 0, reversed
//             store  64-byte records, one per unresolved pixel (per sample four words of two halves)
//           textures single-sample, sampled and storage, copy source. Every value is a half rounded to nearest even
//           before it is stored: rounding `roundHalf` (shaders/tier1/half16.slang).
//   y10.v3  what engine.view3d stores: y10.v1 without `depth`, which nothing reads, and with the brightest light of each
//           tile of 8 x 8 pixels: a float a tile, row after row, where `store` begins, whole records of it before the
//           first of a pixel, whose `edge` counts them (light_records; shaders/common/palladion/tile_light.slang). It is
//           no less than any of the tile's pixels can show. y10.v1 is left to the graph's own tests.
//   ids.v1  an ids port's product, the entity buffer: one R32Uint texture (Y10's `entity` for the 3D view). Exact, so
//           it needs no rounding of its own; it is never elided, being frame-local and never fused across.
#pragma once
#include "palladion/graph/registry.h"

namespace palladion::graph {

inline constexpr const char* kY10 = "y10.v1";
inline constexpr const char* kStoredView = "y10.v3";
inline constexpr const char* kIds = "ids.v1";

/// The words of y10.v3's tiles for a view of so many pixels, and the records of `store` that they take.
inline constexpr std::uint32_t kLightTile = 8;
constexpr std::uint64_t light_words(std::uint64_t width, std::uint64_t height) {
  return (width + kLightTile - 1) / kLightTile * ((height + kLightTile - 1) / kLightTile);
}
constexpr std::uint64_t light_records(std::uint64_t width, std::uint64_t height) { return (light_words(width, height) + 15) / 16; }

/// Registers y10.v1, y10.v3 and ids.v1.
void register_engine_forms(Registry& r);

}  // namespace palladion::graph
