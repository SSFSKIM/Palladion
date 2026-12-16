#pragma once
#include "plan.h"
#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace palladion::sparse {
// Append-only for one original film. A cell equal to the preceding picture
// points straight at that picture's payload; no seek has to walk a chain.
// Fixed payload cap includes the entire directory. Full 64x4 cells only.
class History {
    using Tile = std::array<uint8_t,384>;
    const U width, height, frames;
    B cells{}, capacity{}, used{};
    U count{};
    std::unique_ptr<U[]> index;
    std::unique_ptr<Tile[]> tiles;

    template<class F> void rows(B i,F copy) const {
        const B x=i%(width/64)*64, y=i/(width/64)*4;
        for (B j=0;j<4;++j) copy((y+j)*width+x,j*64);
        for (B j=0;j<2;++j) copy((height+y/2+j)*width+x,(j+4)*64);
    }
public:
    History(U w,U h,U n,B budget) : width(w),height(h),frames(n) {
        if (!w || !h || w%64 || h%4 || !n || B(w)*h>UINT32_MAX || budget>UINT32_MAX)
            throw std::invalid_argument("invalid history layout");
        cells=B(w)*h/256;
        if (budget < n*cells*sizeof(U)) throw std::invalid_argument("directory exceeds budget");
        capacity=(budget-n*cells*sizeof(U))/sizeof(Tile);
        index=std::make_unique_for_overwrite<U[]>(n*cells);
        tiles=std::make_unique_for_overwrite<Tile[]>(capacity);
    }
    B bytes() const { return frames*cells*sizeof(U)+used*sizeof(Tile); }
    U size() const { return count; }
    bool append(std::span<const uint8_t> data) {
        if (data.size()!=cells*384 || count==frames) return false;
        B next=used;
        auto* dst=index.get()+count*cells;
        for (B i=0;i<cells;++i) {
            Tile value;
            rows(i,[&](B frame,B tile){ std::memcpy(value.data()+tile,data.data()+frame,64); });
            if (count) {
                const U old=index[(count-1)*cells+i];
                if (tiles[old]==value) {
                    dst[i]=old;
                    continue;
                }
            }
            if (next==capacity) return false; // neither count nor used advanced
            dst[i]=U(next);
            tiles[next++]=value;
        }
        used=next;
        ++count;
        return true;
    }
    std::vector<uint8_t> get(U pos) const {
        if (pos>=count) throw std::out_of_range("missing old position");
        std::vector<uint8_t> data(cells*384);
        for (B i=0;i<cells;++i) {
            const auto& src=tiles[index[pos*cells+i]];
            rows(i,[&](B frame,B tile){ std::memcpy(data.data()+frame,src.data()+tile,64); });
        }
        return data;
    }
};
}
