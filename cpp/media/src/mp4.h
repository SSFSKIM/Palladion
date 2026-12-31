// A finished .mp4 (C7 D16): the pictures of HEVC or H.264 elementary streams and the packets of an AAC track, copied once, behind
// an index that is worked out first. ffmpeg's stream copy writes the file twice to put the index in front, and says
// nothing of what it wrote, so that it had to be read back.
#pragma once

#include "palladion/media/video.h"

#include <cstdint>
#include <span>
#include <string>

namespace palladion::media {

struct Mp4Request {
    std::span<const std::string> chunks;  // each opens with its parameter sets, the same in all, and a key frame
    uint64_t frames = 0;                  // of all of them together
    Rate rate;
    ir::OutputTransform output_transform = ir::OutputTransform::Srgb;  // of their samples
    uint32_t bits = 8;                                                 // of each
    Codec codec = Codec::Hevc;                                         // of the chunks
    std::string sound;  // AAC in ADTS, 48 kHz, two channels, its first packet 1024 samples early; empty: none
    uint64_t soundSamples = 0;
    std::string output;  // written as it is, so a name nobody reads yet
    std::string head;    // a file name of the caller's for ffmpeg's part, the description of the pictures
    std::string ffmpeg;
};
bool writeMp4(const Mp4Request&, std::string* error);

}  // namespace palladion::media
