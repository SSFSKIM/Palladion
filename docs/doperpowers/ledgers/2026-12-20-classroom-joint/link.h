#pragma once
#include "../2026-12-20-classroom-ink/packed.h"
#include <bit>
#include <cstdint>

namespace room::link {
namespace md=motion_detail;
struct Decoded { ink::State screen; md::Line line; double opacity; bool cut; };

class Link {
    using Word=std::array<uint16_t,8>;
    std::vector<Word> screen;
    // Two rank directories: the outer level addresses nonempty 64-record
    // blocks, the inner one addresses only cuts. Keep bases separate so
    // the wire payload does not depend on ABI padding.
    struct Rank {
        std::vector<uint64_t> bits;
        std::vector<uint32_t> base;
        void begin(size_t n){
            check(n<=UINT32_MAX,"rank capacity");
            bits.push_back(0);base.push_back(uint32_t(n));
        }
        void set(size_t r){bits.back()|=uint64_t{1}<<(r%64);}
        size_t lookup(size_t block,size_t r)const{
            auto m=bits[block],bit=uint64_t{1}<<(r%64);
            return m&bit ? base[block]+std::popcount(m&(bit-1)) : SIZE_MAX;
        }
        size_t bytes()const{return bits.size()*8+base.size()*4;}
        size_t capacity()const{return bits.capacity()*8+base.capacity()*4;}
    } groups,blocks;
    using Plane=std::array<float,3>;
    std::vector<Plane> dict;
    std::vector<uint16_t> codes;
    size_t comparisons=0;
    float opacity=0;

    void geometry(size_t r,md::Line l){
        if(r%4096==0)groups.begin(blocks.bits.size());
        double lo=l.b+std::min(0.,l.x)+std::min(0.,l.y);
        double hi=l.b+std::max(0.,l.x)+std::max(0.,l.y);
        if(!(lo<0&&hi>0))return;
        size_t block=r/64;
        if(groups.lookup(r/4096,block)==SIZE_MAX){
            groups.set(block);
            blocks.begin(codes.size());
        }
        blocks.set(r);
        Plane p{float(l.x),float(l.y),float(l.b)};
        check(p[0]==l.x&&p[1]==l.y&&p[2]==l.b,"inexact plane");
        // A tiny linear dictionary for this dyadic probe. Never intern
        // on screen equality: the same record can have different cuts.
        size_t k=0;
        for(;k<dict.size();++k){++comparisons;if(p==dict[k])break;}
        check(k<=UINT16_MAX,"plane capacity");
        if(k==dict.size())dict.push_back(p);
        codes.push_back(uint16_t(k));
    }
    static uint16_t half(float v){return std::bit_cast<uint16_t>(_Float16(v));}
    static double value(uint16_t w){return double(std::bit_cast<_Float16>(w));}
    void emit(md::Line edge,ink::Ink paint,V rgb){
        float p=opacity;
        auto rgba=ink::packedColour({float(rgb.x)*p,float(rgb.y)*p,float(rgb.z)*p,p},
                                    paint.fraction(edge));
        auto mask=paint.mask(edge);
        Word w;
        for(int k=0;k<4;++k){
            w[k]=half(rgba[k]);
            w[k+4]=half((mask>>k)&1?p:0);
        }
        geometry(screen.size(),paint.reverse?md::Line{}-edge:edge);
        screen.push_back(w);
    }
    friend void controls();
public:
    void send(const std::vector<Pixel>& sites,int axis,ink::Ink paint){
        check(screen.empty()&&(axis==0||axis==1)&&
              (paint.opacity==1||paint.opacity==.5),"single fixture exposure");
        opacity=float(paint.opacity);
        screen.reserve(8*sites.size());
        for(int j=0;j<8;++j)for(auto site:sites)
            emit(ink::plane(site,axis,j),paint,ink::pigment);
    }
    Decoded read(size_t i,int j)const{
        auto n=screen.size()/8;
        check(i<n&&j>=0&&j<8,"screen address");
        size_t r=j*n+i;
        const auto& w=screen[r];
        ink::State s{{value(w[0]),value(w[1]),value(w[2])},value(w[3]),{}};
        for(int k=0;k<4;++k)s.b[k]=value(w[k+4]);
        size_t block=groups.lookup(r/4096,r/64);
        if(block!=SIZE_MAX){
            auto address=blocks.lookup(block,r);
            if(address!=SIZE_MAX){
                auto p=dict[codes[address]];
                return {s,{p[0],p[1],p[2]},opacity,true};
            }
        }
        check(s.a==0||s.a==opacity,"missing geometric cut");
        return {s,{0,0,s.a>0?1.:-1.},opacity,false};
    }
    void print()const{
        static_assert(sizeof(Word)==16&&sizeof(Plane)==12);
        size_t index=groups.bytes()+blocks.bytes();
        size_t bytes=sizeof(opacity)+index+codes.size()*2+dict.size()*12;
        size_t held=groups.capacity()+blocks.capacity()+codes.capacity()*2+
                    dict.capacity()*12+screen.capacity()*16+sizeof(*this);
        std::cout<<"link records="<<screen.size()<<" packedB="<<screen.size()*16
                 <<" cuts="<<codes.size()<<" probes="<<comparisons<<" planes="<<dict.size()
                 <<" indexB="<<index<<" codesB="<<codes.size()*2<<" planesB="<<dict.size()*12
                 <<" extraB="<<bytes<<" literalWithAddressB="<<4+codes.size()*16
                 <<" retainedB="<<held<<'\n';
    }
};

inline void controls(){
    // Two different orientations, AND both caps at the quantized
    // endpoints, in the same packet. Decoding has no axis or trajectory.
    Link test;
    test.opacity=1;
    for(auto l:{md::Line{-2,-1,1.5},md::Line{-1,-2,1.5},md::Line{-2,-1,1./32},
                md::Line{-2,-1,3-1./32}})
        test.emit(l,{},V{});
    for(int i=0;i<4;++i)test.emit({-2,-1,0},{},V{});
    auto a=test.read(0,0),b=test.read(0,1),c=test.read(0,2),d=test.read(0,3);
    check(a.screen==b.screen&&a.screen.b==std::array<double,4>{1,0,1,0}&&
          c.screen.a==0&&d.screen.a==1,"control records");
    auto open=[](Decoded x){
        md::Ring dark,lit,inked,clear;
        md::divide(md::square()[0].polygon,x.line,inked,clear);
        if(clear.empty())return std::pair{0.,0.};
        md::divide(clear,{1,-1,0},lit,dark);
        return std::pair{md::area(clear),md::area(lit)};
    };
    namespace t=ink::transfer_detail;
    auto code=[&](double x){
        return md::rounded(t::codes(t::over(a.screen,V{x,x,x}))).x;
    };
    auto visible=[&](Decoded x){
        auto [area,white]=open(x);
        return area?code(white/area):0.;
    };
    int visiblePoints=0,whitePoints=0;
    for(int k=0;k<4;++k)if(!a.screen.b[k]){
        ++visiblePoints;
        whitePoints+=md::lanes[k].x>md::lanes[k].y;
    }
    double point=code(double(whitePoints)/visiblePoints);
    std::cout<<"linkControl point="<<point<<" first="<<visible(a)<<" second="<<visible(b)
             <<" capInk="<<1-open(c).first<<" capOpen="<<open(d).first<<std::endl;
    check(point==93&&visible(a)==103&&visible(b)==82,"packed collision lost orientation");
    check(c.cut&&d.cut&&1-open(c).first==1./4096&&open(d).first==1./4096&&
          !test.read(0,4).cut,"lost rounded cap or included zero-area contact");
}
} // namespace room::link
