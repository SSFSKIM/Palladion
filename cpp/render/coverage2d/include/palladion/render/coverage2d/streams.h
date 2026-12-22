// N5 G.1: what the node uploads of one step that P has drawn, and what its
// passes are priced and checked by. Three streams of 32-bit words:
//
//   words   P's records as they are (record.h; offsets in a record are local)
//   paints  a StreamPaint per draw index, clear draws included
//   tiles   the lists below, one after another, each in ascending tile order
//
//   empty   a tile no draw reaches: its number. Y5 and entity are zero.
//   flat    a tile whose entries are all solids: number, index into `values`
//   values  a FlatValue each; tiles in a row with the same entries share one
//   edged   a tile with an edged entry: number, its record's first word in
//           `words`
//   complex an edged tile with a complex pixel, again: the same pair. The
//           record's kHasComplex alone does not put a tile here, since two
//           edged entries set it even where no pixel is complex.
//
// Empty, flat and edged tiles together are all the frame's tiles, once each.
// Where the lists begin is not in the stream; the node pushes it.
#pragma once
#include "palladion/render/coverage2d/cpu.h"

namespace palladion::render::coverage2d {

struct StreamPaint {
  std::array<uint32_t, 4> fixed;  // premultiplied, in 2^-24; opaque is alpha 2^24
  float keep;                     // 1 - alpha
  uint32_t entity;
};
static_assert(sizeof(StreamPaint) == 24);

// Everything a kernel loops over in one tile, by its loops' trip counts.
struct TileWork {
  uint32_t entries = 0;        // the record's, solids included
  uint32_t payload = 0;        // words: simple ones for the edged list, masks for the complex
  uint32_t pixel_payload = 0;  // the most of them that one pixel reads
  uint32_t batches = 0;        // complex list: of up to 32 complex pixels
  uint32_t batch_entries = 0;  // batches x entries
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
  TileList empty, flat, values, edged, complex;
  ListWork edged_work, complex_work;
  std::vector<uint32_t> tiles;  // the stream
};

TileLists tile_lists(const CpuStep& step);

struct StreamBytes {
  size_t tiles, words, paints;
};
StreamBytes stream_bytes(const TileLists& lists, const CpuStep& step);
// One copy into each, in the node's CPU work. Bytes past those of
// stream_bytes stay as they were. Throws if a region is shorter.
void write_streams(const TileLists& lists, const CpuStep& step, std::span<std::byte> tiles, std::span<std::byte> words,
                   std::span<std::byte> paints);

}  // namespace palladion::render::coverage2d
