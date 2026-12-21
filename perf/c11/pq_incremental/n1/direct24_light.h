#pragma once
// Private one-publication baseline: one chronological shutter, not
// three independent eight-step resolves. No pilot or half-light cache.
#include "skip_light.h"

namespace pqprogress {
class DirectLight {
    friend void directLightControls();
    static size_t extent(size_t n){
        pqhold::light_detail::require(n>0&&n<=1920*1080,"bad direct24 extent");
        return n;
    }
    size_t pixels;
    pqskip::StepStream<24> stream;
    std::array<size_t,3> submitted{},changed{},boundary{};
    int last=-1;
public:
    explicit DirectLight(std::array<float,3> bg,size_t n=1920*1080)
        :pixels(extent(n)),stream(bg,pixels){}
    void put(int j,size_t i,const std::array<std::uint16_t,8>& raw){
        pqhold::light_detail::require(j>=0&&j<24&&j>=last,"direct24 clock order");
        const auto before=stream.splitCount();
        stream.submit(i,j,raw);
        last=j;
        ++submitted[j/8];
        if(before!=stream.splitCount()){
            ++changed[j/8];
            boundary[j/8]+=j%8==0;
        }
    }
    void finish(std::span<pqhold::RGB> out){stream.finish(out);}
    size_t bytes()const{return sizeof(*this)-sizeof(stream)+stream.bytes();}
    size_t peakBytes()const{
        // Fixed directory, monotone allocation, same per-allocation
        // allowance as the progressive probe. Caller owns the output.
        return bytes()+64*(1+stream.pageCount())+2*sizeof(pqhold::light_detail::Linear)+sizeof(pqhold::RGB);
    }
    void report()const{
        stream.report();
        pqhold::light_detail::require(changed[0]+changed[1]+changed[2]==stream.splitCount(),
                                      "direct24 split count");
        for(size_t g=0;g<3;++g)
            std::cout<<"direct24Group first="<<8*g<<" submitted="<<submitted[g]
                     <<" implicitLogical="<<8*pixels-submitted[g]
                     <<" packedSplits="<<changed[g]<<" atGroupStart="<<boundary[g]<<'\n';
        std::cout<<"direct24Light resident_B="<<bytes()<<" peakBudget_B="<<peakBytes()
                 <<" output_B="<<pixels*sizeof(pqhold::RGB)<<" linkedHistory_B=0\n";
    }
};

inline void directLightControls(){
    using Stock=std::array<std::uint16_t,8>;
    constexpr size_t n=133;
    const std::array<float,3> bg{.03f,.21f,.59f};
    const Stock a{0x3400,0,0x3800,0x3800},white{0x3c00,0x3c00,0x3c00,0x3c00};
    auto source=[&](size_t i,int j)->Stock{
        if(i==0)return a;
        if(i==1){auto x=a;if(j>=8&&j<16)x[7]=0x3c00;return x;}
        if(i==63)return j>=7&&j<17?white:Stock{};
        if(i==128)return j<8?white:j<16?a:Stock{};
        if(i==132)return j==23?a:Stock{};
        return {};
    };
    DirectLight light(bg,n);
    for(int j=0;j<24;++j)for(size_t i=0;i<n;++i){
        auto r=source(i,j);
        if(r!=(j?source(i,j-1):Stock{})||(i==0&&!(j%8)))light.put(j,i,r);
    }
    std::array<pqhold::RGB,n> result{};
    light.finish(result);
    pqhold::Backdrop backdrop(bg,24);
    pqhold::LightBill bill;
    for(size_t i=0;i<n;++i){
        pqhold::Fold fold;
        for(int j=0;j<24;++j)fold.add(j,source(i,j),backdrop,bill);
        auto v=fold.finish(backdrop,bill);
        for(int c=0;c<3;++c)
            pqhold::light_detail::require(std::bit_cast<std::uint64_t>(v[c])==
                                          std::bit_cast<std::uint64_t>(result[i][c]),
                                          "direct24 colour drift");
    }
    pqhold::light_detail::require(bill.pointOnly==2&&bill.runs==n+light.stream.splitCount()&&
        light.boundary[1]==2&&light.boundary[2]==2&&bill.runs==n+7,"direct24 boundary drift");
    std::cout<<"direct24LightControls pixels="<<n<<" runs="<<bill.runs
             <<" pointOnly=2 heldAcrossGroups=1 late=1 erased=1\n";
}
} // namespace pqprogress
