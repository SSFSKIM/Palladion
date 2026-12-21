#pragma once
// Private progressive CPU study. A chronological stream starts from
// transparency. The separate anchored experiment compares each side
// against a supplied centre. No masks or sample values cross calls.
#include "skip_proof.h"
#include "skip_resolve.h"
#include "skip_check.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>

namespace pqprogress {
namespace replay_detail {
namespace t=palladion::render::tier0;
namespace scalar=pqskip::scalar;
using Raw=scalar::Words;
using U=std::uint32_t;
using Bits=std::uint64_t;
using Rows=std::array<Bits,4>;
using Buffer=t::StripBuffer;
using std::size_t;
inline void check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<int MaxW,int MaxH,int Limit=16,bool Anchored=false> class Pass {
    static_assert(MaxW>0&&MaxW%64==0&&MaxH>0&&MaxH%4==0&&t::kTileRows==4&&t::kTileWords==4);
    const int W,H;
    const size_t cols,tiles,pixels,maskBytes;
    struct Selected {
        Rows masks;
        std::array<U,4> header;
        size_t x;
    };
    using Band=std::array<Selected,MaxW/64>;
    static_assert(size_t(MaxW)*MaxH/256*sizeof(Rows)+t::kMaxPaints+sizeof(Band)<400*1024);
    std::unique_ptr<Rows[]> mask;
    pqskip::RankProof proof;
    scalar::Cost work;
    int last=-1;
    size_t poses=0,rankCapacity=0,nonempty=0,seedScan=0,firstWalk=0,first=0;
    size_t seedBlank=0,emitted=0,laterBlank=0,intoEmpty=0;

    // With no command spanning x, all rows there are the reset value
    // in both simple and complex mode. A covered column still needs a
    // real stock resolve: even area zero can have nonzero point alpha.
    void seed(const Buffer& fb) {
        for (size_t i=0;i<tiles;++i) {
            const size_t begin=fb.tiles[4*i],count=fb.tiles[4*i+1];
            nonempty+=count!=0;
            seedScan+=count;
            Bits active=0;
            for (size_t n=0;n<count;++n) {
                const U w=fb.commands[2*(begin+n)],l=(w>>4)&63u,r=(w>>10)&63u;
                active|=(~Bits{0}<<l)&(~Bits{0}>>(63-r));
            }
            mask[i].fill(active);
        }
    }
    void replay(const Buffer* old,const Buffer& now,int j,auto& submit) {
        check(now.width==W&&now.height==H&&now.paints.size()<=t::kMaxPaints&&
              pqskip::proof_detail::supported(now),"unexpected progressive stock profile");
        pqskip::proof_detail::extent(now,tiles);
        if (old) {
            check(old->paints.size()<=t::kMaxPaints&&pqskip::proof_detail::supported(*old),
                  "wrong progressive predecessor");
            rankCapacity=std::max(rankCapacity,std::min(old->paints.size(),now.paints.size()));
            proof.compare(*old,now,std::span<Rows>(mask.get(),tiles));
        } else seed(now);

        scalar::Program program(now,work);
        // One pass over masks; stage the active headers of four raster
        // rows so the history sink can append in strictly increasing i.
        Band band;
        for (size_t row=0;row<tiles;row+=cols) {
            size_t count=0;
            for (size_t x=0;x<cols;++x) {
                const Rows bits=mask[row+x];
                if (!(bits[0]|bits[1]|bits[2]|bits[3])) continue;
                const U* h=now.tiles.data()+4*(row+x);
                band[count++]={bits,{h[0],h[1],h[2],h[3]},64*x};
                ++work.tiles;
            }
            for (int y=0;y<4;++y) {
                const size_t base=(4*(row/cols)+y)*W;
                for (size_t k=0;k<count;++k) {
                    const auto& block=band[k];
                    Bits bits=block.masks[y];
                    while (bits) {
                        const int x=std::countr_zero(bits);
                        bits&=bits-1;
                        const auto lane=program.read(block.header.data(),x,y);
                        const bool blank=lane.first==Raw{};
                        if (!old&&blank) { ++seedBlank; continue; }
                        // Even a no-command replacement owes an erasure.
                        laterBlank+=blank;
                        intoEmpty+=!block.header[1];
                        submit(base+block.x+x,lane.first);
                        ++emitted;
                    }
                }
            }
        }
        if (!old) { first=work.pixels; firstWalk=work.commands; }
        ++poses;
        last=j;
    }
public:
    // A compact LocalRows program stacks whole 64x4 tiles vertically.
    // Bound the payload by area, not the original framebuffer height.
    Pass(int width=MaxW,int height=MaxH)
        :W(width),H(height),cols(size_t(W)/64),tiles(cols*(size_t(H)/4)),
         pixels(size_t(W)*size_t(H)),maskBytes(tiles*sizeof(Rows)) {
        check(W>0&&W<=MaxW&&W%64==0&&H>0&&H%4==0&&pixels<=size_t(MaxW)*MaxH,
              "replay raster exceeds budget");
        mask=std::make_unique_for_overwrite<Rows[]>(tiles);
    }
    void step(const Buffer* old,const Buffer& now,int j,auto&& submit) requires (!Anchored) {
        check(j>last&&j<Limit&&(j==0)==(poses==0)&&(old!=nullptr)==(poses!=0)&&old!=&now,
              "invalid progressive stream order");
        replay(old,now,j,submit);
    }
    void step(const Buffer& centre,const Buffer& side,int k,auto&& submit) requires Anchored {
        // Even k=0 has a reference. Every omitted lane inherits that
        // centre, so repeat the comparison at every logical ordinal.
        check(k==last+1&&k<Limit,"invalid centre-relative side order");
        replay(&centre,side,k,submit);
    }
    size_t bytes() const { return sizeof(*this)+maskBytes+rankCapacity; }
    void report(int frame,const char* arm) const {
        if constexpr (Anchored) {
            check(poses==Limit&&emitted==work.pixels&&intoEmpty<=laterBlank&&
                  emitted<=poses*pixels&&!seedScan&&!seedBlank,"anchor replay accounting");
            std::cout<<"anchorReplay frame="<<frame<<" arm="<<arm<<" pairs="<<poses
                     <<" inherited="<<poses*pixels-emitted<<" emitted="<<emitted
                     <<" blankWrites="<<laterBlank<<" intoEmpty="<<intoEmpty
                     <<" maskRead_B="<<poses*maskBytes<<" bandEntries="<<work.tiles
                     <<" band_B="<<sizeof(Band)<<" mask_B="<<maskBytes
                     <<" resident_B="<<bytes()<<'\n';
            proof.report();
            work.print(arm,frame);
            return;
        }
        check(poses&&first<=nonempty*256&&seedBlank<=first&&intoEmpty<=laterBlank&&
              emitted+seedBlank==work.pixels&&work.pixels<=poses*pixels,
              "progressive replay accounting");
        std::cout<<"progressReplay frame="<<frame<<" arm="<<arm<<" programs="<<poses
                 <<" lastOrdinal="<<last<<" seedNonemptyTiles="<<nonempty
                 <<" seedSpanTests="<<seedScan<<" seedImplicit="<<pixels-first+seedBlank
                 <<" seedPixels="<<first<<" seedBlank="<<seedBlank<<" seedWalk="<<firstWalk
                 <<" laterDirty="<<work.pixels-first<<" laterBlank="<<laterBlank
                 <<" intoEmpty="<<intoEmpty<<" emitted="<<emitted
                 <<" seedReads_B="<<(2*tiles+seedScan)*sizeof(U)
                 <<" seedMaskWrite_B="<<maskBytes<<" maskRead_B="<<poses*maskBytes
                 <<" bandEntries="<<work.tiles<<" band_B="<<sizeof(Band)
                 <<" mask_B="<<maskBytes<<" resident_B="<<bytes()<<'\n';
        proof.report();
        work.print(arm,frame);
    }
};
} // namespace replay_detail
using Replay=replay_detail::Pass<1920,1080>;
using SmallReplay=replay_detail::Pass<128,8>;

// Post-seal: reconstruct the packed stream, not just its average.
// A point-only erasure may change a run despite identical area/RGB.
// The second stream starts transparent even after a nonempty pilot.
inline void replayControls() {
    namespace d=replay_detail;
    namespace t=palladion::render::tier0;
    pqskip::proofControls();
    const auto a=pqskip::check_detail::fixture();
    auto same=a,point=a,clear=a;
    point.data.at(1)^=1u; // drop only lane zero of ALPHA (64,0)
    clear.tiles.assign(16,0);
    clear.paints.clear(); clear.commands.clear(); clear.data.clear();
    clear.simple={0,1,2,3}; clear.complex.clear();
    t::ThreadPool pool{1};
    t::Overlay stock;
    std::size_t total=0;
    auto run=[&](bool pilot) {
        SmallReplay r;
        std::array<d::Raw,1024> held{};
        const t::StripBuffer* old=nullptr;
        auto step=[&](int j,const t::StripBuffer& fb) {
            std::size_t after=0,calls=0;
            r.step(old,fb,j,[&](std::size_t i,const d::Raw& lane) {
                d::check(i>=after&&i<held.size(),"replay write order");
                d::check(j||lane!=d::Raw{},"explicit blank seed");
                after=i+1;
                held[i]=lane;
                ++calls;
            });
            t::resolve(fb,pool,stock);
            for (std::size_t i=0;i<held.size();++i) {
                for (unsigned k=0;k<4;++k) {
                    auto pack=[](float x){return std::bit_cast<std::uint16_t>(_Float16(x));};
                    d::check(held[i][k]==pack(stock.rgba[4*i+k])&&
                             held[i][4+k]==pack(stock.alpha_at[4*i+k]),
                             "sparse replay did not reconstruct stock");
                }
                ++total;
            }
            old=&fb;
            return calls;
        };
        if (pilot) {
            d::check(step(0,a)&&stock.overflows&&held[64][3]==0&&held[64][4]!=0,"seed witness");
            d::check(!step(2,same),"identical step not held");
            d::check(step(4,point)==1&&held[64]==d::Raw{},"point-only erase");
            d::check(step(7,a)==1,"point-only recovery");
        } else {
            d::check(!step(0,clear),"nonempty implicit seed");
            d::check(step(3,a)&&step(4,clear)&&step(15,point),"transient or erasure lost");
        }
    };
    run(true);
    run(false);
    std::cout<<"progressReplayControls checked="<<total
             <<" ordered=1 held=1 independent=1 pointOnly=1 overflow=1 erase=1 transient=1\n";
}
} // namespace pqprogress
