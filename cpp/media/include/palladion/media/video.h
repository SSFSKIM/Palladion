// What a video stream is, and the colour tags it carries (C1 FD12; contract Y11).
//
// The tags say what a video's samples are, which follows from its output (palladion/ir/output_transform.h). Of sRGB, the
// default: BT.709 primaries and matrix, limited range and the sRGB transfer, because its frames hold sRGB-encoded values
// (root I4) and the conversion applies the BT.709 matrix to those. Every place that writes or checks a tag reads it from
// videoTags: the GPU conversion's matrix, the VideoToolbox and NVENC session settings, the bitstream rewrite and container
// tags of the ffmpeg child, and encode-check's ffprobe assertions.
#pragma once

#include "palladion/ir/output_transform.h"

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::media {

// A frame rate as a rational number of frames per second, num / den, both positive (30000/1001 for 29.97).
struct Rate {
    uint32_t num = 60, den = 1;
    std::string str() const;  // "num/den", as ffmpeg and ffprobe write it
};

// How its pictures are coded. H.264 is x264's alone, for a Mac's quick previews (loop_encoder.h): 8 bits, sRGB.
enum class Codec : uint8_t { Hevc, H264 };
constexpr const char* name(Codec c) { return c == Codec::H264 ? "h264" : "hevc"; }  // as ffmpeg has it

struct VideoFormat {
    uint32_t width = 0, height = 0;  // a multiple of 4 and of 2 (4:2:0 with 4-byte words)
    Rate rate;
    // Of a sample: 8, or 10, which only the hardware sinks write (loop_encoder.h; sink.h, on NVENC).
    uint32_t bits = 8;
    // What its samples are. All but sRGB have 10 bits, and only the frame loop's encoder writes them.
    ir::OutputTransform output = ir::OutputTransform::Srgb;
    Codec codec = Codec::Hevc;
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
    // The matrix's luma weights, which the GPU conversion applies to the encoded R'G'B'.
    double kr, kb;
};
// Of a video of 8 bits a chroma sample is the mean of its 2x2 block, and so sits at the centre of its four luma samples
// (type 1). PQ's standard asks for the place of the top left one (type 2). Of 10 bits the others have it at the block's left.
inline constexpr ColourTags kColourTags[] = {
    {1, 13, 1, false, 1, "bt709", "iec61966-2-1", "bt709", "tv", "center", 0.2126, 0.0722},            // sRGB
    {1, 1, 1, false, 1, "bt709", "bt709", "bt709", "tv", "center", 0.2126, 0.0722},                    // Rec.709
    {12, 13, 1, false, 1, "smpte432", "iec61966-2-1", "bt709", "tv", "center", 0.2126, 0.0722},        // Display P3
    {9, 16, 9, false, 2, "bt2020", "smpte2084", "bt2020nc", "tv", "topleft", 0.2627, 0.0593},          // PQ
};
constexpr const ColourTags& videoTags(ir::OutputTransform t) { return kColourTags[size_t(t)]; }
// The tags of a video whose samples have `bits`. Those of 10 have chroma at the left of its block, between the two rows
// (type 0), where a player takes it to be that reads no tag (H.265, E.3.1, of a stream that has none); PQ keeps its place.
constexpr ColourTags videoTags(ir::OutputTransform output, uint32_t bits) {
    ColourTags t = videoTags(output);
    if (bits == 10 && t.chromaLocation == 1) t.chromaLocation = 0, t.chromaLocationName = "left";
    return t;
}
constexpr ColourTags videoTags(const VideoFormat& f) { return videoTags(f.output, f.bits); }

// What a stream's settings (streamSettings) say of its output, " PQ" for one: nothing for sRGB, whose chunks keep their keys.
std::string outputSettings(const VideoFormat&);

// ffmpeg options that tag a stream so, in the order primaries, transfer, matrix, range, chroma location (an RGB stream
// takes the first two).
std::vector<std::string> ffmpegTagArgs(const ColourTags&);
// The bitstream filter that writes the tags into an HEVC stream's VUI, whatever the encoder wrote.
std::string hevcMetadataFilter(const ColourTags&);

// What a PQ video says of the display it was made for: SMPTE ST 2086's mastering display colour volume (P3-D65 primaries,
// 1,000 nits, 0.0001 nits) and CTA-861.3's content light level, whose two figures are 0, not known. Each as HEVC's message
// and MP4's box carry it (H.265 D.2.28 and D.2.35; ISO/IEC 14496-12's mdcv and clli): green, blue, red and white in steps
// of 0.00002, luminances in steps of 0.0001 nits, high byte first.
inline constexpr uint8_t kMasteringDisplay[24] = {
    0x33, 0xc2, 0x86, 0xc4, 0x1d, 0x4c, 0x0b, 0xb8, 0x84, 0xd0, 0x3e, 0x80,  // 0.265 0.690, 0.150 0.060, 0.680 0.320
    0x3d, 0x13, 0x40, 0x42,                                                  // 0.3127 0.3290
    0x00, 0x98, 0x96, 0x80, 0x00, 0x00, 0x00, 0x01};
inline constexpr uint8_t kLightLevel[4] = {0, 0, 0, 0};

}  // namespace palladion::media
