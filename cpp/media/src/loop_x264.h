// The frame loop's x264 sink (loop_encoder.h, VideoFormat::codec H.264), beside VideoToolbox's: what loop_videotoolbox.mm
// hands on where the format asks for it.
#pragma once

#include "palladion/media/loop_encoder.h"

#include <memory>
#include <string>

namespace palladion::media {

std::shared_ptr<LoopEncoder> createX264LoopEncoder(gpu::Device&, const LoopEncoderOptions&, std::string* error);
std::shared_ptr<LoopEncoderSink> createX264LoopSink(std::shared_ptr<LoopEncoder>, const LoopEncoderSinkOptions&,
                                                    std::string* error);
std::string x264StreamSettings(const LoopEncoderOptions&);

}  // namespace palladion::media
