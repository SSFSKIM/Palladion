#pragma once
#ifdef PQ_ARCHIVE
#include "return-light-archive.h"
#else
// One reversible stream per ordered edge. Ordinals and the live donor
// are bound by the caller. No palette handle survives a picture write.
#include <array>
#include <bit>
#include <memory>
#include <vector>

namespace room::scatter {
class LightLog {
    friend void lightLogControls();
    using Byte=std::uint8_t;
    using Word=std::uint64_t;
    using RGB=std::array<Word,3>;
    static RGB bits(V x){return std::bit_cast<RGB>(x);}
    static RGB diff(RGB x,RGB y){
        return {x[0]^y[0],x[1]^y[1],x[2]^y[2]};
    }
    static V apply(V x,RGB d){return std::bit_cast<V>(diff(bits(x),d));}

    // Rebuild both dictionaries from a zero start on each traversal.
    // Exact input hits on BOTH sides permit XOR of the slot numbers
    // instead of XOR of the full mantissas. Learn only after a triple,
    // in the same order whichever side was known to the reader.
    struct Tables {
        std::array<Word,4096> value{};
        std::array<RGB,64> delta{};
        static size_t slot(Word x){return ((x^(x>>32))*0x9e3779b97f4a7c15ULL)>>52;}
        static size_t line(RGB x){
            return slot(x[0]^std::rotl(x[1],21)^std::rotl(x[2],42))>>6;
        }
        void learn(RGB a,RGB d){
            delta[line(d)]=d;
            for(int k=0;k<3;++k){
                Word x=a[k],y=x^d[k];
                if(x>y)std::swap(x,y);
                value[slot(x)]=x;value[slot(y)]=y;
            }
        }
    };
    // Keep a bounded tail instead of reallocating or copying a whole
    // edge at seal. Dictionary scratch is never resident between passes.
    static constexpr size_t page=1024;
    std::vector<std::unique_ptr<Byte[]>> pages;
    std::unique_ptr<Tables> table;
    size_t payload=0,entries=0,pos=0,seen=0,passes=0;
    size_t same=0,split=0,reused=0,refs=0,lit7=0,lit8=0,peakDir=0;
    enum Phase {Writing,Ready,Reading} phase=Writing;

    void put(Word x,unsigned bytes){
        while(bytes--){
            if(payload%page==0){
                if(pages.size()==pages.capacity())peakDir=pages.capacity()*sizeof(pages[0]);
                pages.push_back(std::make_unique_for_overwrite<Byte[]>(page));
            }
            pages.back()[payload%page]=Byte(x);
            ++payload;x>>=8;
        }
    }
    Word get(unsigned bytes){
        check(bytes<=payload-pos,"short linear edge");
        Word x=0;
        for(unsigned j=0;j<bytes;++j,++pos)
            x|=Word(pages[pos/page][pos%page])<<(8*j);
        return x;
    }

    // High bit: distinct edit delta follows. Next bit: repeat an RGB
    // delta. Otherwise two bits/channel: unchanged, 12-bit reference,
    // 56-bit XOR (usual common exponent prefix), or unrestricted XOR.
    void write(RGB a,RGB d,unsigned tag){
        if(d==RGB{}){put(tag,1);return;}
        auto line=Tables::line(d);
        if(table->delta[line]==d){
            put(tag|64|line,1);++reused;
        }else{
            unsigned shift=0;
            Word packed=0;
            for(int k=0;k<3;++k)if(d[k]){
                Word x=a[k],y=x^d[k];
                auto p=Tables::slot(x),q=Tables::slot(y);
                if(table->value[p]==x&&table->value[q]==y){
                    packed|=Word(p^q)<<shift;
                    shift+=12;tag|=1u<<(2*k);++refs;
                }else if(d[k]>>56){tag|=3u<<(2*k);++lit8;}
                else{tag|=2u<<(2*k);++lit7;}
            }
            put(tag,1);
            put(packed,(shift+7)/8);
            for(int k=0;k<3;++k)if(tag&(2u<<(2*k)))put(d[k],7+((tag>>(2*k))&1u));
        }
        table->learn(a,d);
    }
    RGB read(RGB a,unsigned tag){
        if(!tag)return {};
        RGB d{};
        if(tag&64)d=table->delta[tag&63];
        else{
            const unsigned n=std::popcount(tag&~(tag>>1)&0x15u);
            Word packed=get((12*n+7)/8);
            for(int k=0;k<3;++k){
                unsigned m=(tag>>(2*k))&3;
                if(m==1){
                    auto p=Tables::slot(a[k]);
                    check(table->value[p]==a[k],"linear edge dictionary drift");
                    d[k]=a[k]^table->value[p^(packed&4095)];
                    packed>>=12;
                }else if(m)d[k]=get(m+5);
            }
        }
        table->learn(a,d);
        return d;
    }

public:
    void append(const ink::Value& before,const ink::Value& after){
        check(phase==Writing&&entries<32400,"linear edge not writable");
        if(!table)table=std::make_unique<Tables>();
        const RGB a=bits(before.base),b=bits(before.edit);
        const RGB d=diff(a,bits(after.base)),e=diff(b,bits(after.edit));
        write(a,d,d==e?0:128);
        if(d!=e){write(b,e,0);++split;}
        same+=d==RGB{}&&d==e;
        ++entries;
    }
    void seal(){
        check(phase==Writing,"linear edge already sealed");
        table.reset();phase=Ready;
    }
    void reset(){
        check(phase==Ready,"linear edge not ready");
        if(entries)table=std::make_unique<Tables>();
        pos=seen=0;phase=Reading;
    }
    ink::Value flip(const ink::Value& current){
        check(phase==Reading&&seen<entries,"linear edge overread");
        const unsigned tag=unsigned(get(1));
        const RGB d=read(bits(current.base),tag&127);
        const RGB e=tag&128?read(bits(current.edit),unsigned(get(1))):d;
        ++seen;
        return {apply(current.base,d),apply(current.edit,e)};
    }
    void finish(){
        check(phase==Reading&&seen==entries&&pos==payload,"incomplete linear edge");
        table.reset();++passes;phase=Ready;
    }
    size_t bytes()const{
        return sizeof(*this)+pages.capacity()*sizeof(pages[0])+pages.size()*page+
               (table?sizeof(Tables):0);
    }
    void print(const char* label)const{
        check(phase==Ready,"unsealed linear edge bill");
        std::cout<<"returnLight edge="<<label<<" entries="<<entries<<" unchanged="<<same
            <<" splitDeltas="<<split<<" repeatRGB="<<reused<<" refs12="<<refs
            <<" xor56="<<lit7<<" xor64="<<lit8<<" rawDelta_B="<<entries*sizeof(ink::Value)
            <<" payload_B="<<payload<<" slack_B="<<pages.size()*page-payload
            <<" held_B="<<bytes()<<" dictScratch_B="<<(entries?sizeof(Tables):0)
            <<" buildDirectoryOverlap_B="<<peakDir<<" passes="<<passes
            <<" read_B="<<passes*payload<<'\n';
    }
};

inline void lightLogControls(){
    LightLog empty;
    empty.seal();empty.reset();empty.finish();
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("accepted invalid linear edge operation");
    };
    using Value=ink::Value;
    // Equal XORs do not imply equal material colours. Repeat an XOR
    // against different operands, then pair previously learned channels.
    auto pair=[](int i)->std::pair<Value,Value>{
        V a{.125,.25,.375},b{.5,.625,.75};
        switch(i){
        case 0:return {{a,b},{b,a}};
        case 1:return {{a,a},{b,b}};
        case 2:return {{a,a},{{b.y,b.z,b.x},{b.z,b.x,b.y}}};
        case 3:return {{a,b},{a,b}};
        case 4:return {{a,a},{a,b}};
        case 5:return {{a,b},{a,a}};
        case 6:return {{{-0.,0.,-0.},{}},{{},{0.,-0.,0.}}};
        }
        double u=i/512.,v=std::nextafter(u,1.);
        return {{{u,.5,u},{u,v,.25}},{{v,.125,.875},{v,u,u}}};
    };
    LightLog edge;
    constexpr int n=300;
    for(int i=0;i<n;++i){
        auto [a,b]=pair(i);
        edge.append(a,b);
    }
    edge.seal();
    check(edge.pages.size()>1&&edge.reused&&edge.refs&&edge.split&&edge.lit7&&edge.lit8,
          "linear control missing path");
    const auto retained=edge.bytes();
    reject([&]{edge.append({},{});});
    reject([&]{edge.flip({});});
    for(bool undo:{true,false,true}){
        edge.reset();
        reject([&]{edge.finish();});
        for(int i=0;i<n;++i){
            auto [a,b]=pair(i);
            check(revision::same(edge.flip(undo?b:a),undo?a:b),"linear edge bit drift");
        }
        reject([&]{edge.flip({});});
        edge.finish();
        check(edge.bytes()==retained,"retained linear replay scratch");
    }
    std::cout<<"lightLogControls empty=1 signedZero=1 material=1 nextafter=1 pages=1 passes=3\n";
}
} // namespace room::scatter
#endif
