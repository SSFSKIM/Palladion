#pragma once
#include <cstdint>

namespace palladion::render::view3d::abi {

// Per recording only. Handles follow pointers and scalars in both Slang targets.
// raster.slang: `first` is the number of the first triangle, less one, or 6 * first_glyph for cards.
struct Raster {
  std::uint64_t step, draws, chunks, meshes;
  std::uint32_t first, bits;
  std::uint64_t glyphs, curves, words;
  std::uint64_t heads, counter, nodes;
  std::uint64_t shaded;  // of a build whose fragments light what is transparent
  std::uint64_t opaque_depth, opaque_draw;
};
static_assert(sizeof(Raster) == 112);

// shade.slang: what a view's triangles are drawn and shaded from. `meshes`, by Chunk::mesh, are the frame's resident ones
// by place and then its surfaces given as a formula, in the order of the view's list.
struct Chunk {
  std::uint32_t draw, mesh, vertices, indices;  // the last two in words from the mesh's address
  std::uint32_t triangles;
};
static_assert(sizeof(Chunk) == 20);
struct Shaded {
  std::uint64_t step, draws, chunks, bits;  // the chunks' count in the high half of `bits`; then the meshes' addresses
};
static_assert(sizeof(Shaded) == 32);
// copies.slang. A place: what takes a thing's own space to the world: where its axes go, one after the other, and its
// origin as the sum of two.
struct Place {
  float turn[9];
  float high[3], low[3];
  std::uint32_t word;  // bit 0: it mirrors; then the row of a copy
};
static_assert(sizeof(Place) == 64);
struct CopiedChunk {
  Chunk chunk;
  std::uint32_t place;
};
static_assert(sizeof(CopiedChunk) == 24);
struct CopyDraw {
  std::uint64_t which, matrices;
  std::uint32_t which_stride, matrix_stride;  // words
  std::uint32_t rows, child;
  std::uint32_t first_unit, units, kind;
  std::uint32_t first_step;
  Chunk chunk;  // with all of its triangles
  std::uint32_t chunks, pad[2];
};
static_assert(sizeof(CopyDraw) == 80);
struct CopyStep {
  float clip[4][4];  // by columns
  float box[3][4];
  Place place;
  float below[3][4];
};
static_assert(sizeof(CopyStep) == 224);
struct CopyHead {
  std::uint32_t draws, steps, units, bits;
  std::uint32_t places, first_place;
  std::uint32_t size[2];
  std::uint32_t first_unit[4], first_chunk[4];
  float reach[2];
  std::uint32_t chunks_at, places_at;
};
static_assert(sizeof(CopyHead) == 80);
struct CopiesPush {
  std::uint64_t draws, head, scratch, out;
  std::uint32_t base, end;
};
inline constexpr std::uint32_t kCardChunk = UINT32_MAX;  // Chunk::mesh of a card's picture, whose CardPicture is `vertices`
// card_picture.slang: after the chunks, one for each card read as a picture, and then the words of their places.
struct CardPicture {
  float plane[4];
  std::uint32_t draw, id;  // its chunk's first number
  std::uint32_t place;     // words from the first CardPicture
  std::uint32_t products;  // of the addresses after Shaded, the first picture's
  float across[4], from[2];  // cells to pixels
  std::uint32_t rest, pad;  // of the addresses after Shaded, those that follow the pictures': an indirect draw's four words, the bins, their words
};
static_assert(sizeof(CardPicture) == 64);
// sort_cards.slang: some tiles of one part of one card's picture.
struct SortCards {
  std::uint64_t shaded, bins, runs;
  std::uint32_t card, product;
  std::uint32_t x0, y0, x1, y1;
  std::uint32_t x, y, across, pad;
};
static_assert(sizeof(SortCards) == 64);
inline constexpr std::uint32_t kRunTiles = 16;  // the most tiles of one run
inline constexpr std::uint32_t kRunBytes = 8, kCardDraws = 32;  // of a run, and of what follows the pictures' addresses
inline constexpr std::uint32_t kBin = 8;  // px
inline constexpr std::uint32_t kFlatNodes = 8;  // the most nodes that flat things joining a list ask for at once
struct Addresses {  // addresses.slang's
  std::uint64_t from, to;
  std::uint32_t words, pad;  // of 8 bytes
};
static_assert(sizeof(Addresses) == 24);
inline constexpr std::uint32_t kAddressWords = 64;  // a group's

// images.slang: a draw's images are entries of this size among the draws' records, the first of them what its corners hold.
struct ImageHead {
  std::uint32_t uv[2], tangent;  // in words from the draw's vertices
  std::uint32_t across, down;    // the samples of a formula's grid; 0 for a mesh
  std::uint32_t pad[7];
};
struct SurfaceImage {
  float u[3], strength, v[3];
  std::uint32_t bits;
  std::uint64_t image, sampler;  // handles
};
static_assert(sizeof(ImageHead) == 48 && sizeof(SurfaceImage) == 48);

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
