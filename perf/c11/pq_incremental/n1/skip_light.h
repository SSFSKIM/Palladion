#pragma once
// Private 16-midpoint experiment. The caller proves every omitted
// sample equals the previous packed stock, or transparent at step 0.
#include "holdout_light.h"
#include <memory>
#include <span>
#include <vector>

namespace pqskip {
class Stream {
    friend void lightControls();
    using Stock=pqhold::light_detail::Stock;
    using Linear=pqhold::light_detail::Linear;
    static constexpr size_t width=64;
    static constexpr int steps=16;
    struct Open {
        Stock raw{};
        std::uint8_t start=0,through=0; // through = last submitted index + 1
    };
    // The accumulated-light page exists only after an actual split.
    // A fully empty block needs neither page, even at publication.
    using Head=std::array<Open,width>;
    using Sums=std::array<Linear,width>;
    struct Block {
        std::unique_ptr<Head> head;
        std::unique_ptr<Sums> sums;
    };
    static_assert(sizeof(Open)==18&&sizeof(Linear)==12);
    size_t pixels;
    std::vector<Block> blocks;
    std::array<Linear,steps+1> background{};
    size_t heads=0,sums=0,submitted=0,atZero=0,first=0,prefix=0;
    size_t equal=0,splits=0,pointOnly=0,opaque=0,clear=0,implicit=0,weights=0,finalSums=0;
    bool sealed=false;

    void close(Linear& acc,const Open& lane,int end){
        namespace cpu=pqhold::light_detail::cpu;
        const int m=end-int(lane.start);
        pqhold::light_detail::require(m>0&&m<=steps,"invalid sparse duration");
        weights+=size_t(m);
        const float a=cpu::half(lane.raw[3]);
        pqhold::light_detail::require(a>=0&&a<=1,"invalid sparse opacity");
        opaque+=a==1;clear+=a==0;
        for(unsigned c=0;c<3;++c)
            acc[c]+=(float(m)/float(steps))*cpu::light(lane.raw,c,background[m][c],float(m));
    }

public:
    explicit Stream(std::array<float,3> authoredSRGB,size_t pixelCount=1920*1080)
        :pixels(pixelCount),blocks((pixelCount+width-1)/width){
        pqhold::light_detail::require(pixels>0&&pixels<=1920*1080,"bad sparse extent");
        // Same signed sRGB decode and upload narrowing as composite.cpp.
        // Preserve ordered additions; no regrouping of closed runs.
        for(int c=0;c<3;++c){
            double v=authoredSRGB[c],a=std::abs(v);
            pqhold::light_detail::require(std::isfinite(a),"bad sparse background");
            double l=a<=.04045?a/12.92:std::pow((a+.055)/1.055,2.4);
            background[1][c]=float(_Float16(float(std::copysign(std::min(l,65504.),v))));
            for(int j=2;j<=steps;++j)background[j][c]=background[j-1][c]+background[1][c];
        }
    }

    // Time is per lane. Gaps carry the previous sample. A changed
    // program whose packed result is identical does not start a run.
    void submit(size_t p,int j,const std::array<std::uint16_t,8>& raw){
        pqhold::light_detail::require(!sealed&&p<pixels&&j>=0&&j<steps,"bad sparse event");
        auto& block=blocks[p/width];
        size_t k=p%width;
        if(!block.head){block.head=std::make_unique<Head>();++heads;}
        auto& lane=(*block.head)[k];
        pqhold::light_detail::require(j>=lane.through,"duplicate or unordered sparse event");
        if(!lane.through){++first;prefix+=size_t(j);}
        lane.through=std::uint8_t(j+1);
        ++submitted;
        if(!j){++atZero;lane.raw=raw;return;}
        if(lane.raw==raw){++equal;return;}
        if(!block.sums){block.sums=std::make_unique<Sums>();++sums;}
        ++splits;
        pointOnly+=std::equal(lane.raw.begin(),lane.raw.begin()+4,raw.begin());
        close((*block.sums)[k],lane,j);
        lane.raw=raw;lane.start=std::uint8_t(j);
    }

    void finish(std::span<pqhold::RGB> out){
        pqhold::light_detail::require(!sealed&&out.size()==pixels,"invalid sparse publication");
        // One shared constant for lanes with no submitted record at all.
        Linear zero{};
        for(int c=0;c<3;++c)zero[c]+=background[steps][c]/float(steps);
        const auto blank=pqhold::light_detail::codes(zero);
        for(size_t p=0;p<pixels;p+=width){
            auto& b=blocks[p/width];
            for(size_t k=0;k<std::min(width,pixels-p);++k){
                if(!b.head||!(*b.head)[k].through){
                    ++implicit;++clear;weights+=steps;
                    out[p+k]=blank;
                    continue;
                }
                const auto& lane=(*b.head)[k];
                Linear acc{};
                if(lane.start){acc=(*b.sums)[k];++finalSums;}
                close(acc,lane,steps);
                out[p+k]=pqhold::light_detail::codes(acc);
            }
        }
        sealed=true;
        pqhold::light_detail::require(first+implicit==pixels&&weights==steps*pixels&&
            submitted==atZero+equal+splits&&clear+opaque<=pixels+splits&&pointOnly<=splits,
            "sparse shutter accounting");
    }

    size_t bytes()const{
        return sizeof(*this)+blocks.capacity()*sizeof(Block)+heads*sizeof(Head)+sums*sizeof(Sums);
    }
    void report()const{
        pqhold::light_detail::require(sealed,"unsealed sparse stream");
        // Logical field traffic apart from directory accesses and cold
        // page initialization. Each split reads and writes an accumulator;
        // only a previously split lane needs its sum back at publication.
        const size_t total=steps*pixels;
        const size_t init=blocks.size()*sizeof(Block)+heads*sizeof(Head)+sums*sizeof(Sums);
        const size_t tests=submitted-atZero;
        const size_t transfer=splits+first;
        const size_t scan=heads*width-
            (blocks.back().head&&pixels%width?width-pixels%width:0);
        std::cout<<"skipLight pixels="<<pixels<<" poses="<<total<<" submitted="<<submitted
            <<" implicitLogicalSteps="<<total-submitted<<" initialImplicit="<<pixels-atZero
            <<" blankPrefixSteps="<<prefix+steps*implicit<<" neverSubmitted="<<implicit
            <<" packedTests="<<tests<<" equal="<<equal<<" pointOnlySplits="<<pointOnly
            <<" runs="<<pixels+splits<<" opaque="<<opaque<<" clear="<<clear
            <<" partial="<<pixels+splits-opaque-clear<<" evaluatedRuns="<<transfer
            <<" headPages="<<heads<<" sumPages="<<sums<<" resident_B="<<bytes()
            <<" init_B="<<init<<" input_B="<<submitted*sizeof(Stock)
            <<" packedRead_B="<<(tests+first)*sizeof(Stock)
            <<" packedWrite_B="<<(atZero+splits)*sizeof(Stock)
            <<" splitSumRW_B="<<2*splits*sizeof(Linear)
            <<" finalSumRead_B="<<finalSums*sizeof(Linear)
            <<" slotMetaRW_B="<<2*submitted+2*splits+scan+first
            <<" output_B="<<pixels*sizeof(pqhold::RGB)<<'\n';
    }
};

inline void lightControls(){
    using Stock=pqhold::light_detail::Stock;
    constexpr size_t n=131;
    std::array<float,3> bg{.03f,.5f,.75f};
    Stream s(bg,n);
    Stock a{0x3400,0,0x3800,0x3800},b=a,white{0x3c00,0x3c00,0x3c00,0x3c00};
    b[6]=0x3c00;
    // Leave a whole page empty and cross both sides of a batch gap.
    s.submit(0,0,a);s.submit(0,7,a);s.submit(0,8,b);s.submit(0,11,a);
    s.submit(63,5,white);s.submit(63,14,{});
    s.submit(128,3,{});s.submit(130,15,a);
    bool rejected=false;
    try{s.submit(130,15,b);}catch(const std::runtime_error&){rejected=true;}
    std::array<pqhold::RGB,n> got{};
    s.finish(got);
    pqhold::Backdrop sky(bg,16);
    pqhold::LightBill bill;
    for(size_t p=0;p<n;++p){
        pqhold::Fold dense;
        for(int j=0;j<16;++j){
            Stock pixel{};
            if(p==0)pixel=j>=8&&j<11?b:a;
            if(p==63&&j>=5&&j<14)pixel=white;
            if(p==130&&j==15)pixel=a;
            dense.add(j,pixel,sky,bill);
        }
        auto truth=dense.finish(sky,bill);
        for(int c=0;c<3;++c)
            pqhold::light_detail::require(std::bit_cast<std::uint64_t>(got[p][c])==
                                          std::bit_cast<std::uint64_t>(truth[c]),"skip light drift");
    }
    pqhold::light_detail::require(rejected&&bill.runs==n+5&&bill.pointOnly==2&&
        n+s.splits==bill.runs&&s.pointOnly==bill.pointOnly&&s.heads==2&&s.sums==2&&
        s.implicit==n-4&&s.equal==2,"skip light controls");
    std::cout<<"skipLightControls pixels="<<n<<" blankBlock=1 late=1 erased=1 returning=1"
             <<" duplicateRejected=1 pointOnly="<<bill.pointOnly<<'\n';
}
} // namespace pqskip
