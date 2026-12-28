// N5 G.1: what the node uploads of one step that P has drawn, and what its
// passes are priced and checked by. Three streams of 32-bit words:
//
//   words   P's records as they are (record.h; offsets in a record are local)
//   paints  the table of paint_layout.h: a row per draw index, clear draws
//           included, then those of draws that took over a group (groups.h),
//           then one for the base if the step has one, then what the
//           gradients' rows name, then kEndWords for each of the groups' ends,
//           then the pictures' places and the words that are not resident
//   tiles   the lists below, one after another, each in ascending tile order
//
//   empty   a tile no draw reaches: its number. Y5 is the base's, or zero,
//           and entity is zero.
//   flat    a tile whose entries are all of one colour each: number, index
//           into `values`
//   values  a FlatValue each; tiles in a row with the same entries share one
//   stored  two words for 32 of the frame's tiles: a bit for each that is in
//           one of the seven lists after this one, whose pixels are stored,
//           and how many there are before these 32
//   edged   a tile with an edged entry, or wholly inside a gradient: number,
//           its record's first word in `words`
//   few     such a tile whose groups hold levels, up to kMostLevels, or that
//           has an upright image, or a rare gradient that is even there: all
//           are PAINT_LEAN, or as good as (coverage2d_lean.slang)
//   many    the same with any other rare paint (PAINT_RARE)
//   drawn   and any with a drawn one (PAINT_DRAWN) or a group of such a blend, and all of a step whose colours may pass white
//   lit, brush  those of drawn with just one whole opaque form of DIRECT_FORM (no complex pixels)
//   creased  those of drawn, whatever else is in them, that have a bent draw whose pixels may show more than one place there (CREASES_*)
//   complex, few_complex, many_complex, drawn_complex, creased_complex
//           those of the five with a complex pixel, again: the same pair. The
//           record's kHasComplex alone does not put a tile here, since two
//           edged entries set it even where no pixel is complex.
//
// Empty, flat, edged, few, many, drawn, lit, brush and creased tiles together are all the
// frame's tiles, once each; the last seven lists are one after another.
// Where the lists begin is not in the stream; the node pushes it.
#pragma once
#include "palladion/render/coverage2d/cpu.h"

namespace palladion::render::coverage2d {

// Everything a kernel loops over in one tile, by its loops' trip counts.
constexpr uint32_t kFewLevels = 2, kMostLevels = 16;
constexpr uint32_t kEndWords = 4;  // the opacity in 2^-24 and as a float, blend | mask << 8, whether colours are held lower than alphas

struct TileWork {
  uint32_t entries = 0;        // the record's, solids included
  uint32_t payload = 0;        // words: simple ones for the edged list, masks for the complex
  uint32_t pixel_payload = 0;  // the most of them that one pixel reads
  uint32_t batches = 0;        // complex list: of up to 32 complex pixels
  uint64_t batch_entries = 0;  // batches x entries
  bool operator==(const TileWork&) const = default;
};
// Of one tile, whichever list it is in; zero for an empty one.
TileWork edged_work(const CpuStep& step, size_t tile);
TileWork complex_work(const CpuStep& step, size_t tile);

struct TileList {
  uint32_t first = 0;  // word in `tiles`
  uint32_t count = 0;  // tiles (of `values`: values)
  bool operator==(const TileList&) const = default;
};
struct ListWork {
  uint64_t entries = 0, payload = 0, batches = 0, batch_entries = 0;  // over the list
  TileWork worst;  // each field's own greatest, not one tile's
  bool operator==(const ListWork&) const = default;
};

struct TileLists {
  uint32_t width = 0, height = 0, tiles_x = 0;
  TileList empty, flat, values, stored, edged, few, many, drawn, lit, brush, creased, complex, few_complex, many_complex, drawn_complex, creased_complex;
  ListWork edged_work, complex_work;  // of the first three lists, and of the last
  uint64_t level_entries = 0;         // more in the few, many and drawn: a tile's entries and batch entries, by its levels, 2 at least
  uint64_t most_level_entries = 0;    // of one tile
  std::vector<uint32_t> tiles;  // the stream
  uint32_t stored_tiles() const { return edged.count + few.count + many.count + drawn.count + lit.count + brush.count + creased.count; }
  bool plain = true;            // Paints::plain, and the step has no groups and no colours above white
  uint32_t base = 0;            // 1 + the row of the base; 0: none
  bool above = false;           // Paints::above
  FlatValue nothing{};          // of a tile no draw reaches
  PaintTable paints;            // after the rows
  uint32_t ends = 0;            // the first word of the groups' ends in the paint table
  uint64_t places = 0;          // that of the pictures' places
};

// Throws where a tile holds more than kMostLevels.
TileLists tile_lists(const CpuStep& step, const ResidentPlaces* resident = nullptr);
// Whether a tile has one value: no edge meets it, and none of its paints vary.
bool one_value(const CpuStep& step, size_t tile);

struct StreamBytes {
  size_t tiles, words, paints;
};
StreamBytes stream_bytes(const TileLists& lists, const CpuStep& step);
// One copy into each, in the node's CPU work. Bytes past those of
// stream_bytes stay as they were. Throws if a region is shorter.
void write_streams(const TileLists& lists, const CpuStep& step, std::span<std::byte> tiles, std::span<std::byte> words,
                   std::span<std::byte> paints);

}  // namespace palladion::render::coverage2d
