// The ffmpeg command line of a readback sink (B18's settings, in their one place): the present sink (readback.cpp) and
// the frame loop's ported one (loop_sinks.cpp) both build it here, so the two cannot drift. No RHI.
#pragma once

#include "palladion/media/video.h"

#include <string>
#include <vector>

namespace palladion::media {

// ffmpeg's arguments (without the program) for raw frames of `format` read from its standard input and written to
// `output`: NV12 (`nv12`) or RGBA8, each tagged with kVideoTags as far as the layout carries them, then `codecArgs`, or
// when empty FFV1 version 3 in Matroska (yuv420p from NV12, bgra from RGBA8: repackings ffmpeg makes bit-exactly).
std::vector<std::string> readbackFfmpegArgs(const VideoFormat& format, bool nv12,
                                            const std::vector<std::string>& codecArgs, const std::string& output);

}  // namespace palladion::media
