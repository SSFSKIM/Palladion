#pragma once
#include <cstdint>

namespace palladion::render::view3d::abi {

// Per recording only. Handles follow pointers and scalars in both Slang targets.
// raster.slang: draw is the original mesh draw index, or 6 * first_glyph for cards.
struct Raster {
  std::uint64_t step, draws, vertices, indices;
  std::uint32_t draw, double_sided;
  std::uint64_t glyphs, curves, words;
  std::uint64_t heads, counter, nodes;
  std::uint64_t shaded;
  std::uint32_t first_id, pad;
  std::uint64_t opaque_depth, opaque_draw;
};
static_assert(sizeof(Raster) == 120);

// shade.slang: what a view's kernels shade from. `meshes`, by Chunk::mesh, are the frame's resident ones by place and
// then its surfaces given as a formula, in the order of the view's list.
struct Chunk {
  std::uint32_t draw, mesh, vertices, indices;  // the last two in words from the mesh's address
};
static_assert(sizeof(Chunk) == 16);
struct Shaded {
  std::uint64_t step, draws, chunks, bits;  // then the meshes' addresses
};
static_assert(sizeof(Shaded) == 32);
inline constexpr std::uint32_t kAddresses = 14;  // addresses.slang's, a dispatch
struct Addresses {
  std::uint64_t to;
  std::uint32_t first, count;
  std::uint64_t at[kAddresses];
};
static_assert(sizeof(Addresses) == 128);

// images.slang: a draw's images are entries of this size among the draws' records, the first of them what its corners hold.
struct ImageHead {
  std::uint32_t uv[2], tangent;  // in words from the draw's vertices
  std::uint32_t across, down;    // the samples of a formula's grid; 0 for a mesh
  std::uint32_t lines;           // whether SurfaceLines come after the images
  std::uint32_t color;           // as uv: linear r, g, b and opacity at each corner, or 0
  std::uint32_t value, stride;   // as uv: a number at each corner, this many words apart, that the surface's colour follows; or 0
  float scale, shift;            // which make its place in the colours of it
  std::uint32_t pad;
};
struct SurfaceImage {
  float u[3], strength, v[3];
  std::uint32_t bits;
  std::uint64_t image, sampler;  // handles
};
struct SurfaceLines {  // after the images'
  float color[3], opacity;  // in linear light
  float every[2], from[2];  // a line where every * (u, v from 0 to 1) + from is a whole number; 0 and a half for none
  float width;              // px
  std::uint32_t pad[3];
};
static_assert(sizeof(ImageHead) == 48 && sizeof(SurfaceImage) == 48 && sizeof(SurfaceLines) == 48);
// shaders/rays/let_by.slang: an image that lets light through its surface, for a kernel that asks rays.
struct RayImage {
  SurfaceImage image;
  std::uint64_t mesh;         // its range's address; 0 for a formula
  std::uint32_t uv, indices;  // in words from there; of a formula, whether its triangles wind the other way about
  std::uint32_t across, down, more;
  float opacity;
};
static_assert(sizeof(RayImage) == 80);

// resolve.slang: entities is zero without an ID output. report points to the edge
// pool header (16 bytes, capacity in words), then max layers and truncated walk.
// All row ranges of one view share that header and address the full-width image.
// pixels.slang names the same number.
inline constexpr std::uint32_t kTilesPerRow = 64;
// The side in pixels of a group of csPixels and csTilePixels.
inline constexpr std::uint32_t kPixelsSide = 8;
// first_row: csResolve's first row, with its first group of eight columns in the high half;
// csPixels' the same (and its end in width, columns and then rows);
// csLimited's and csPixelsLimited's first row (and its end in width); a page's ticket capacity, of a tail or of lists.
struct Resolve {
  std::uint64_t step, draws, heads, nodes, entities, report, store;
  std::uint32_t first_row, width;
  std::uint64_t opaque_color /* where the kernel shades: Shaded's address */, opaque_draw, opaque_depth;
  std::uint64_t ow, s, edge, entity, depth;
};
static_assert(sizeof(Resolve) == 128);

}  // namespace palladion::render::view3d::abi
