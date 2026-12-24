#include "palladion/media/readback_args.h"

namespace palladion::media {

std::vector<std::string> readbackFfmpegArgs(const VideoFormat& format, bool nv12,
                                            const std::vector<std::string>& codecArgs, const std::string& output) {
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y",
                                      "-f", "rawvideo", "-pix_fmt", nv12 ? "nv12" : "rgba",
                                      "-s", std::to_string(format.width) + "x" + std::to_string(format.height),
                                      "-framerate", format.rate.str()};
    // The input is tagged as the output is: ffmpeg converts frames whose tags differ from the output's (an untagged
    // input's matrix and range included), and passes on only what the frames carry. RGB frames carry the primaries and
    // the transfer; a matrix and a range belong to Y'CbCr.
    std::vector<std::string> tags = ffmpegTagArgs(videoTags(format.output));
    if (!nv12) tags.resize(4);
    args.insert(args.end(), tags.begin(), tags.end());
    for (const char* a : {"-i", "pipe:0"}) args.push_back(a);
    if (codecArgs.empty()) {
        // FFV1 version 3 holds 4:2:0 as planar; ffmpeg's NV12 to yuv420p is a repacking, so bit-exact.
        for (const char* a : {"-c:v", "ffv1", "-level", "3", "-pix_fmt", nv12 ? "yuv420p" : "bgra", "-f", "matroska"})
            args.push_back(a);
    } else {
        args.insert(args.end(), codecArgs.begin(), codecArgs.end());
    }
    args.insert(args.end(), tags.begin(), tags.end());
    args.push_back(output);
    return args;
}

}  // namespace palladion::media
