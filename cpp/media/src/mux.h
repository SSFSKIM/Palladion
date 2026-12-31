// What the two hardware sinks share: the MP4 muxer (the ffmpeg binary, stream copy) and HEVC bitstream framing.
#pragma once

#include "palladion/media/process.h"
#include "palladion/media/video.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace palladion::media {

// An ffmpeg child that reads the format's Annex B elementary stream (frames in presentation order: the encoders reorder
// nothing) on its standard input and writes `output` as MP4: one timestamp per frame on the format's rate, the colour
// tags of videoTags in the bitstream's VUI and in the container, the 'hvc1' or 'avc1' sample entry.
std::unique_ptr<ChildProcess> startMp4Muxer(const std::string& ffmpeg, const VideoFormat&, const std::string& output,
                                            std::string* error);

// Appends NAL units given with big-endian length prefixes of `lengthSize` bytes (VideoToolbox's sample data) to `out`
// as Annex B (each behind a four-byte start code). False if a length runs past the end.
bool appendAnnexB(std::vector<uint8_t>& out, const uint8_t* data, size_t size, int lengthSize);
// Appends one NAL unit behind a four-byte start code.
void appendNal(std::vector<uint8_t>& out, const uint8_t* nal, size_t size);

}  // namespace palladion::media
