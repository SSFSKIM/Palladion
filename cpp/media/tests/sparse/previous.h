#pragma once
#include "palladion/ir/hash.h"

namespace palladion::sparse {
inline bool changed_locally(std::span<const ir::Hash> before,std::span<const ir::Hash> after,
                            std::span<const uint32_t> local) {
    if (before.size()!=after.size()) return false;
    for (auto i : local) if (i<before.size() && before[i]!=after[i]) return true;
    return false;
}

// Only these private FFV1 parts, written by this process. Check the bytes
// delivered to the first encoder, not a digest made by the decoder itself.
inline bool matches(std::string_view data, size_t frame, std::span<const ir::Hash> expected) {
    if (!frame || expected.empty() || data.size()%frame || data.size()/frame != expected.size()) return false;
    for (const auto& h : expected) {
        if (ir::blake3({reinterpret_cast<const uint8_t*>(data.data()),frame}) != h) return false;
        data.remove_prefix(frame);
    }
    return true;
}
}
