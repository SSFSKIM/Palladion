#pragma once
// Private BOP1 sidecar: real opening selections for 200/201 on
// [918,934) x [344,434), i=90*(x-918)+(y-344). The outer trial
// binds both SDK poses. No display records are needed for playback.
#include "beam_eight.h"
#include <string>

namespace pqbeam {
namespace opening_detail {
using eight::detail::count;
using eight::detail::prefix;
using eight::detail::View;
using Times=std::array<int64_t,2>;
using Labels=std::array<std::array<uint32_t,count>,2>;
constexpr uint32_t magic=0x31504f42; // BOP1
constexpr size_t limit=prefix+2*(10+eight::detail::literal);
constexpr std::array<uint32_t,6> domain{2,1,918,344,16,90};

struct Packet : eight::detail::LabelWriter {
    Packet(const Times& times,const Labels& input){
        w.put(magic,4);w.put(200,4);
        for(auto v:domain)w.put(v,2);
        demand(w.out.size()==prefix);
        for(int f=0;f<2;++f)appendLabels(f,times[f],input[0]);
        demand(w.out.size()==prefix+labelBytes&&w.out.size()<=limit);
    }
};
} // namespace opening_detail

class OpeningStream {
    opening_detail::Times ticks{};
    opening_detail::Labels labels;
    friend void openingStreamControls();
    OpeningStream(opening_detail::View data,bool log){
        using namespace opening_detail;
        demand(data.size()<=limit);
        tape::Reader r{data,{}};
        demand(r.get(4)==magic&&r.get(4)==200);
        for(auto v:domain)demand(r.get(2)==v);
        for(int f=0;f<2;++f)ticks[f]=eight::detail::readLabels(r,f,labels[f]);
        demand(r.data.empty());
        if(log)std::cout<<"openingDecode labels="<<2*count<<" packet_B="<<data.size()
                        <<" decoded_B="<<bytes()<<" first="<<ticks[0]<<" last="<<ticks[1]<<'\n';
    }
    static auto load(const char* file){
        demand(file&&*file&&std::filesystem::file_size(file)<=opening_detail::limit);
        return repairPacket(file);
    }
public:
    explicit OpeningStream(const char* file):OpeningStream(load(file),true){}
    explicit OpeningStream(const std::string& file):OpeningStream(file.c_str()){}
    int64_t opening(int f)const{
        demand(f==0||f==1);
        return ticks[f];
    }
    uint32_t label(size_t i,int f)const{
        demand((f==0||f==1)&&i<opening_detail::count);
        return labels[f][i];
    }
    size_t bytes()const{return sizeof(*this);}
};

// Publish before centres. The writer verifies the in-memory blocks
// separately; re-open and compare against the original two input slabs
// as well, to catch a wrong frame or an incomplete file handoff.
inline size_t writeOpening(const char* file,const opening_detail::Times& ticks,
                           const opening_detail::Labels& labels){
    using namespace opening_detail;
    demand(file&&*file&&!std::filesystem::exists(file));
    const Packet packet(ticks,labels);
    const auto& data=packet.w.out;
    auto* out=std::fopen(file,"wbx");
    if(!out)throw std::runtime_error("opening requires a new file");
    const auto n=std::fwrite(data.data(),1,data.size(),out);
    const auto closed=std::fclose(out);
    demand(!closed&&n==data.size()&&std::filesystem::file_size(file)==n);
    const OpeningStream check(file);
    for(int f=0;f<2;++f){
        demand(check.opening(f)==ticks[f]);
        for(size_t i=0;i<count;++i)demand(check.label(i,f)==labels[f][i]);
    }
    std::cout<<"openingEncode bytes="<<n<<" header_B="<<prefix
             <<" opening_B="<<packet.labelBytes<<" runs="<<packet.runs
             <<" rle="<<packet.rle<<" literal="<<packet.literals
             <<" label_scratch_B="<<packet.labelScratch<<" writer_B="<<sizeof(packet)
             <<" output_peak_B="<<packet.w.cost.allocated<<" growth_B="<<packet.w.cost.moved
             <<" file_audit_B="<<n+check.bytes()<<" verified="<<2*count<<std::endl;
    return n;
}

// The same true opening on both frames can hide aliasing. Put
// different values at the two ends and across a column boundary,
// then destroy the borrowed source before decoding the second slab.
inline void openingStreamControls(){
    using namespace opening_detail;
    auto reject=[](auto run){
        try{run();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid opening stream accepted");
    };
    constexpr Times ticks{2352000000,2363760000};
    Labels labels{};
    labels.front()[89]=labels.front()[90]=UINT32_MAX;
    labels.front().back()=7;
    for(size_t i=0;i<count;++i)labels.back()[i]=UINT32_MAX-uint32_t(i);
    auto wrong=ticks;
    wrong[0]+=735000; // actual 8-mid first centre, not a click time
    reject([&]{Packet bad(wrong,labels);});
    wrong=ticks;
    wrong[1]=wrong[0];
    reject([&]{Packet bad(wrong,labels);});

    Packet packet(ticks,labels);
    labels={};
    const auto& data=packet.w.out;
    demand(packet.rle==1&&packet.literals==1);
    const OpeningStream result(data,false);
    for(int f=0;f<2;++f){
        demand(result.opening(f)==ticks[f]);
        for(size_t i=0;i<count;++i){
            const uint32_t expected=f?UINT32_MAX-uint32_t(i):
                (i==89||i==90)?UINT32_MAX:i==count-1?7:0;
            demand(result.label(i,f)==expected);
        }
    }
    reject([&]{result.opening(-1);});
    reject([&]{result.label(0,2);});
    reject([&]{result.label(count,0);});
    auto bad=data;
    auto malformed=[&]{reject([&]{OpeningStream invalid(bad,false);});};
    bad[0]^=1;malformed();
    bad=data;bad[12]^=1;malformed(); // different panel origin
    bad=data;bad[prefix]^=1;malformed(); // changed opening tick
    bad=data;bad[prefix+10]=0;malformed(); // zero-length run
    bad=data;bad.pop_back();malformed();
    bad=data;bad.push_back(0);malformed();
    std::cout<<"openingStreamControls labels="<<2*count
             <<" midpoint_refused=1 frame=1 xy=1 run=1 literal=1 zero=1 max=1 extent=1\n";
}
} // namespace pqbeam
