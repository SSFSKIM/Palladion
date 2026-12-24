// AAC-LC from samples in memory, inside this process (FAAC).
#pragma once

#include "adts.h"

#include <cstdint>
#include <span>
#include <string>

namespace palladion::media {

// Encodes interleaved samples at the mix's rate as two channels, one being written to both: what plays a one-channel
// track on one side only then has nothing to get wrong. Packet k of `out` holds the transform of samples (k - 1) x 1024 to
// (k + 1) x 1024, silence standing before the first and after the last, and there is one for every such pair the samples
// reach. False with the reason when the encoder refuses.
bool encodeAac(std::span<const float> samples, uint32_t channels, Adts* out, std::string* error);

// The same of a whole track, its packets one after another in `out`: a long one is encoded as pieces side by side and joined.
// `encodes`, when given, counts the encodes it took.
bool encodeAacTrack(std::span<const float> samples, uint32_t channels, std::string* out, size_t* encodes, std::string* error);

}  // namespace palladion::media
