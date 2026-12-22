#include "palladion/media/video.h"

namespace palladion::media {

std::string Rate::str() const { return std::to_string(num) + "/" + std::to_string(den); }

std::string validate(const VideoFormat& f) {
    if (f.width == 0 || f.height == 0 || f.width % 4 || f.height % 2)
        return "frame size " + std::to_string(f.width) + "x" + std::to_string(f.height) +
               ": the width must be a positive multiple of 4 and the height a positive multiple of 2";
    if (f.rate.num == 0 || f.rate.den == 0) return "frame rate " + f.rate.str() + " is not positive";
    if (f.bits != 8 && f.bits != 10) return "samples of " + std::to_string(f.bits) + " bits: a video has 8 or 10";
    return {};
}

std::string validateEightBits(const VideoFormat& f) {
    std::string why = validate(f);
    if (why.empty() && f.bits != 8) why = "this sink writes 8 bits a sample; 10 are the frame loop's encoder's";
    return why;
}

std::vector<std::string> ffmpegTagArgs() {
    return {"-color_primaries", kVideoTags.primariesName, "-color_trc", kVideoTags.transferName,
            "-colorspace",      kVideoTags.matrixName,    "-color_range", kVideoTags.rangeName,
            "-chroma_sample_location", kVideoTags.chromaLocationName};
}

std::string hevcMetadataFilter() {
    return "hevc_metadata=colour_primaries=" + std::to_string(kVideoTags.primaries) +
           ":transfer_characteristics=" + std::to_string(kVideoTags.transfer) +
           ":matrix_coefficients=" + std::to_string(kVideoTags.matrix) +
           ":video_full_range_flag=" + std::string(kVideoTags.fullRange ? "1" : "0") +
           ":chroma_sample_loc_type=" + std::to_string(kVideoTags.chromaLocation);
}

}  // namespace palladion::media
