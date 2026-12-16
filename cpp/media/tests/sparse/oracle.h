#pragma once
#include "../../src/convert.h"
#include "plan.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>

namespace palladion::sparse {
using Bytes = std::vector<std::byte>;
struct Result {
    Bytes buffer, planes;
};
struct Scene {
    U w, h, pitch;
    U cols() const { return (w + 63) / 64; }
    U last() const { return cols() * ((h + 3) / 4) - 1; }
    B size() const { return B(pitch) * h * 3 / 2; }
    std::vector<U> changes(U edit) const {
        if (!edit) return {};
        if (edit == 1) return {0,31,32,63,64,last()};
        if (edit == 2) return {32,last()};
        // Synthetic stress with a long, odd number of overrides, not a
        // claim to reconstruct the paint or glyph scenes.
        std::vector<U> tiles;
        for (U i = 1; i <= (h == 1080 ? 61u : 1595u); ++i) tiles.push_back(20*i);
        return tiles;
    }
    // Independent dense reference: evaluate by absolute coordinates, never
    // consult a directory, packed tile list or previous frame.
    U colour(U x, U y, U edit) const {
        const U t = y / 4 * cols() + x / 64;
        if (edit == 1 && t == 31) return 0xff251307;
        if (x < 2 && y < 2) {
            const U rgb[] = {0x67742d,0x1c93a6,0xabb4a5,0x7adc13};
            return 0xff000000 | rgb[y*2+x];
        }
        if (x == 2 && !y) return 0xff95c609;
        if (edit == 3) {
            if (!t || t % 20 || t > (h == 1080 ? 1220u : 31900u)) edit = 0;
        } else if (!(t == 32 || t == last() || (edit == 1 && (t == 0 || t == 63 || t == 64)))) edit = 0;
        return 0xff000000 | ((x + 8191u*y + 937u*edit) * 2654435761u);
    }
};

// The ordinary converter, both real destination forms. Compare row padding
// in the buffer too; padding of texture readbacks is not an output.
inline void ordinary(rhi::Device& d, Scene s, U edit, Result& out) {
    using namespace rhi;
    const U stride = (s.w + 255) & ~255u;
    media::Converter c(d, {s.w, s.h, {60,1}}, s.pitch);
    ASSERT_TRUE(c.ok()) << c.error;
    auto* src = d.createTexture({Format::RGBA8Unorm,s.w,s.h,1,kTexCopyDst|kTexSampled,"dense"});
    auto* y = d.createTexture({Format::R8Unorm,s.w,s.h,1,kTexStorage|kTexCopySrc,"luma"});
    auto* uv = d.createTexture({Format::RG8Unorm,s.w/2,s.h/2,1,kTexStorage|kTexCopySrc,"chroma"});
    auto* b = d.createBuffer({s.size(),kBufReadback|kBufStorage|kBufCopyDst,"words"});
    auto* planes = d.createBuffer({B(stride)*s.h*3/2,kBufReadback|kBufCopyDst,"planes"});
    ASSERT_TRUE(src && y && uv && b && planes);
    auto* bg = c.buffer(b);
    auto* pg = c.planes(y,uv);
    ASSERT_TRUE(bg && pg);
    std::vector<U> rgba(B(s.w)*s.h);
    for (U j = 0; j < s.h; ++j)
        for (U i = 0; i < s.w; ++i) rgba[j*s.w+i] = s.colour(i,j,edit);
    d.writeTexture(src,rgba.data(),s.w*4);
    auto* enc = d.beginCommands();
    ASSERT_TRUE(enc);
    enc->clearBuffer(b,0,s.size());
    const bool ok = c.recordBuffer(*enc,*src,bg) && c.recordPlanes(*enc,*src,pg);
    if (ok) {
        enc->copyTextureToBuffer(y,planes,0,stride);
        enc->copyTextureToBuffer(uv,planes,B(stride)*s.h,stride);
    }
    const auto serial = d.submit(enc);
    c.submitted();
    d.wait(serial);
    ASSERT_TRUE(ok);
    auto* words = static_cast<const std::byte*>(d.mapRead(b));
    auto* data = static_cast<const std::byte*>(d.mapRead(planes));
    ASSERT_TRUE(words && data);
    out.buffer.assign(words,words+s.size());
    for (U row = 0; row < s.h*3/2; ++row) {
        const auto* r = data + row*stride;
        out.planes.insert(out.planes.end(),r,r+s.w);
    }
    d.destroy(bg);
    d.destroy(pg);
    for (auto* tex : {src,y,uv}) d.destroy(tex);
    d.destroy(b);
    d.destroy(planes);
}
}
