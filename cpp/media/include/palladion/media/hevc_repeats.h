// HEVC repeat pictures (C12 N4): a held frame is encoded once, and each later frame of the hold is a small constructed
// picture that repeats it exactly.
//
// The writer sits between a hardware encoder and its file and works on the encoder's bytes alone: it decodes nothing,
// and holds no device, encoder or file. It is given one encoded frame at a time with the number of frames that repeat
// it, and hands on one access unit for every frame, in frame order: the encoder's own, then its repeats. A repeat is a
// P picture whose every block is skipped with zero motion, so it decodes to exactly the picture before it. The
// encoder's later pictures, up to the next key frame, get a new picture order count and reference set in their slice
// headers, and their slice data is passed on by reference, never copied.
//
// What it accepts: I and P pictures in output order with one active reference picture, any number of slices, each part
// opening with a key frame. Anything else is refused by name (HevcRefusal), and nothing more is written after that.
//
// The reference is the ledger 2026-12-22-c7-repeat-pictures-decoders and hevc.py beside it: the writer's NAL units are
// hevc.py's, byte for byte. Between them the encoder's own start codes are kept, where hevc.py writes four-byte ones.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

enum class HevcRefusal : uint8_t {
    None,
    BSlices,
    Reordering,           // the picture order does not rise from one access unit to the next, or a leading picture
    SeveralReferences,    // a P slice with more than one active reference picture
    LongTermReferences,
    HiddenPicture,        // a picture the decoder does not show
    Tiles,                // without picture parameters beside them that have none, which a repeat then uses
    Extension,            // a range, multilayer, 3D, screen-content or unknown extension of a parameter set
    Layers,               // a NAL unit of another layer
    HrdParameters,        // buffer timing (in the VPS or the SPS), which inserted pictures would break
    FieldPictures,
    SeparateColourPlanes,
    PictureSize,          // beyond level 6.2, or not whole coding blocks
    EndOfSequence,        // an end-of-sequence or end-of-bitstream NAL unit
    UnknownSlice,         // a reserved slice NAL unit type
    MissingParameterSet,
    MissingReference,     // a picture names a reference that the picture before it did not keep
    Malformed,            // cut short, or a value outside its range
    AccessUnit,           // not one picture with its parameter sets before it
    NoKeyFrame,           // a part whose first picture is not a key frame
    LongestRunNeeded,     // temporal motion prediction in a part opened without its longest run
    UnevenMotion,         // `longestRun` where temporal motion prediction spans two different distances
    RunTooLong,           // longer than the part's longest run, or than a reference set can reach (2^15 pictures)
    OrderBits,            // the picture order field is too narrow
    OrderFollowsTime,     // `longestRun` in a stream that declares its picture order proportional to time
    PictureBuffer,        // a repeat would need a picture more than the stream's decoded picture buffer
    Region,               // a skip slice over something else than whole rows of the picture or of a tile
    Cells,                // cells that do not make one picture (hevc_cells.h)
    Output,               // the callback refused an access unit
    CallOrder,            // a call outside a part
};
const char* name(HevcRefusal);

// One frame's bytes, as the pieces to write one after another: the encoder's bytes where they are, and the headers the
// writer made. Valid only inside the callback.
struct HevcAccessUnit {
    std::span<const std::span<const uint8_t>> pieces;
    size_t bytes = 0;     // of all pieces
    bool repeat = false;  // a constructed picture; false: the encoder's
    void appendTo(std::vector<uint8_t>& out) const;
};

// How a part's pictures are numbered. Two parts of one encoder configuration that are opened with the same `spaced` and
// `orderBits` carry the same parameter sets, whatever runs they hold.
struct HevcRepeatPart {
    // Unset: a picture after a run moves up by the run's length. It needs no knowledge of the runs ahead, and slices
    // without temporal motion prediction (NVENC's and VideoToolbox's, at the media sinks' settings).
    // Set: the longest run the part will hold; every picture order count is multiplied by one more than that, which
    // keeps equal distances equal, and temporal motion prediction (on by default in x265) does not scale by those.
    std::optional<uint32_t> longestRun;
    // The width of the picture order field, 4 to 16 bits and never narrower than the encoder's. 0: without `longestRun`
    // the encoder's own, so the parameter sets, and every picture before the first run, pass through untouched; with it
    // 16, so that the width does not depend on the run.
    uint32_t orderBits = 0;
};

// One encoder session's writer: any number of parts, one after another. Every call returns false once something was
// refused, with the reason in refusal() and error(); a new part clears nothing, so make a new writer to go on.
// One thread at a time.
class HevcRepeats {
public:
    // Takes one access unit; false ends the stream (HevcRefusal::Output).
    using Write = std::function<bool(const HevcAccessUnit&)>;
    explicit HevcRepeats(Write write);
    ~HevcRepeats();
    HevcRepeats(const HevcRepeats&) = delete;
    HevcRepeats& operator=(const HevcRepeats&) = delete;

    // Whether an encoder's parameter sets allow repeats, asked before a run is given to a writer: None, or what a
    // writer would refuse in them, with the reason in `why`. `annexB` holds the parameter sets, alone or in the first access
    // unit. Slices are not read, so what only they show (B slices, several references, temporal motion prediction in
    // use) is still refused by frame().
    static HevcRefusal check(std::span<const uint8_t> annexB, const HevcRepeatPart& = {}, std::string* why = nullptr);

    bool beginPart(const HevcRepeatPart& = {});
    // One encoded frame in Annex B, and how many frames repeat it. The encoder's picture is written before this
    // returns; its repeats are written by the next frame() or endPart(), because a repeat must keep the pictures the
    // encoder's next one refers to. A run with the oldest picture kept across it spans at most 2^15 pictures (nine
    // minutes at 60 a second): a longer hold needs a key frame inside it.
    bool frame(std::span<const uint8_t> annexB, uint32_t repeats);
    // So many more repeats of the last frame, for a caller that hears of them later.
    bool more(uint32_t repeats);
    bool endPart();

    HevcRefusal refusal() const;
    const std::string& error() const;  // empty while nothing was refused

    struct Stats {
        uint64_t coded = 0, repeats = 0;
        uint64_t rewrittenSlices = 0;   // the encoder's slices whose header was written anew
        uint64_t encoderBytes = 0;      // passed on by reference
        uint64_t writtenBytes = 0;      // built by the writer for each access unit: headers
        uint64_t skipSlices = 0;        // times a skip slice's data was built (once per configuration)
    };
    const Stats& stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::media
