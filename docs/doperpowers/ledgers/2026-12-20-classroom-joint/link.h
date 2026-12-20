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
    float opacity=0;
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
        return {s,{0,0,s.a>0?1.:-1.},opacity,false};
    }
    void print()const{std::cout<<"link records="<<screen.size()<<'\n';}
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
