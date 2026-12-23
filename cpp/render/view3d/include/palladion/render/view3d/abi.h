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
  std::uint64_t step, draws, chunks, bits;  // the chunks' count in the high half of `bits`; then the meshes' addresses
};
static_assert(sizeof(Shaded) == 32);
inline constexpr std::uint32_t kCardChunk = UINT32_MAX;  // Chunk::mesh of a card's picture, whose CardPicture is `vertices`
// card_picture.slang: after the chunks, one for each card read as a picture, and then the words of their places.
struct CardPicture {
  float plane[4];
  std::uint32_t draw, id;  // its chunk's first number
  std::uint32_t place;     // words from the first CardPicture
  std::uint32_t products;  // of the addresses after Shaded, the first picture's
  float across[4], from[2];  // cells to pixels
  std::uint32_t pad[2];
};
static_assert(sizeof(CardPicture) == 64);
// flat_walk.slang: of what is flat and see-through and read by the resolve, before Shaded.
struct FlatDraws {
  std::uint32_t draw[4];  // the indirect draw of the cards' opaque runs
  std::uint64_t bins, films;
  std::uint32_t words, ordered, cards, pad;
};
static_assert(sizeof(FlatDraws) == 48);
// A film: a see-through mesh in one plane, whose inner 8 x 8 pixels the resolve reads. Before the first one, the lines of sight.
struct FilmSight {
  float across[4], down[4], ahead[4];  // away from the eye: times a pixel's place from the picture's middle
};
struct Film {
  float depth[3];  // along x and y, and at the picture's middle
  std::uint32_t draw;
  float normal[3];  // in the scene, not of length one
  std::uint32_t front;  // it winds as front faces do
};
static_assert(sizeof(FilmSight) == 48 && sizeof(Film) == 32);
// film_bins.slang: a row of whole 8 x 8s that a film covers, at most kSpanBins.
struct FilmSpan {
  std::uint32_t at;    // the row in the high half
  std::uint32_t film;  // its record in the high half, then the bins less one
};
inline constexpr std::uint32_t kSpanBins = 32;
inline constexpr std::uint32_t kFilmBits = 8;  // of a draw's flags, below one more than its film's record
struct FilmBins {
  std::uint64_t flats, bins, spans;
  std::uint32_t wide, count, first, pad;  // first: of the films' records among all
};
static_assert(sizeof(FilmBins) == 40);
// sort_cards.slang: some tiles of one part of one card's picture.
struct SortCards {
  std::uint64_t shaded, bins, runs;
  std::uint32_t card, product;
  std::uint32_t x0, y0, x1, y1;
  std::uint32_t x, y, across, pad;
};
static_assert(sizeof(SortCards) == 64);
inline constexpr std::uint32_t kRunTiles = 16;  // the most tiles of one run
inline constexpr std::uint32_t kRunBytes = 8;
inline constexpr std::uint32_t kBin = 8;  // px
inline constexpr std::uint32_t kFlatNodes = 8;  // the most nodes that flat things joining a list ask for at once
inline constexpr std::uint32_t kAddresses = 14;  // addresses.slang's, a dispatch
struct Addresses {
  std::uint64_t to;
  std::uint32_t first, count;
  std::uint64_t at[kAddresses];
};
static_assert(sizeof(Addresses) == 128);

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
