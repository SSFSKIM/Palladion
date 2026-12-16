#pragma once
#include "plan.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace palladion::sparse {
using PlaneBytes = std::span<const std::byte>;

// One tightly packed buffer for the pipe. The GPU converted the strip as
// a single 64x4N picture, so the 2N chroma rows follow *all* 4N luma rows.
inline void patch_rows(U w, U h, std::vector<uint8_t>& out, std::span<const U> ids, PlaneBytes strip) {
    const B area = B(w)*h;
    if (!w || !h || w%4 || h%2 || area > UINT32_MAX / 3 * 2 ||
        out.size() != area*3/2 || ids.size() > area || strip.size() != ids.size()*384)
        throw std::invalid_argument("bad NV12 layout");

    const U cols = (w+63)/64;
    const U tiles = cols*((h+3)/4);
    for (size_t k=0; k<ids.size(); ++k) {
        const U t = ids[k];
        if (t >= tiles || (k && t <= ids[k-1])) throw std::invalid_argument("bad override order");
        const U x = t%cols*64, y = t/cols*4;
        const U width = std::min(64u,w-x), rows = std::min(4u,h-y);
        for (U j=0; j<rows; ++j)
            std::memcpy(out.data()+(y+j)*w+x,strip.data()+(4*k+j)*64,width);
        for (U j=0; j<rows/2; ++j)
            std::memcpy(out.data()+area+(y/2+j)*w+x,strip.data()+(4*ids.size()+2*k+j)*64,width);
    }
}

inline std::vector<uint8_t> stage(U w, U h, PlaneBytes base, std::span<const U> ids, PlaneBytes strip) {
    std::vector<uint8_t> out(base.size());
    if (!base.empty()) std::memcpy(out.data(),base.data(),base.size());
    patch_rows(w,h,out,ids,strip);
    return out;
}

// An RGBA strip consists entirely of interleaved, four-byte pixels.
// Copy alpha as stored; unlike NV12, there is no chroma offset.
inline void patch_rgba(U w,U h,std::vector<uint8_t>& out,std::span<const U> ids,PlaneBytes strip) {
    const B area=B(w)*h;
    if (!area || area>UINT32_MAX/4 || out.size()!=area*4 ||
        ids.size()>area || strip.size()!=ids.size()*1024)
        throw std::invalid_argument("bad RGBA layout");
    const U cols=(w+63)/64, count=cols*((h+3)/4);
    for (size_t k=0;k<ids.size();++k) {
        const U t=ids[k];
        if (t>=count || (k && t<=ids[k-1])) throw std::invalid_argument("bad override order");
        const U x=t%cols*64, y=t/cols*4;
        for (U j=0;j<std::min(4u,h-y);++j)
            std::memcpy(out.data()+4*((y+j)*w+x),strip.data()+(4*k+j)*256,4*std::min(64u,w-x));
    }
}
}
