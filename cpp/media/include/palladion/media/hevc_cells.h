// One HEVC picture from cells (C12 N4, docs/doperpowers/plans/2026-12-25-c12-n4-cells.md): each cell, a rectangle of whole
// blocks, comes from an encoder session of its own, and only the cells that changed are encoded. The others get a slice of
// about 12 bytes that repeats their part of the picture before.
//
// The cells' sessions must keep to themselves (NVENC: enableConstrainedEncoding, disableDeblockAcrossSliceBoundary and
// constrainedFrame): no motion vector and no filter may cross a cell's edge. This writer cannot see a motion vector, so
// only decoding shows a session that does not.
//
// Two sessions code either side of an edge with other errors, and on soft light that shows as a line. So the stream may ask
// the decoder to filter the edge like any other between two blocks (`across`). No session knows of it: its next picture
// refers to pixels up to five from an edge that the decoder has changed since. What moves carries them on, until the next
// key frame. The filter changes a pixel by a fraction of what the quantizer does, so the video is no further from its frames.
//
// A picture is cut from top to bottom at most once, into two tiles, and each side into rows, a slice each. The cells may
// change at a key frame, and one stream can hold parts of whole pictures too, from one more session. Every key frame states
// the same parameter sets: the whole pictures' own and, under other numbers, the same for pictures of cells, once
// without tiles and once for each place where a picture may be cut. So any two streams of the same settings join, whatever
// they hold, and a stream can begin before the cells' sessions are open.
//
// What comes out is an ordinary stream, one access unit a picture, which HevcRepeats takes like an encoder's. The coded
// blocks are copied as they are. It decodes nothing and holds no device, encoder or file. One thread at a time.
#pragma once

#include "palladion/media/hevc_repeats.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

// A part of a picture, in pixels.
struct HevcCell {
    uint32_t left = 0, top = 0, width = 0, height = 0;
    bool operator==(const HevcCell&) const = default;
};

class HevcCells {
public:
    // `whole`: the parameter sets of the session for whole pictures, in Annex B. `cuts`: where a picture may be cut from top
    // to bottom, in pixels from the left: whole blocks, and at least 256 from either side (what every level allows a tile).
    // `across`: the decoder filters across the cells' edges; without it each cell decodes to its session's own pixels. Null,
    // with the reason in *why, where that cannot be.
    static std::unique_ptr<HevcCells> create(std::span<const uint8_t> whole, std::span<const uint32_t> cuts, bool across,
                                             std::string* why = nullptr);
    ~HevcCells();
    HevcCells(const HevcCells&) = delete;
    HevcCells& operator=(const HevcCells&) = delete;

    // Whether a session's pictures can be cells of this stream, by the parameter sets it states: empty, or why not. They may
    // differ from the whole pictures' in the size, the level and filtering across slices alone.
    std::string takes(std::span<const uint8_t> sets) const;

    // What stands before every key frame of the stream.
    std::span<const uint8_t> parameterSets() const;

    // Both return the picture's access unit, valid until the next call and, for whole(), while `annexB` is; empty once
    // something was refused, with the reason in refusal() and error().
    //
    // A picture of the session for whole pictures, as it came but for a key frame's parameter sets.
    std::span<const uint8_t> whole(std::span<const uint8_t> annexB);
    // A picture of cells: each session's access unit, or nothing where the cell shows what it did in the last picture. The
    // cells are in the order of their slices, the left side's from the top down and then the right side's, each of whole
    // blocks but at the picture's end. They change at a key frame only, which has every cell's, a key frame too; the first
    // picture, and the first after whole pictures, must be one.
    std::span<const uint8_t> picture(std::span<const HevcCell> cells, std::span<const std::span<const uint8_t>> coded);

    HevcRefusal refusal() const;
    const std::string& error() const;  // empty while nothing was refused

private:
    struct Impl;
    explicit HevcCells(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::media
