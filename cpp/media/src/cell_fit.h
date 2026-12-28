// The cells that fit what moves in some pictures (C12 N4, docs/doperpowers/plans/2026-12-25-c12-n4-cells.md): the picture cut
// from top to bottom at most once, and each side into rows, so that the encoder's work is least. Whole numbers alone, so the
// same pictures give the same cells everywhere.
#pragma once

#include "palladion/media/hevc_cells.h"
#include "palladion/render/loop/row_hashes.h"

#include <cstdint>
#include <span>
#include <vector>

namespace palladion::media {

// What a picture costs an encoder engine, in pixels: its own and a fixed share. Measured on the L4 from 256x64 to
// 3840x2160: 0.076 ms beside 2.09 million pixels a millisecond.
constexpr uint64_t encodingCost(uint32_t width, uint32_t height) { return 160000 + uint64_t(width) * height; }

// What a picture changes in the one before it: for each row of blocks, a bit for each place of row_hashes.h from the left.
using Moved = std::vector<uint64_t>;

class CellFit {
public:
    static constexpr uint32_t kBlock = 32;        // a cell's rows are whole ones, two at least
    static constexpr uint32_t kNarrowest = 256;   // a cell, as every level of HEVC allows a tile
    static constexpr uint32_t kWidest = 64 * render::loop::kPlaceWidth;  // a picture this can cut

    // `most`: cells in a picture, 2 to 32. Up to kWidest wide and from four blocks high.
    CellFit(uint32_t width, uint32_t height, uint32_t most);

    // Where a picture may be cut from top to bottom: at places, and in a wide picture at every other one, so that a stream
    // states no more than 31 of them.
    static std::vector<uint32_t> cuts(uint32_t width);

    // Null hashes, or of another picture's length: everything.
    Moved moved(const render::loop::RowHashes* before, const render::loop::RowHashes* now) const;
    // Among cuts with room around what moves, the cells that would have cost least, a key frame's and these
    // pictures', in the order of hevc_cells.h.
    std::vector<HevcCell> cells(std::span<const Moved> pictures) const;
    // A bit for each cell that a picture changes, the first one's lowest.
    uint32_t changed(const Moved&, std::span<const HevcCell>) const;
    // Places on either side of a cut. A change in any of them ends this part before it can show a seam.
    Moved borders(std::span<const HevcCell>) const;
    // The least the changed places of a picture can cost in any cells; 0 where nothing changed.
    uint64_t least(const Moved&) const;

private:
    struct Side;
    Side side(std::span<const Moved> pictures, uint32_t left, uint32_t right, uint32_t most) const;
    uint32_t places() const { return render::loop::places_across(width_); }
    uint32_t rows() const { return (height_ + kBlock - 1) / kBlock; }  // of blocks

    const uint32_t width_, height_, most_;
};

}  // namespace palladion::media
