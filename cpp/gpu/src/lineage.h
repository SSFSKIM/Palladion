// Request identity at the room gate. Fixed-field comparisons stay exact even if the digest filter collides.
#pragma once

#include "palladion/gpu/gpu.h"

#include <array>
#include <bit>

namespace palladion::gpu::detail {

inline uint64_t shapeMix(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x100000001b3ull;
    return h ^ (h >> 31);
}
enum class LineageOp : uint8_t { Admit = 3, Allocate, Texture, Stage, Product, Surface, Resize, AllocateIndex };
// A full round for the tag before the first word: XORing them directly made (allocate, 256) and (stage, 258)
// indistinguishable. The digest is only a filter on fixed shapes; LineageShape equality checks every field after it.
template <size_t N>
inline LineageShape fixedShape(LineageOp op, const std::array<uint64_t, N>& words) {
    LineageShape shape;
    static_assert(N <= std::size(shape.fields));
    shape.operation = uint64_t(op);
    shape.digest = shapeMix(0xcbf29ce484222325ull, shape.operation);
    for (size_t i = 0; i < N; ++i) {
        shape.fields[i] = words[i];
        shape.digest = shapeMix(shape.digest, words[i]);
    }
    return shape;
}
inline std::array<uint64_t, 7> textureWords(const TextureDesc& t) {
    return {uint64_t(t.format), t.width, t.height, t.layers, t.levels, t.samples, t.usage};
}
// Component and plane lists have no length bound. Keep the count exactly, and hash the ordered fields with
// two separately computed streams: an xxHash64-style multiply/add/rotate round with MurmurHash3's fmix64, and a
// multiply/rotate/XOR round with the SplitMix64 finalizer. Each field enters a round of its own, count last.
template <class Part>
inline LineageShape listShape(LineageOp op, const std::vector<Part>& parts) {
    uint64_t a = 0x243f6a8885a308d3ull, b = 0x6a09e667f3bcc909ull;
    const auto mix = [&](uint64_t v) {
        a = std::rotl(a + v * 0xc2b2ae3d27d4eb4full, 31) * 0x9e3779b185ebca87ull;
        b ^= std::rotl(v * 0x87c37b91114253d5ull, 33) * 0x4cf5ad432745937full;
        b = std::rotl(b, 27) * 0xd6e8feb86659fd93ull + 0x9e3779b97f4a7c15ull;
    };
    mix(uint64_t(op));
    for (const Part& part : parts) {
        mix(uint64_t(part.kind));
        if (part.kind != SlotKind::Texture) mix(part.bytes);
        else
            for (uint64_t v : textureWords(part.texture)) mix(v);
    }
    mix(parts.size());
    a = (a ^ (a >> 33)) * 0xff51afd7ed558ccdull;
    a = (a ^ (a >> 33)) * 0xc4ceb9fe1a85ec53ull;
    b = (b ^ (b >> 30)) * 0xbf58476d1ce4e5b9ull;
    b = (b ^ (b >> 27)) * 0x94d049bb133111ebull;
    return {a ^ (a >> 33), uint64_t(op), {parts.size(), b ^ (b >> 31)}};
}

// A frame's request stays inside the layer. Share one immutable placement list with the recording (a later pass
// refusal needs that recording's own list), the frame and any in-flight call or wait that names it. The list is the
// exact sequence of placed descriptors, not graph identity: independently built equal graphs can be retries.
struct FrameRequest {
    uint32_t streamKey = 0;
    uint64_t bytes = 0;
    struct Placements {
        uint64_t digest = 0;
        std::vector<uint64_t> words;
        bool operator==(const Placements&) const = default;
    };
    std::shared_ptr<const Placements> record;
    explicit operator bool() const { return record || bytes; }
    bool operator==(const FrameRequest& r) const {
        if (record != r.record) return record && r.record && *record == *r.record;
        return streamKey == r.streamKey && bytes == r.bytes;
    }
};

}  // namespace palladion::gpu::detail
