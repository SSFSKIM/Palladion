#pragma once
// Include after parallax-display.h. This key covers only the unpooled
// Light at the same pixel, exact eye tick, World and shading policy.
// Feed the NEW Screen tuple to TimeRuns even on a hit: RGB, alpha and
// tap changes can still split runs. Opening IDs have their own route.
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <utility>

namespace room::refine {
struct Dependencies {
    size_t calls=0,hits=0,whole=0,boundary=0;
    size_t inactive=0,revealed=0,invalid=0,branch=0,length=0,changed=0;
    size_t fanTests=0;

    bool reuse(const pqbeam::Record& old,const pqbeam::Record& now){
        using pqbeam::Type;
        ++calls;
        // Same widening and visibility decision as sweep::read. Never
        // look into an opaque predecessor's unused transmission field.
        const auto visible=[](const auto& r){
            const double a=double(std::bit_cast<_Float16>(r.raw[3]));
            return a>=0&&a<1;
        };
        if(!visible(now)){++inactive;return false;}
        if(!visible(old)){++revealed;return false;}
        // The packet decoder already validated the fans. Zero has no
        // usable visible response, even when both tags agree.
        const auto valid=[](Type t,size_t n){
            return (t==Type::Constant&&!n)||(t==Type::Boundary&&n);
        };
        const auto m=old.edges.size(),n=now.edges.size();
        if(!valid(old.type,m)||!valid(now.type,n)){++invalid;return false;}
        if(old.type!=now.type){++branch;return false;}

        // Geometry takes sweep::read's fixed line; any constant visible
        // transmission shades cut.whole regardless of its magnitude.
        if(now.type==Type::Constant){++whole;++hits;return true;}
        if(m!=n){++length;return false;}
        // The integrator accumulates signed triangles in packet order,
        // including in the wide retry. Compare all five binary64 words.
        using Words=std::array<std::uint64_t,5>;
        static_assert(sizeof(pqbeam::Edge)==sizeof(Words));
        for(size_t i=0;i<n;++i){
            ++fanTests;
            if(std::bit_cast<Words>(old.edges[i])!=std::bit_cast<Words>(now.edges[i])){
                ++changed;
                return false;
            }
        }
        ++boundary;++hits;return true;
    }

    void print(int revision,int f)const{
        check(hits==whole+boundary&&calls==hits+inactive+revealed+invalid+branch+length+changed,
              "light dependency accounting");
        // Logical proof operands only, not vector headers or physical traffic.
        const size_t visiblePairs=calls-inactive-revealed;
        std::cout<<"parallaxDeps revision="<<revision<<" frame="<<200+f
                 <<" calls="<<calls<<" reused="<<hits<<" whole="<<whole<<" boundary="<<boundary
                 <<" inactive="<<inactive<<" revealed="<<revealed<<" invalid="<<invalid
                 <<" branch="<<branch<<" length="<<length<<" changedFan="<<changed
                 <<" fanTests="<<fanTests<<" alpha_B="<<(2*calls-inactive)*sizeof(std::uint16_t)
                 <<" types_B="<<2*visiblePairs*sizeof(pqbeam::Type)
                 <<" counts_B="<<2*visiblePairs*sizeof(size_t)
                 <<" fans_B="<<2*fanTests*sizeof(pqbeam::Edge)
                 <<" counters_B="<<sizeof(*this)<<'\n';
    }
};

// Test both sides of the key boundary: paint/tap changes must not
// invalidate Light, but a silent fan change or missing donor must.
inline void dependencyControls(){
    using pqbeam::Record;
    using pqbeam::Type;
    Dependencies d;
    Record clear,paint;
    paint.raw={0x3400,0x3000,0,0x3800,0,0x3c00,0,0x3c00};
    paint.owner=19;
    check(d.reuse(clear,paint)&&d.reuse(paint,clear),"visible constant relight");
    Record almost=paint;
    almost.raw[3]=0x3bff; // largest binary16 below 1
    check(d.reuse(almost,paint),"visible threshold");
    Record hidden=almost;
    hidden.raw[3]=0x3c00;
    check(!d.reuse(hidden,almost)&&!d.reuse(almost,hidden),"hidden light donor");
    hidden.type=Type::Zero;
    check(!d.reuse(hidden,paint),"zero-to-visible donor");
    hidden.raw[3]=0;
    check(!d.reuse(hidden,hidden),"zero has no visible response");

    Record a=paint;
    a.type=Type::Boundary;
    a.edges={{{1,-0.},{1,1},.75},{{1,1},{0,1},.25}};
    Record b=a;
    b.raw={0,0,0x3000,0x3400,0x3c00,0,0x3c00,0};
    b.owner=0;
    check(d.reuse(a,b)&&d.reuse(b,a),"packed data leaked into light key");
    check(!d.reuse(a,paint)&&!d.reuse(paint,a),"changed integration branch");
    auto miss=[&](auto edit){
        auto changed=b;
        edit(changed);
        check(!d.reuse(a,changed)&&!d.reuse(changed,a),"inexact boundary reuse");
    };
    miss([](auto& r){r.raw[3]=0x3c00;});
    miss([](auto& r){r.edges.pop_back();});
    miss([](auto& r){std::swap(r.edges[0],r.edges[1]);});
    miss([](auto& r){r.edges[0].a.y=0.;}); // only the sign of zero
    miss([](auto& r){r.edges[1].weight=-.25;});
    miss([](auto& r){r.edges[1].weight=std::nextafter(.25,1.);});
    miss([](auto& r){r.edges[1].b.y=std::nextafter(1.,0.);});
    miss([](auto& r){r.edges.clear();});
    miss([](auto& r){r.type=Type::Constant;});
    check(d.hits==5&&d.whole==3&&d.boundary==2,"dependency hit count");
    std::cout<<"dependencyControls visible=1 hidden=1 branch=1 paint=1 taps=1 owner=1"
             <<" ordered=1 extent=1 weightSign=1 signedZero=1 ulp=1\n";
}
} // namespace room::refine
