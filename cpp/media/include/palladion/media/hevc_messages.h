// The messages of a PQ stream (HEVC, Annex B): what video.h's kMasteringDisplay and kLightLevel say, as H.265 D.2 has it.
#pragma once

#include "palladion/media/video.h"

#include <cstdint>
#include <span>
#include <vector>

namespace palladion::media {

// Puts both into an access unit that states its parameter sets, which every key frame of our encoders' does, between them
// and the picture: `out` is then the whole unit. False where there is nothing to put: another output, or no parameter sets.
// Neither encoder is asked for them, so a picture made of several sessions' strips has them once too: this is called on
// the whole.
bool withDisplayMessages(ir::OutputTransform, std::span<const uint8_t> unit, std::vector<uint8_t>& out);

}  // namespace palladion::media
