#pragma once
// Private full-frame Screen-only study. No camera samples or scene light.
// Keep the scalar transfer used by perf/pq_shot/motion_fold.h and
// shaders/frame/composite_common.slang. Build with -ffp-contract=off.
#include "../../../../cpp/render/regions/tests/no_view_fold.h"
#include <iostream>

namespace pqhold {
using RGB=std::array<double,3>;

namespace light_detail {
namespace cpu=no_view_fold::detail;
using Linear=no_view_fold::RGB;
using Stock=no_view_fold::Raw;

inline void require(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
inline RGB codes(const Linear& rgb){
    RGB out{};
    for(int c=0;c<3;++c){
        require(std::isfinite(rgb[c]),"nonfinite holdout light");
        out[c]=cpu::encode(std::clamp(rgb[c],0.f,1.f))*255.f;
    }
    return out;
}
} // namespace light_detail

class Backdrop {
    friend class Fold;
    int steps;
    std::array<light_detail::Linear,65> sums{};
public:
    // Same upload as cpp/render/regions/src/composite.cpp: snapshot
    // RGB is encoded, NOT the linear colour used inside a shutter.
    Backdrop(std::array<float,3> authored,int n):steps(n){
        light_detail::require(n>=1&&n<=64,"unsupported holdout shutter");
        for(int c=0;c<3;++c){
            const double v=authored[c],a=std::abs(v);
            light_detail::require(std::isfinite(a),"nonfinite authored background");
            const double l=a<=.04045?a/12.92:std::pow((a+.055)/1.055,2.4);
            sums[1][c]=float(_Float16(float(std::copysign(std::min(l,65504.),v))));
            for(int j=2;j<=n;++j)sums[j][c]=sums[j-1][c]+sums[1][c];
        }
    }
    RGB codes()const{
        auto bg=sums[steps];
        for(auto& v:bg)v/=float(steps);
        return light_detail::codes(bg);
    }
};

struct LightBill {
    std::uint64_t pixels=0,steps=0,expected=0,submitted=0,runs=0,singletons=0;
    std::uint64_t clear=0,opaque=0,pointOnly=0,roundingDifferences=0;
    void print(const char* label)const{
        light_detail::require(steps==expected&&steps>=submitted&&submitted>=runs&&runs>=pixels&&
                              pointOnly<=runs-pixels&&opaque+clear<=runs&&singletons<=runs,
                              "holdout light accounting");
        std::cout<<"holdoutLight "<<label<<" pixels="<<pixels<<" steps="<<steps
                 <<" submitted="<<submitted<<" held="<<steps-submitted
                 <<" packedTests="<<submitted-pixels<<" runs="<<runs
                 <<" singleton="<<singletons<<" pointOnlySplits="<<pointOnly
                 <<" clear="<<clear<<" opaque="<<opaque<<" partial="<<runs-clear-opaque
                 <<" finalEncodes="<<pixels<<" floatVsDoubleRoundChannels="<<roundingDifferences
                 <<'\n';
    }
};

class Fold {
    light_detail::Stock open{};
    light_detail::Linear closed{};
    std::uint16_t used=0,length=0;
    void close(const Backdrop& bg,LightBill& bill){
        namespace cpu=light_detail::cpu;
        const float n=float(length),share=n/float(bg.steps),alpha=cpu::half(open[3]);
        light_detail::require(alpha>=0&&alpha<=1,"invalid holdout opacity");
        ++bill.runs;bill.singletons+=length==1;
        bill.clear+=alpha==0;bill.opaque+=alpha==1;
        for(unsigned c=0;c<3;++c)
            closed[c]+=share*cpu::light(open,c,bg.sums[length][c],n);
    }

public:
    // Audit before repeat(). Compare one instantaneous display-linear
    // sample to its predecessor, not point-alpha or an integrated colour.
    bool changesLight(const light_detail::Stock& raw,const Backdrop& bg)const{
        if(!used||std::equal(open.begin(),open.begin()+4,raw.begin()))return false;
        for(unsigned c=0;c<3;++c){
            const float b=bg.sums[1][c];
            if(light_detail::cpu::light(raw,c,b,1)!=light_detail::cpu::light(open,c,b,1))
                return true;
        }
        return false;
    }
    // repeat() consumes a proved identical consecutive interval starting
    // at j. It never closes a run merely because the SDK batch ended.
    void repeat(int j,int nEqual,const light_detail::Stock& raw,const Backdrop& bg,LightBill& bill){
        light_detail::require(j==used&&nEqual>0&&nEqual<=bg.steps-j,"invalid holdout step order");
        if(!used){
            closed={};open=raw;
        }else if(open!=raw){
            bill.pointOnly+=std::equal(open.begin(),open.begin()+4,raw.begin());
            close(bg,bill);length=0;open=raw;
        }
        length=std::uint16_t(length+nEqual);used=std::uint16_t(used+nEqual);
        bill.steps+=std::uint64_t(nEqual);++bill.submitted;
    }
    void add(int j,const light_detail::Stock& raw,const Backdrop& bg,LightBill& bill){
        repeat(j,1,raw,bg,bill);
    }
    RGB finish(const Backdrop& bg,LightBill& bill){
        light_detail::require(used==bg.steps&&length,"incomplete holdout shutter");
        close(bg,bill);
        ++bill.pixels;bill.expected+=used;
        used=length=0;
        RGB out=light_detail::codes(closed);
        for(double code:out)bill.roundingDifferences+=std::floor(float(code)+.5f)!=std::floor(code+.5);
        return out;
    }
};
static_assert(sizeof(Fold)==32);

inline void lightControls(){
    using light_detail::Stock;
    using light_detail::require;
    constexpr std::array<float,3> authored{36.f/255,73.f/255,117.f/255};
    Stock a{0x3400,0,0x3800,0x3800},b=a,white{0x3c00,0x3c00,0x3c00,0x3c00};
    b[6]=0x3c00;
    Fold full,held;
    for(int n:{8,16,64}){
        Backdrop bg(authored,n);
        const auto sky=bg.codes();
        for(int c=0;c<3;++c)require(std::floor(float(sky[c])+.5f)==std::round(authored[c]*255.f),
                                    "holdout background upload");
        LightBill x,y;
        const std::array<Stock,5> values{{{},a,b,a,white}};
        const std::array<int,5> lengths{1,n/2-1,1,n/2-2,1};
        int start=0;
        for(int i=0;i<5;++i){
            for(int k=0;k<lengths[i];++k)full.add(start+k,values[i],bg,x);
            held.repeat(start,lengths[i],values[i],bg,y);
            start+=lengths[i];
        }
        auto v=full.finish(bg,x);
        require(v==held.finish(bg,y)&&x.runs==5&&y.runs==5&&x.pointOnly==2&&y.pointOnly==2&&
                x.clear==1&&x.opaque==1&&y.submitted==5,"holdout packed run or repeat");
        if(n==8){
            // Compare with the original eight-step emit, rebuilding
            // the nonblack uploaded backdrop independently of its table.
            no_view_fold::RGB uploaded{},sum{};
            for(unsigned c=0;c<3;++c)
                uploaded[c]=float(_Float16(float(std::pow((double(authored[c])+.055)/1.055,2.4))));
            for(int i=0;i<5;++i)
                no_view_fold::detail::emit(sum,values[i],float(lengths[i]),uploaded);
            require(v==light_detail::codes(sum),"drift from eight-step nonblack fold");
        }
        // A point-only split, or even a new opaque black surface over
        // black, must not count as variation. A returning flash must.
        Fold probe;
        LightBill proof;
        Backdrop dark({},n);
        Stock ink{0,0,0,0x3c00},point=ink;
        point[7]=0x3c00;
        probe.add(0,{},dark,proof);
        require(!probe.changesLight(ink,dark),"indistinguishable black");
        probe.add(1,ink,dark,proof);
        require(!probe.changesLight(point,dark)&&probe.changesLight(white,dark),"point or flash");
        probe.add(2,white,dark,proof);
        require(probe.changesLight(ink,dark),"missed return");
        probe.repeat(3,n-3,ink,dark,proof);
        (void)probe.finish(dark,proof);
        require(!probe.changesLight(white,dark),"prior frame leak");
        // Half opaque white over time, not half-transparent white in
        // space: decode first, so the result is 188 rather than 128.
        Backdrop black({},n);
        LightBill z;
        full.repeat(0,n/2,{},black,z);
        full.repeat(n/2,n/2,white,black,z);
        auto code=full.finish(black,z);
        require(std::floor(float(code[0])+.5f)==188,"encoded shutter average");
        full.repeat(0,n,a,black,z);
        auto translucent=full.finish(black,z);
        require(std::abs(translucent[0]-63.75)<.001&&std::abs(translucent[2]-127.5)<.001,
                "holdout encoded over");
        full.repeat(0,n,{},bg,z);
        require(full.finish(bg,z)==sky,"stale or collapsed background");
    }
    bool rejected=false;
    try{
        Backdrop bg(authored,64);
        LightBill bill;
        full.repeat(0,63,a,bg,bill);
        (void)full.finish(bg,bill);
    }catch(const std::runtime_error&){rejected=true;}
    require(rejected,"incomplete holdout accepted");
    std::cout<<"holdoutLightControls rates=8,16,64 packedPointSplit=1 variation=1 repeat=1"
             <<" linearAverage=188 shortRejected=1 fold_B="<<sizeof(Fold)
             <<" backdrop_B="<<sizeof(Backdrop)<<'\n';
}
} // namespace pqhold
