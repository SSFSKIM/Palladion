// The scalar pixel body is extracted from the linked stock resolve.cpp
// by group.cmake under its source SHA guard. Only paint lookup is counted.
// No command/data remapping: lx and ly name the original wide tile.
#pragma once
#include "palladion/render/tier0/resolve.h"
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>

namespace pqskip::scalar {
using namespace palladion::render::tier0;
#include "pq-group-state.inc"

using Words=std::array<uint16_t,8>;
struct Cost {
    size_t tiles=0,pixels=0,commands=0,fill=0,mask=0,alpha=0;
    size_t complex=0,overflows=0;
    void charge(uint32_t op,size_t n){
        fill+=op==kOpFill?n:0;mask+=op==kOpMask?n:0;alpha+=op==kOpAlpha?n:0;
    }
    // Logical full command and paint footprints. Not cache traffic.
    // ALPHA reuses its two words for four rows; repeats count here.
    void print(const char* arm,int frame)const{
        std::cout<<"skipPixel arm="<<arm<<" frame="<<frame<<" tiles="<<tiles
            <<" pixels="<<pixels<<" complex="<<complex<<" commands="<<commands
            <<" fill="<<fill<<" mask="<<mask<<" alpha="<<alpha<<" physical_overflows="<<overflows
            <<" header_B="<<16*tiles<<" command_B="<<8*commands
            <<" paint_B="<<sizeof(Paint)*(fill+mask+alpha)<<" data_B="<<8*(mask+alpha)
            <<" packed_B="<<sizeof(Words)*pixels<<" pixel_state_B="<<sizeof(Pixel)<<'\n';
    }
    // Comparator only, after seal. Use actual assembled spans, including
    // any trimming or splitting the builder did before publication.
    void dense(const StripBuffer& fb,uint64_t merges){
        overflows+=merges;
        for(size_t i=0;i<fb.tiles.size();i+=kTileWords){
            const auto* h=fb.tiles.data()+i;
            ++tiles;pixels+=256;commands+=256*size_t(h[1]);
            complex+=16*std::popcount(h[3]&0xffffu);
            for(size_t k=h[0];k<size_t(h[0])+h[1];++k){
                const uint32_t w=fb.commands[2*k];
                charge(w&15u,4*(1+((w>>10)&63)-((w>>4)&63)));
            }
        }
    }
};
inline const Paint& lookup(const StripBuffer& fb,uint32_t rank,uint32_t op,bool,Cost& r){
    r.charge(op,1);
    return fb.paints[rank];
}

struct Program {
    const StripBuffer& fb;
    Cost& r;
    int sb[4];
    Program(const StripBuffer& input,Cost& bill):fb(input),r(bill){
        for(int k=0;k<4;++k)sb[k]=int((fb.sample_bits>>(8*k))&255);
    }
    std::pair<Words,uint32_t> read(const uint32_t* h,int lx,int ly)const{
        const uint32_t first=h[0],count=h[1],dbase=h[2],complex4=h[3];
        Pixel s;
#include "pq-group-pixel.inc"
        ++r.pixels;r.commands+=count;r.complex+=!simple;r.overflows+=s.overflows;
        Words out;
        for(int c=0;c<4;++c){
            out[c]=std::bit_cast<uint16_t>(_Float16(acc[c]));
            out[4+c]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[c]));
        }
        return {out,s.entity};
    }
};
} // namespace pqskip::scalar
