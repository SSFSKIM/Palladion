#pragma once
// Private refinement pass, after full-size Hybrid64 strip construction.
// Use the SHA-guarded stock scalar body from group.cmake. No repacking
// of strips, new coordinate origin, earlier pose or opening lookup.
#include "skip_resolve.h"
#include "skip_check.h" // small post-seal fixture only
#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>

namespace pqrefine {
namespace replay_detail {
namespace t=palladion::render::tier0;
using U=std::uint32_t;
using Words=pqskip::scalar::Words;
using std::size_t;
inline void check(bool ok,const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

template<int W,int H> class Plan {
    static_assert(W>0&&H>0&&W%64==0&&H%4==0&&t::kTileRows==4&&t::kTileWords==4);
    static constexpr U columns=W/64,tiles=columns*(H/4);
    static_assert(tiles<=65536);
    // High half = original wide-tile index. Low half = one bit per
    // requested 4x4. The surrounding 64x4 is a preparation guard only.
    std::vector<U> routes;
    bool bound=false;
    size_t blocks=0,poses=0,emptyTiles=0,emptyPixels=0,wideWalk=0;
    pqskip::scalar::Cost work;
public:
    void bind(std::span<const std::uint8_t> mask) {
        check(!bound&&mask.size()==16*tiles,"wrong refinement mask");
        routes.reserve(tiles);
        for (U tile=0;tile<tiles;++tile) {
            U bits=0;
            for (U j=0;j<16;++j) {
                const U v=mask[16*tile+j];
                check(v<=1,"nonbinary refinement mask");
                bits|=v<<j;
            }
            if (bits) routes.push_back((tile<<16)|bits);
            blocks+=std::popcount(bits);
        }
        bound=true;
    }

    void play(const t::StripBuffer& fb,auto&& submit) {
        check(bound&&fb.width==W&&fb.height==H&&fb.wide_w==64&&
              fb.tiles_x==W/64&&fb.tiles_y==H/4&&fb.tiles.size()==4*tiles&&
              fb.mode==t::Mode::Hybrid64&&!fb.stats.gap_violations,
              "expected full-size refinement program");
        const auto& pat=t::standard_pattern();
        check(fb.positions==pat.positions,"different refinement pattern");
        for (U k=0;k<4;++k)
            check(((fb.sample_bits>>(8*k))&255u)==U(pat.bits[k]),"different refinement tap");
        pqskip::scalar::Program program(fb,work);
        const auto before=work.pixels;
        for (U route:routes) {
            const U tile=route>>16;
            const size_t origin=size_t(tile/columns)*4*W+(tile%columns)*64;
            const auto* src=fb.tiles.data()+4*tile;
            const U h[]{src[0],src[1],src[2],src[3]};
            ++work.tiles;
            wideWalk+=size_t(h[1])*256;
            U bits=route&65535u;
            if (!h[1]) {
                ++emptyTiles;
                emptyPixels+=16*std::popcount(bits);
            }
            while (bits) {
                const int left=4*std::countr_zero(bits);
                bits&=bits-1;
                for (int y=0;y<4;++y) for (int x=left;x<left+4;++x) {
                    // Includes empty tiles: transparent samples are
                    // writes, not permission to extend a prior run.
                    const auto sample=program.read(h,x,y);
                    submit(origin+size_t(y)*W+x,sample.first);
                }
            }
        }
        ++poses;
        check(work.pixels-before==16*blocks,"incomplete selected refinement");
    }

    size_t bytes() const { return sizeof(*this)+routes.capacity()*sizeof(U); }
    void report(int frame) const {
        check(work.tiles==poses*routes.size()&&work.pixels==poses*16*blocks&&
              work.commands<=wideWalk,"refinement bill");
        std::cout<<"refineReplay frame="<<frame<<" programs="<<poses
                 <<" selected4x4="<<blocks<<" wideTiles="<<routes.size()
                 <<" guardPixels="<<256*work.tiles<<" selectedPixels="<<work.pixels
                 <<" emptyTiles="<<emptyTiles<<" emptyPixels="<<emptyPixels
                 <<" guardWalk="<<wideWalk<<" selectedWalk="<<work.commands
                 <<" maskRead_B="<<(bound?16*tiles:0)
                 <<" routeWrite_B="<<routes.size()*sizeof(U)
                 <<" routeRead_B="<<work.tiles*sizeof(U)
                 <<" routeCapacity_B="<<routes.capacity()*sizeof(U)
                 <<" plan_B="<<bytes()<<'\n';
        work.print("refineMissing",frame);
    }
};
} // namespace replay_detail
using Replay=replay_detail::Plan<1920,1080>;

// Post-seal only. Run the actual sparse iterator and scalar program
// against stock row-major planes. Include a point-only change, mask
// words on both sides of a 4x4 boundary, nonzero bases and real merges.
inline void replayControls() {
    namespace d=replay_detail;
    namespace t=palladion::render::tier0;
    auto fb=pqskip::check_detail::fixture();
    t::ThreadPool pool{1};
    t::Overlay ref;
    t::resolve(fb,pool,ref);
    d::check(ref.overflows&&ref.rgba.at(4*64+3)==0&&ref.alpha_at.at(4*64)==.5f,
             "missing replay witnesses");
    using Mask=std::array<std::uint8_t,64>;
    Mask sparse{};
    for (int k:{0,15,16,31,39,40,62,63}) sparse[k]=1;
    d::Plan<128,8> plan;
    plan.bind(sparse);
    std::size_t total=0;
    auto compare=[&](auto& selected,const Mask& blocks) {
        std::array<bool,1024> seen{};
        selected.play(fb,[&](std::size_t i,const d::Words& raw) {
            d::check(i<seen.size()&&!seen[i],"duplicate or invalid selected lane");
            seen[i]=true;
            ++total;
            for (unsigned k=0;k<4;++k) {
                auto pack=[](float v){return std::bit_cast<std::uint16_t>(_Float16(v));};
                d::check(raw[k]==pack(ref.rgba[4*i+k])&&raw[4+k]==pack(ref.alpha_at[4*i+k]),
                         "selected stock value or coordinate mismatch");
            }
        });
        for (std::size_t i=0;i<seen.size();++i)
            d::check(seen[i]==bool(blocks[(i/128/4)*32+(i%128)/4]),"wrong selected footprint");
    };
    compare(plan,sparse);
    Mask full;full.fill(1);
    d::Plan<128,8> all;
    all.bind(full);
    compare(all,full);
    d::Plan<128,8> empty;
    empty.bind(Mask{});
    compare(empty,Mask{});

    // Reuse the plan but not any prior program or colour. Every
    // previously selected address must receive the new zero tuple.
    fb.tiles.assign(16,0); fb.commands.clear(); fb.data.clear(); fb.paints.clear();
    fb.simple={0,1,2,3}; fb.complex.clear();
    t::resolve(fb,pool,ref);
    compare(plan,sparse);
    d::check(total==1280,"incomplete replay audit");
    std::cout<<"refineReplayControls checked="<<total
             <<" sparse=1 full=1 empty=1 erased=1 pointOnly=1 overflow=1\n";
}
} // namespace pqrefine
