#pragma once
// Post-publication checks for the exact progressive CPU trial. No
// pilot support mask or candidate history enters a dense reference.
#include "palladion/ir/hash.h"
#include "skip_check.h"
#include "progress_light.h"
#include "progress_replay.h"
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <vector>

namespace pqprogress {
namespace audit_detail {
namespace t=palladion::render::tier0;
using U=std::uint32_t;
using RGB=pqhold::RGB;
using Image=std::span<const RGB>;
using Labels=std::span<const U>;
using pqskip::check_detail::require;
using pqskip::check_detail::byte;

template<class T>
inline auto digest(std::span<const T> s){
    return palladion::ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()),s.size_bytes()}).hex();
}

// Three entirely dark pilot blocks flash at different phases. The
// middle pair 3,5 is a single extra-stream hold *interrupted* by the
// pilot at 4. In the opposite direction, a pilot-only hit must not
// bleed into the extra stream. A separate block is held throughout.
inline t::StripBuffer instant(int slot){
    t::StripBuffer s;
    s.width=128;s.height=8;s.tiles_x=2;s.tiles_y=2;
    const auto& p=t::standard_pattern();
    s.positions=p.positions;
    for(U k=0;k<4;++k)s.sample_bits|=U(p.bits.at(k))<<(8*k);
    auto& white=s.paints.emplace_back();
    white.flags=t::kPaintOpaque;white.entity=7;
    for(int c=0;c<4;++c){white.color[c]=1;white.fixed[c]=t::kFixedOne;}
    for(U tile=0;tile<4;++tile){
        s.simple.push_back(tile);
        U first=U(s.commands.size()/2);
        auto fill=[&](U x){
            s.commands.push_back(t::command_word(t::kOpFill,x,x,0));
            s.commands.push_back(0);
        };
        if(tile==0&&slot==0)fill(0);
        if(tile==1&&(slot==3||slot==5))fill(9);
        if(tile==2){
            fill(15);
            if(slot==1)fill(32);
        }
        if(tile==3&&slot==23)fill(63);
        s.tiles.insert(s.tiles.end(),{first,U(s.commands.size()/2)-first,0,0});
    }
    return s;
}

constexpr int pixels=128*8;
using Signal=std::array<RGB,pixels>;
using Steps=std::array<t::StripBuffer,24>;
inline void dense(const Steps& input,const Signal& actual,int n){
    t::ThreadPool pool{1};
    t::Overlay layer;
    std::vector<pqhold::Fold> folds(pixels);
    pqhold::Backdrop bg({0,0,0},n);
    pqhold::LightBill bill;
    for(int j=0;j<n;++j){
        t::resolve(input[n==8?3*j+1:j],pool,layer);
        for(int p=0;p<pixels;++p){
            pqhold::light_detail::Stock raw{};
            for(int c=0;c<4;++c){
                raw[c]=std::bit_cast<std::uint16_t>(_Float16(layer.rgba[4*p+c]));
                raw[c+4]=std::bit_cast<std::uint16_t>(_Float16(layer.alpha_at[4*p+c]));
            }
            folds[p].add(j,raw,bg,bill);
        }
    }
    for(int p=0;p<pixels;++p){
        auto truth=folds[p].finish(bg,bill);
        for(int c=0;c<3;++c)
            require(std::bit_cast<std::uint64_t>(actual[p][c])==std::bit_cast<std::uint64_t>(truth[c]),
                    "sparse flash differs from forward stock");
    }
}
} // namespace audit_detail

inline void checkControls(){
    namespace a=audit_detail;
    pqskip::checkControls();
    a::Steps input;
    History history({0,0,0},a::pixels);
    a::Signal pilot{},finalImage{};
    // Explicit, disjoint schedules, separately seeded. The preview is
    // sealed before any complementary program exists.
    constexpr int first[]{1,4,7,10,13,16,19,22};
    constexpr int rest[]{0,2,3,5,6,8,9,11,12,14,15,17,18,20,21,23};
    {
        SmallReplay replay;
        for(int j=0;j<8;++j){
            auto& s=input[first[j]];
            s=a::instant(first[j]);
            replay.step(j?&input[first[j-1]]:nullptr,s,j,
                        [&](std::size_t p,const auto& raw){history.pilot(j,p,raw);});
        }
        history.preview(pilot);
    }
    const auto sealed=pilot;
    {
        SmallReplay replay;
        // Extra ordinals 2 and 3 are identical. Omit 3 so the gap
        // crosses the intervening, different pilot tick at slot 4.
        const a::t::StripBuffer* previous=nullptr;
        for(int k=0;k<16;++k){
            auto& s=input[rest[k]];
            s=a::instant(rest[k]);
            if(k==3)continue;
            replay.step(previous,s,k,
                        [&](std::size_t p,const auto& raw){history.extra(k,p,raw);});
            previous=&s;
        }
        history.finish(pilot,finalImage);
    }
    a::dense(input,pilot,8);
    a::dense(input,finalImage,24);
    a::require(pilot==sealed,"flash repair mutated pilot");
    for(int p:{0,73,1023})
        a::require(a::byte(pilot[p][0])==0&&a::byte(finalImage[p][0])>0,"pilot-invisible flash lost");
    constexpr int pilotOnly=4*128+32;
    a::require(a::byte(finalImage[0][0])==a::byte(finalImage[1023][0])&&
               a::byte(finalImage[73][0])>a::byte(finalImage[0][0])&&
               a::byte(finalImage[pilotOnly][0])==a::byte(finalImage[0][0])&&
               a::byte(pilot[pilotOnly][0])>a::byte(finalImage[pilotOnly][0]),"flash duration drift");
    std::cout<<"progressFlash sites="<<a::pixels<<" first=1 last=1 pilotOnly=1 gap=1"
             <<" invisibleBlocks=3 singleCode="<<a::byte(finalImage[0][0])
             <<" twiceCode="<<a::byte(finalImage[73][0])<<" mismatches=0\n";
}

inline void checkFrame(int frame,int n,audit_detail::Image actual,audit_detail::Image dense,
                       audit_detail::Labels owners,audit_detail::Labels denseOwners){
    namespace a=audit_detail;
    constexpr std::size_t count=1920*1080;
    a::require(n==8||n==24,"unknown progressive shutter");
    auto d=pqskip::check_detail::compare(count,actual,dense,owners,denseOwners);
    // Same raw widened RGB byte order as refineUniform. Hashes let
    // separate runs compare receipts; equality here is not hash-based.
    std::cout<<"progressExact frame="<<frame<<" n="<<n<<" RGB="<<a::digest(dense)
             <<" owners="<<a::digest(denseOwners)<<" hashInput_B="<<dense.size_bytes()+denseOwners.size_bytes()
             <<" channels="<<3*count<<" labels="<<count<<" wrongChannels="<<d.continuous
             <<" wrongBytes="<<d.rounded<<" wrongOwners="<<d.labels<<std::endl;
    if(!d.exact()){
        auto p=d.first;
        std::cerr<<"progressFirstMismatch frame="<<frame<<" n="<<n<<" xy="<<p%1920<<','<<p/1920
                 <<" owner="<<owners[p]<<":"<<denseOwners[p]<<" codeBits=";
        for(int k=0;k<3;++k)
            std::cerr<<std::bit_cast<std::uint64_t>(actual[p][k])<<":"
                     <<std::bit_cast<std::uint64_t>(dense[p][k])<<";";
        std::cerr<<std::endl;
        throw std::runtime_error("progressive publication differs from dense stock");
    }
}
} // namespace pqprogress
