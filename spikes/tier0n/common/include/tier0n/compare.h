// The spike's cheapest strong check (spikes/tier0n): a candidate's strip buffer against production's,
// independent of where in `data` and `commands` either one put things. Two buffers are equivalent when
// every wide tile holds the same commands in the same order, each with the same data words, the same
// complex bits, and the frame, mode, sample bits, paints and simple/complex lists agree; production's
// resolve (CPU mirror or GPU) then computes the same Y5 from both, bit for bit.
#pragma once
#include <string>

#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"

namespace tier0n {

namespace t0 = palladion::render::tier0;

// "" when equivalent, else the first difference, named (wide tile, command, word).
std::string compare(const t0::StripBuffer& expected, const t0::StripBuffer& actual);

// "" when two resolved overlays are bit-identical (rgba, b_s, entity), else the first differing pixel.
std::string compare(const t0::Overlay& expected, const t0::Overlay& actual);

// BLAKE3-free FNV-1a over the decoded form (layout independent), for logs.
uint64_t decoded_hash(const t0::StripBuffer& b);

}  // namespace tier0n
