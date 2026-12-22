// One HEVC picture from strips (C12 N4, docs/doperpowers/plans/2026-12-22-c12-n4-strips.md): each strip of whole rows of
// blocks comes from an encoder session of its own, and only the strips that changed are encoded. The others get a slice
// of about 12 bytes that repeats their rows of the picture before.
//
// The strips' sessions must keep to themselves (NVENC: enableConstrainedEncoding, disableDeblockAcrossSliceBoundary and
// constrainedFrame): no motion vector and no filter may cross a strip's edge. This writer cannot see a motion vector, so
// only decoding shows a session that does not.
//
// One stream can hold parts of whole pictures, from one more session, and parts of strips; it changes over at a key
// frame. Both state the same parameter sets before every key frame: the whole pictures' own and, under another number,
// the strips' picture parameters, which are the same with filtering across slices off. So any two streams of the same
// settings join, whatever they hold, and a stream can begin before the strips' sessions are open.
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

class HevcStrips {
public:
    // `whole`: the parameter sets of the session for whole pictures, in Annex B. `rows`: the strips' heights from the top
    // down in pixels, whole rows of blocks each and the last one to the picture's end. Null, with the reason in *why, where
    // they do not make one picture.
    static std::unique_ptr<HevcStrips> create(std::span<const uint8_t> whole, std::span<const uint32_t> rows,
                                              std::string* why = nullptr);
    ~HevcStrips();
    HevcStrips(const HevcStrips&) = delete;
    HevcStrips& operator=(const HevcStrips&) = delete;

    // The strips' sessions, by the parameter sets each states; before the first picture(). Empty, or why they are not
    // strips of this picture: they may differ from the whole picture's session in the size, the level and filtering
    // across slices alone. Whole pictures go on after that.
    std::string open(std::span<const std::span<const uint8_t>> sets);

    // What stands before every key frame of the stream.
    std::span<const uint8_t> parameterSets() const;

    // Both return the picture's access unit, valid until the next call and, for whole(), while `annexB` is; empty once
    // something was refused, with the reason in refusal() and error().
    //
    // A picture of the session for whole pictures, as it came but for a key frame's parameter sets.
    std::span<const uint8_t> whole(std::span<const uint8_t> annexB);
    // A picture of strips: each session's access unit, or nothing where its rows are the last picture's. A key frame has
    // every strip's, a key frame too; the first picture, and the first after whole pictures, must be one.
    std::span<const uint8_t> picture(std::span<const std::span<const uint8_t>> strips);

    HevcRefusal refusal() const;
    const std::string& error() const;  // empty while nothing was refused

private:
    struct Impl;
    explicit HevcStrips(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::media
