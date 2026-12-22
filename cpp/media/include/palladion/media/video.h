// What a video stream is, and the colour tags it carries (C1 FD12; contract Y11).
//
// The tags are provisional (FD12): BT.709 primaries and matrix, limited range, the sRGB transfer, because the frames the
// renderer hands a sink hold sRGB-encoded values (root I4) and the conversion applies the BT.709 matrix to those
// encoded values. C4's player test fixes the convention. Every place that writes or checks a tag reads it from
// kVideoTags: the GPU conversion's matrix, the VideoToolbox and NVENC session settings, the bitstream rewrite and
// container tags of the ffmpeg child, and encode-check's ffprobe assertions.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::media {

// A frame rate as a rational number of frames per second, num / den, both positive (30000/1001 for 29.97).
struct Rate {
    uint32_t num = 60, den = 1;
    std::string str() const;  // "num/den", as ffmpeg and ffprobe write it
};

struct VideoFormat {
    uint32_t width = 0, height = 0;  // a multiple of 4 and of 2 (4:2:0 with 4-byte words)
    Rate rate;
    // Of a sample: 8, or 10, which only the hardware sinks write (loop_encoder.h; sink.h, on NVENC).
    uint32_t bits = 8;
    // Bytes of one NV12 frame with rows `pitch` bytes apart (pitch >= width): luma rows, then interleaved CbCr rows.
    uint64_t nv12Bytes(uint32_t pitch) const { return uint64_t(pitch) * height * 3 / 2; }
};
// An empty string if the format can be encoded; otherwise why not.
std::string validate(const VideoFormat&);
// The same for a sink whose pictures are of 8 bits.
std::string validateEightBits(const VideoFormat&);

// Colour tags, as ITU-T H.273 code points (what HEVC's VUI and an MP4 'colr' box carry) and as ffmpeg's names for
// them (what ffprobe prints).
struct ColourTags {
    uint8_t primaries;  // H.273 ColourPrimaries
    uint8_t transfer;   // H.273 TransferCharacteristics
    uint8_t matrix;     // H.273 MatrixCoefficients
    bool fullRange;     // video_full_range_flag
    uint8_t chromaLocation;  // H.273 chroma_sample_loc_type (both fields): where the GPU conversion sites chroma
    const char* primariesName;
    const char* transferName;
    const char* matrixName;
    const char* rangeName;
    const char* chromaLocationName;
    // The BT.709 matrix's luma weights, which the GPU conversion applies to sRGB-encoded R'G'B'.
    double kr, kb;
};
// Chroma is a 2x2 box average, so sited at the centre of its four luma samples (type 1).
inline constexpr ColourTags kVideoTags{1, 13, 1, false, 1, "bt709", "iec61966-2-1", "bt709", "tv", "center",
                                       0.2126, 0.0722};

// ffmpeg options that tag a stream with kVideoTags, in the order primaries, transfer, matrix, range, chroma location
// (an RGB stream takes the first two).
std::vector<std::string> ffmpegTagArgs();
// The bitstream filter that writes kVideoTags into an HEVC stream's VUI, whatever the encoder wrote.
std::string hevcMetadataFilter();

}  // namespace palladion::media
