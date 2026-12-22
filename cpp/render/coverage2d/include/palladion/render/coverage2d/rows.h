// N5: what each row of tiles of a drawn step shows, as a hash, for whoever
// has to know which rows of a picture differ from another's (the loop's
// Described::rows). From P's result alone: a tile's geometry key and its
// draws' colours in paint order, or a flat tile's one value. Two pictures of
// one size with the same hash have the same pixels in the row; an entity's
// change is none. Errs on one side only: a draw that changes a tile's list
// but none of its pixels gives another hash.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/streams.h"

namespace palladion::render::coverage2d {

// One for each kTile rows of pixels, from the top. `rest`: words for all else
// that a pixel of the picture depends on, the same in each row. Throws where
// the step was drawn without keys.
std::vector<std::array<uint64_t, 2>> row_hashes(const TileLists& lists, const CpuStep& step, std::span<const uint32_t> rest);
// Of a picture that has no overlay at all, `rows` tiles high. It equals no drawn step's.
std::vector<std::array<uint64_t, 2>> row_hashes(size_t rows, std::span<const uint32_t> rest);

}  // namespace palladion::render::coverage2d
