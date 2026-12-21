#pragma once
// Optional scalar transfer sharing for the private 16-midpoint stream.
// Tables have pair lifetime; neither table contains a background key.
#include "holdout_light.h"

namespace pqskip {
class HalfLight {
    template<int> friend class StepStream;
    friend void lightControls();
    using Linear=pqhold::light_detail::Linear;
    using Stock=pqhold::light_detail::Stock;
    using Word=std::uint16_t;
    static constexpr size_t domain=0x3c01; // +0 through +1, finite only
    std::array<float,domain> decoded,terminal;
    size_t dReads=0,cReads=0,dFills=0,cFills=0;
    size_t frames=0,clear=0,eligible=0,rangeMiss=0,over=0;
    size_t unsplit=0,split=0,plainCodes=0,blankUses=0;

    float D(Word h){
        namespace cpu=pqhold::light_detail::cpu;
        ++dReads;
        float& d=decoded[h];
        if(d<0){++dFills;d=cpu::decode(cpu::half(h));}
        return d;
    }
    float C(Word h){
        ++cReads;
        float& c=terminal[h];
        if(c<0){
            ++cFills;
            c=pqhold::light_detail::cpu::encode(std::clamp(D(h),0.f,1.f))*255.f;
        }
        return c;
    }
    Linear prepare(const std::array<Linear,17>& bg){
        ++frames;
        Linear encoded{};
        for(int c=0;c<3;++c){
            // Repeated half-linear terms at m<=16 have <=15 significant
            // bits. Still check actual sums against every division.
            for(int m=1;m<=16;++m)
                pqhold::light_detail::require(bg[m][c]/float(m)==bg[1][c],"nonconstant run backdrop");
            encoded[c]=pqhold::light_detail::cpu::encode(bg[1][c]);
        }
        return encoded;
    }

    // On an unsplit exposure only, share==1 and the accumulator
    // starts at zero. C supplies the widened *continuous* result.
    // All other runs get D or the original scalar expression and
    // are accumulated in their original order with the original share.
    template<bool finalRun>
    auto transfer(const Stock& raw,float alpha,const Linear& bg,const Linear& encoded){
        namespace cpu=pqhold::light_detail::cpu;
        Linear result{};
        for(unsigned k=0;k<3;++k){
            const Word h=raw[k];
            float v=bg[k];
            if(alpha==0)++clear;
            else{
                if(alpha==1||bg[k]==0){
                    ++eligible;
                    if(h<domain){
                        if constexpr(finalRun)result[k]=C(h);
                        else result[k]=D(h);
                        continue;
                    }
                    ++rangeMiss; // includes -0, negative and HDR words
                }else ++over;
                v=cpu::decode(alpha==1?cpu::half(h):cpu::half(h)+(1-alpha)*encoded[k]);
            }
            if constexpr(finalRun){
                pqhold::light_detail::require(std::isfinite(v),"nonfinite direct terminal");
                ++plainCodes;
                result[k]=cpu::encode(std::clamp(v,0.f,1.f))*255.f;
            }else result[k]=v;
        }
        if constexpr(finalRun){
            ++unsplit;
            return pqhold::RGB{result[0],result[1],result[2]};
        }else return result;
    }

public:
    HalfLight(){decoded.fill(-1.f);terminal.fill(-1.f);}
    size_t bytes()const{return sizeof(*this);}
    void report()const{
        // A C miss also issues a D read. Each occupied cell is
        // computed once per pair. A shared blank is encoded per frame.
        const size_t fills=dFills+cFills;
        const size_t finalChannels=plainCodes+3*split;
        pqhold::light_detail::require(dReads+cReads==eligible-rangeMiss+cFills&&
            dFills<=domain&&cFills<=domain&&cReads+plainCodes+3*blankUses==3*unsplit,
            "half light accounting");
        std::cout<<"skipHalf frames="<<frames<<" unsplit="<<unsplit<<" multiRun="<<split
                 <<" eligibleChannels="<<eligible<<" outside="<<rangeMiss
                 <<" clearChannels="<<clear<<" blankUses="<<blankUses<<" partialOverChannels="<<over
                 <<" Dreads="<<dReads<<" Dfills="<<dFills<<" Creads="<<cReads<<" Cfills="<<cFills
                 <<" scalarDecodes="<<dFills+rangeMiss+over
                 <<" scalarEncodes="<<cFills+finalChannels+6*frames
                 <<" directFinalChannels="<<finalChannels<<" resident_B="<<bytes()
                 <<" init_B="<<2*domain*sizeof(float)<<" lookup_B="<<(dReads+cReads)*sizeof(float)
                 <<" fill_B="<<fills*sizeof(float)<<'\n';
    }
};
} // namespace pqskip
