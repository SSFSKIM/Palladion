#pragma once
// Private, post-seal only. No access to the proof mask, previous
// programs, streaming state or schedule within either renderer.
#include "holdout_light.h"
#include "palladion/render/tier0/resolve.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace pqskip {
namespace check_detail {
namespace t=palladion::render::tier0;
using U=std::uint32_t;
using RGB=pqhold::RGB;
using Raw=std::array<std::uint16_t,8>;
inline void require(bool ok,const char* msg){
    if(!ok)throw std::runtime_error(msg);
}
inline int byte(double code){
    require(code>=0&&code<=255,"skip output not a finite display code");
    // Matches the original picture's float half-unit addition.
    return int(std::floor(float(code)+.5f));
}

struct Differences {
    std::size_t continuous=0,rounded=0,labels=0,first=0;
    bool exact()const{return !(continuous||rounded||labels);}
};
inline Differences compare(std::size_t n,std::span<const RGB> a,std::span<const RGB> b,
                           std::span<const U> openA,std::span<const U> openB){
    require(n&&a.size()==n&&b.size()==n&&openA.size()==n&&openB.size()==n,
            "wrong skip verification extent");
    Differences d;
    for(std::size_t i=0;i<n;++i){
        bool clean=d.exact();
        d.labels+=openA[i]!=openB[i];
        for(int k=0;k<3;++k){
            d.continuous+=std::bit_cast<std::uint64_t>(a[i][k])!=std::bit_cast<std::uint64_t>(b[i][k]);
            d.rounded+=byte(a[i][k])!=byte(b[i][k]);
        }
        if(clean&&!d.exact())d.first=i;
    }
    return d;
}

// Deliberately small, with genuine global tile coordinates and nonzero
// command/data bases. Top-left empty. Top-right tests point-versus-area
// and order; bottom-left tests both words at every standard lane; the
// last eight columns mix opaque and translucent fragment overflow.
inline t::StripBuffer fixture(){
    t::StripBuffer s;
    s.width=128;s.height=8;s.tiles_x=2;s.tiles_y=2;
    const auto& pattern=t::standard_pattern();
    s.positions=pattern.positions;
    for(U k=0;k<4;++k)s.sample_bits|=U(pattern.bits.at(k))<<(8*k);
    auto paint=[&](U id,float r,float g,float b,float alpha){
        t::Paint p{};
        p.entity=id;
        p.flags=alpha==1?t::kPaintOpaque:0;
        p.color[0]=r;p.color[1]=g;p.color[2]=b;p.color[3]=alpha;
        for(int k=0;k<4;++k)p.fixed[k]=t::to_fixed(p.color[k]);
        s.paints.push_back(p);
        return U(s.paints.size()-1);
    };
    auto tile=[&](U complex){
        U index=U(s.tiles.size()/4);
        (complex?s.complex:s.simple).push_back(index);
        s.tiles.insert(s.tiles.end(),{U(s.commands.size()/2),0,U(s.data.size()),complex});
    };
    auto command=[&](U op,U l,U r,U ink){
        auto i=s.tiles.size()-4;
        ++s.tiles[i+1];
        s.commands.push_back(t::command_word(op,l,r,ink));
        s.commands.push_back(op==t::kOpFill?0:U(s.data.size())-s.tiles[i+2]);
    };
    auto bit=[&](U k){
        U b=1u<<(k%32);
        s.data.push_back(k<32?b:0);
        s.data.push_back(k>=32?b:0);
    };
    U red=paint(9,1,0,0,1),blue=paint(UINT32_MAX,0,0,.5f,.5f),erase=paint(0,0,.25f,0,.25f);
    tile(0);
    tile(0);
    command(t::kOpAlpha,0,1,blue);
    s.data={0x0080ff00u,0x8421u,0xff007f01u,0x1e42u};
    command(t::kOpFill,55,63,red);
    command(t::kOpFill,63,63,erase);
    tile(0);
    command(t::kOpMask,30,33,blue);
    for(U x=0;x<4;++x)for(U y=0;y<4;++y)bit(U(pattern.bits.at((x+y)%4)));
    tile(3u<<14);
    for(U k=0;k<8;++k){
        float v=float(k+1)/8;
        U solid=paint(21+k,v,1-v,0,1);
        command(t::kOpMask,56,63,solid);
        for(U x=0;x<8;++x)for(U y=0;y<4;++y)bit((8*x+y+k)%64);
    }
    command(t::kOpMask,56,63,blue);
    for(U x=0;x<8;++x)for(U y=0;y<4;++y)bit((8*x+y+19)%64);
    return s;
}
} // namespace check_detail

inline void checkControls(){
    namespace d=check_detail;
    std::array<d::RGB,3> a{},b{};
    std::array<d::U,3> x{},y{};
    d::require(d::compare(3,a,b,x,y).exact(),"rejected identical empty outputs");
    a[1][1]=-0.;
    a[2][0]=12.5;b[2][0]=std::nextafter(12.5f,0.f);
    a[2][2]=std::nextafter(8.f,0.f);b[2][2]=8;
    x[2]=UINT32_MAX;
    auto delta=d::compare(3,a,b,x,y);
    d::require(delta.continuous==3&&delta.rounded==1&&delta.labels==1&&delta.first==1,
               "missed signed zero, sub-byte, byte or label difference");
    auto rejects=[&](std::size_t n){
        try{(void)d::compare(n,a,b,x,y);}catch(const std::runtime_error&){return true;}
        return false;
    };
    d::require(rejects(2),"accepted wrong count");
    a[0][0]=std::numeric_limits<double>::quiet_NaN();
    d::require(rejects(3),"accepted nonfinite skip output");
    std::cout<<"skipCheckControls bits=1 rounded=1 labels=1 extent=1 finite=1\n";
}

inline void checkFrame(int frame,std::span<const pqhold::RGB> candidate,
                       std::span<const pqhold::RGB> dense,
                       std::span<const std::uint32_t> candidateOpening,
                       std::span<const std::uint32_t> denseOpening){
    constexpr std::size_t n=1920*1080;
    auto d=check_detail::compare(n,candidate,dense,candidateOpening,denseOpening);
    std::cout<<"skipExact frame="<<frame<<" continuousChannels="<<3*n<<" P6Bytes="<<3*n
             <<" openingLabels="<<n<<" wrongBits="<<d.continuous<<" wrongBytes="<<d.rounded
             <<" wrongLabels="<<d.labels<<std::endl;
    if(!d.exact()){
        auto i=d.first;
        std::cerr<<"skipFirst frame="<<frame<<" xy="<<i%1920<<","<<i/1920
                 <<" opening="<<candidateOpening[i]<<":"<<denseOpening[i]<<" codeBits=";
        for(int k=0;k<3;++k)
            std::cerr<<std::bit_cast<std::uint64_t>(candidate[i][k])<<":"
                     <<std::bit_cast<std::uint64_t>(dense[i][k])<<";";
        std::cerr<<std::endl;
        throw std::runtime_error("skip differs from dense");
    }
}

inline void checkResolver(palladion::render::tier0::ThreadPool& pool,auto resolve){
    namespace d=check_detail;
    namespace t=palladion::render::tier0;
    const auto fb=d::fixture();
    t::Overlay ref;
    t::resolve(fb,pool,ref);
    d::require(ref.overflows>0&&ref.rgba[4*64+3]==0&&ref.alpha_at[4*64]==.5f&&
               ref.entity[64]==UINT32_MAX&&ref.entity[127]==0&&ref.entity[126]==9,
               "missing point-only, zero-owner or fragment-overflow witness");
    // Non-raster order intentionally alternates distant commands,
    // repeated local coordinates and the four tile origins.
    for(int i=0;i<1024;++i){
        int p=(i*509)%1024,x=p%128,y=p/128;
        auto [words,id]=resolve(fb,x,y);
        d::Raw raw{};
        for(int k=0;k<4;++k){
            raw[k]=std::bit_cast<std::uint16_t>(_Float16(ref.rgba[4*p+k]));
            raw[4+k]=std::bit_cast<std::uint16_t>(_Float16(ref.alpha_at[4*p+k]));
        }
        if(words!=raw||id!=ref.entity[p]){
            std::cerr<<"skipPixel xy="<<x<<","<<y<<" id="<<id<<":"<<ref.entity[p]<<'\n';
            throw std::runtime_error("partial stock differs from full resolve");
        }
    }
    std::cout<<"skipResolver pixels=1024 words=8192 labels=1024 pointOnly=1 zeroOwner=1"
             <<" stockOverflows="<<ref.overflows<<" mismatches=0\n";
}
} // namespace pqskip
