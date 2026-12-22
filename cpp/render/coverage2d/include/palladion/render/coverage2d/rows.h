// N5: what each row of tiles of a step shows, as a hash, for whoever has to
// know which rows of a picture differ from another's (the loop's
// Described::rows). Two pictures of one size with the same hash have the same
// pixels in the row; an entity's change is none. Errs on one side only: a
// change that no pixel shows may give another hash.
//
// Two forms, whose hashes are never equal: from the tiles P has drawn, and
// from the draws. On the four films (2160p, 2026-12-23) the first names 1 to
// 5% more rows than have a changed pixel, and the second 14 to 52%.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/streams.h"

namespace palladion::render::coverage2d {

// From P's result: a tile's geometry key and its draws' colours in paint
// order, or a flat tile's one value. One for each kTile rows of pixels, from the top. `rest`: words for all else
// that a pixel of the picture depends on, the same in each row. Throws where
// the step was drawn without keys.
std::vector<std::array<uint64_t, 2>> row_hashes(const TileLists& lists, const CpuStep& step, std::span<const uint32_t> rest);
// From the description alone, without drawing anything: a row holds each draw whose own path, with its stroke, reaches
// into it. So a long path that changes at one end is named in all its rows.
std::vector<std::array<uint64_t, 2>> row_hashes(const scene::FrameDescription& frame, size_t step, int width, int height,
                                                const CpuResources& resources, std::span<const uint32_t> rest);
// Of a picture that has no overlay at all, `rows` tiles high. It equals no drawn step's.
std::vector<std::array<uint64_t, 2>> row_hashes(size_t rows, std::span<const uint32_t> rest);

}  // namespace palladion::render::coverage2d
