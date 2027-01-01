// H.264 from pictures in the CPU's memory, by x264 in this process: what the frame loop's x264 sink (loop_x264.cpp) makes
// of its surfaces. No GPU and no file.
//
// It is made for speed: the preset "ultrafast" at a constant quantizer. That needs none of x264's looks at a picture before
// it codes it, and is about twice as fast as the same preset at a constant rate factor for as many bytes.
//
// A frame that shows what the one before it does is a repeat, which this writes itself: a picture of skipped macroblocks
// alone, some ten bytes, that a decoder shows as an exact copy. x264 is not told of them, so they cost nothing, and its
// later pictures are numbered on past them: every picture here is a reference, and predicts from the one before it.
#pragma once

#include "palladion/media/video.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <string>
#include <vector>

struct x264_t;

namespace palladion::media {

// Appends one slice of Annex B, a P or an I slice of a stream as this file makes them, with its frame number set to `number`
// (4 bits). False for one it cannot read.
bool appendNumbered(std::vector<uint8_t>& out, std::span<const uint8_t> unit, uint32_t number);
// Appends a picture of `macroblocks` skipped ones: the picture before it once more.
void appendRepeat(std::vector<uint8_t>& out, uint32_t macroblocks, uint32_t number);

class X264Stream {
public:
    struct Picture {  // NV12
        const uint8_t* luma = nullptr;
        size_t lumaPitch = 0;
        const uint8_t* chroma = nullptr;
        size_t chromaPitch = 0;
    };
    struct Out {
        // A frame's bytes, Annex B, a key frame's with the parameter sets before it; whether x264 coded it. False ends the stream.
        std::function<bool(std::span<const uint8_t>, bool coded)> frame;
        std::function<void()> partEnds;  // all of its frames were given out
    };
    X264Stream(const VideoFormat& f, uint32_t qp, Out out) : format_(f), qp_(qp), out_(std::move(out)) {}
    ~X264Stream();
    X264Stream(const X264Stream&) = delete;
    X264Stream& operator=(const X264Stream&) = delete;

    // Each empty when it went well, or why it did not; nothing is to be asked of the stream afterwards.
    std::string open();
    // One picture that stands for `count` frames. It is read before this returns. `key`: a stream can begin with it.
    std::string encode(const Picture&, bool key, uint32_t count);
    std::string more(uint32_t count);  // so many frames more like the last one
    std::string endPart();
    std::string finish();  // the pictures that x264 still holds: some, as it codes several at once

private:
    struct Waiting {
        uint32_t frames = 0;   // of the picture, or more of the one before; 0: the part ends
        bool picture = false;  // x264 has it
    };
    std::string take(int bytes, const void* units, int count);
    std::string repeat(uint32_t frames);
    std::string settle();  // what waits for no picture

    const VideoFormat format_;
    const uint32_t qp_;
    const Out out_;
    x264_t* x264_ = nullptr;
    int64_t given_ = 0;
    std::deque<Waiting> waiting_;
    uint32_t number_ = 0;  // the last picture's that was given out
    std::vector<uint8_t> bytes_;
    std::string said_;  // x264's last error
};

// The version and the settings, for streamSettings.
std::string x264Settings(uint32_t qp);

}  // namespace palladion::media
