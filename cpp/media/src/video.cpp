#include "palladion/media/video.h"

namespace palladion::media {

std::string Rate::str() const { return std::to_string(num) + "/" + std::to_string(den); }

std::string validate(const VideoFormat& f) {
    if (f.width == 0 || f.height == 0 || f.width % 4 || f.height % 2)
        return "frame size " + std::to_string(f.width) + "x" + std::to_string(f.height) +
               ": the width must be a positive multiple of 4 and the height a positive multiple of 2";
    if (f.rate.num == 0 || f.rate.den == 0) return "frame rate " + f.rate.str() + " is not positive";
    if (f.bits != 8 && f.bits != 10) return "samples of " + std::to_string(f.bits) + " bits: a video has 8 or 10";
    if (f.output != ir::OutputTransform::Srgb && f.bits != 10)
        return "a video in " + std::string(ir::name(f.output)) + " has samples of 10 bits, not " + std::to_string(f.bits);
    if (f.codec == Codec::H264 && f.bits != 8) return "a video in H.264 has samples of 8 bits, not " + std::to_string(f.bits);
    return {};
}

std::string validateEightBits(const VideoFormat& f) {
    std::string why = validate(f);
    if (why.empty() && f.bits != 8) why = "this sink writes 8 bits a sample, not 10";
    return why;
}

std::string outputSettings(const VideoFormat& f) {
    return f.output == ir::OutputTransform::Srgb ? "" : " " + std::string(ir::name(f.output));
}

std::vector<std::string> ffmpegTagArgs(const ColourTags& t) {
    return {"-color_primaries", t.primariesName, "-color_trc", t.transferName, "-colorspace", t.matrixName,
            "-color_range", t.rangeName, "-chroma_sample_location", t.chromaLocationName};
}

std::string hevcMetadataFilter(const ColourTags& t) {
    return "hevc_metadata=colour_primaries=" + std::to_string(t.primaries) + ":transfer_characteristics=" + std::to_string(t.transfer) +
           ":matrix_coefficients=" + std::to_string(t.matrix) + ":video_full_range_flag=" + std::string(t.fullRange ? "1" : "0") +
           ":chroma_sample_loc_type=" + std::to_string(t.chromaLocation);
}

}  // namespace palladion::media
