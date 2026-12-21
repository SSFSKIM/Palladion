#pragma once
// Private two-exposure Classroom edit history. Include after scatter.cpp's headers.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace room::scatter {

// The two contiguous jobs in a frame each visit increasing slots. A
// descent is the only job boundary that matters: without one, their
// concatenation is itself an increasing pass. Never merge across a
// descent or across frames. The driver's uniqueness guard is upstream.
class OrderLog {
    using Byte=std::uint8_t;
    using H=std::uint16_t;
    using Word=std::uint64_t;
    static constexpr unsigned sites=16200,words=(sites+63)/64,none=4;
    static constexpr Word all=~Word(0);
    static_assert(words<=255&&4*words*9<=UINT16_MAX);
    struct Builder {
        std::array<std::array<Word,words>,4> mask{};
        H last=0;
    };
    struct Pass {
        H begin=0,end=0;
        Byte frame=0,base=none;
    };
    std::array<Pass,4> pass{};
    std::unique_ptr<Builder> build;
    std::unique_ptr<Byte[]> data;
    H count=0,length=0;
    Byte passes=0;
    bool sealed=false,reading=false;

    // Size each option without a second buffer. A frame-one bitmap
    // may borrow a frame-zero pass by XOR. Bases are always direct:
    // rewind needs at most two byte cursors, not a decoded bitmap.
    H pack(unsigned id,unsigned base,Byte* out)const{
        auto mask=[&](unsigned i){
            Word x=build->mask[id][i];
            return base==none?x:x^build->mask[base][i];
        };
        H n=0;
        auto put=[&](unsigned b){if(out)out[n]=Byte(b);++n;};
        for(unsigned i=0;i<words;){
            const Word x=mask(i++);
            if(!x||x==all){
                unsigned run=1;
                while(i<words&&mask(i)==x){++run;++i;}
                // 192..223 empty, 224..239 full. The last opcode
                // of either range takes an explicit length (<=254).
                if(!x&&run<=31)put(192+run-1);
                else if(x&&run<=15)put(224+run-1);
                else {put(x?239:223);put(run);}
                continue;
            }
            if(std::has_single_bit(x)){put(std::countr_zero(x));continue;}
            if(std::has_single_bit(-x)){put(64+std::countr_zero(x));continue;}
            if(std::has_single_bit(x+1)){put(128+std::countl_zero(x));continue;}

            // Few isolated slots: positions. Few long runs: positions
            // of toggles, each XORing a suffix. Otherwise copy 8 bytes.
            const Word changes=x^(x<<1);
            const bool toggle=std::popcount(changes)<std::popcount(x);
            Word bits=toggle?changes:x;
            const auto k=std::popcount(bits);
            if(k<8){
                put((toggle?248:240)+k);
                for(;bits;bits&=bits-1)put(std::countr_zero(bits));
            }else{
                put(240);
                if(out)std::memcpy(out+n,&x,sizeof(x));
                n+=sizeof(x);
            }
        }
        return n;
    }

    // Private in-process bytes, generated once by pack(). Offsets,
    // rather than pointers into this object, survive moving the log.
    struct Reader {
        H at=0;
        Byte left=0;
        bool fill=false;
        Word take(const Byte* p){
            if(left){--left;return fill?all:0;}
            const unsigned op=p[at++];
            if(op<64)return Word(1)<<op;
            if(op<128)return all<<(op-64);
            if(op<192)return all>>(op-128);
            if(op<240){
                fill=op>=224;
                left=Byte((op==223||op==239)?p[at++]-1:op-(fill?224:192));
                return fill?all:0;
            }
            Word x=0;
            if(op==240){
                std::memcpy(&x,p+at,sizeof(x));
                at+=sizeof(x);
            }else{
                const Word unit=op>=248?all:1;
                for(unsigned k=op&7;k;--k)x^=unit<<p[at++];
            }
            return x;
        }
        bool ends(H offset)const{return !left&&at==offset;}
    };
    Reader direct,reference;
    Word pending=0;
    H consumed=0;
    Byte job=0,word=0;

    bool refill(){
        for(;job<passes;++job){
            const auto& a=pass[job];
            if(!word){
                direct=Reader{a.begin};
                if(a.base!=none)reference=Reader{pass[a.base].begin};
            }
            while(word<words){
                ++word;
                pending=direct.take(data.get());
                if(a.base!=none)pending^=reference.take(data.get());
                if(pending)return true;
            }
            check(direct.ends(a.end)&&(a.base==none||reference.ends(pass[a.base].end)),
                  "order pass extent");
            word=0;
        }
        return false;
    }
public:
    void append(H address){
        check(!sealed&&address<2*sites&&count<2*sites,"order address");
        if(!build)build=std::make_unique<Builder>();
        const unsigned f=address&1,s=address/2;
        auto& b=*build;
        if(passes)check(f>=pass[passes-1].frame&&address!=b.last,"order frame or repeat");
        if(!passes||f!=pass[passes-1].frame||address<b.last){
            check(passes<4&&(passes<2||pass[passes-2].frame!=f),"third order job");
            pass[passes++].frame=Byte(f);
        }
        b.mask[passes-1][s/64]|=Word(1)<<(s%64);
        b.last=address;
        ++count;
    }
    void seal(){
        check(!sealed,"order sealed twice");
        H bytesNeeded=0;
        for(unsigned i=0;i<passes;++i){
            auto& a=pass[i];
            a.base=none;
            H best=pack(i,none,nullptr);
            for(unsigned j=0;j<i&&pass[j].frame<a.frame;++j){
                const H delta=pack(i,j,nullptr);
                if(delta<best){best=delta;a.base=Byte(j);}
            }
            a.begin=bytesNeeded;
            bytesNeeded+=best;
            a.end=bytesNeeded;
        }
        if(bytesNeeded)data=std::make_unique_for_overwrite<Byte[]>(bytesNeeded);
        for(unsigned i=0;i<passes;++i){
            const auto& a=pass[i];
            check(pack(i,a.base,data.get()+a.begin)==a.end-a.begin,"order sizing");
        }
        length=bytesNeeded;
        build.reset();
        sealed=true;
        reset();
    }
    void reset(){
        check(sealed,"unsealed order");
        reading=true;
        job=word=0;
        consumed=0;
        pending=0;
    }
    H next(){
        check(reading&&consumed<count,"order exhausted");
        check(pending||refill(),"short order");
        const unsigned slot=64u*(word-1)+std::countr_zero(pending);
        pending&=pending-1;
        ++consumed;
        return H(2*slot+pass[job].frame);
    }
    void finish(){
        check(reading&&consumed==count&&!pending&&!refill(),"unfinished order");
        reading=false;
    }
    size_t size()const{return count;}
    size_t bytes()const{return sizeof(*this)+length+(build?sizeof(Builder):0);}
    void print(const char* label)const{
        check(sealed,"order report before seal");
        size_t predicted=0,extra=0;
        for(unsigned i=0;i<passes;++i)if(pass[i].base!=none){
            const auto& a=pass[pass[i].base];
            ++predicted;extra+=a.end-a.begin;
        }
        std::cout<<"returnOrder edge="<<label<<" entries="<<count<<" passes="<<unsigned(passes)
                 <<" predicted="<<predicted<<" raw_B="<<size()*sizeof(H)<<" payload_B="<<length
                 <<" object_B="<<sizeof(*this)<<" total_B="<<bytes()
                 <<" buildScratch_B="<<(count?sizeof(Builder):0)<<" replayScratch_B=0"
                 <<" readPerReplay_B="<<length+extra<<" wordsPerReplay="<<(passes+predicted)*words<<'\n';
    }
};

inline void orderLogControls(){
    using Address=std::uint16_t;
    auto rejects=[](auto action){
        try{action();}catch(const std::runtime_error&){return true;}
        return false;
    };
    auto replay=[&](const std::vector<Address>& writes){
        OrderLog log;
        for(auto address:writes)log.append(address);
        check(log.size()==writes.size()&&rejects([&]{log.reset();}),"order build state");
        log.seal();
        const auto held=log.bytes();
        check(held>=sizeof(log)&&log.size()==writes.size(),"order seal size");
        check(rejects([&]{log.append(0);})&&rejects([&]{log.seal();}),"mutable sealed order");
        for(int pass=0;pass<2;++pass){
            log.reset();
            if(!writes.empty())check(rejects([&]{log.finish();}),"short order accepted");
            for(auto address:writes)check(log.next()==address,"return write order");
            check(rejects([&]{(void)log.next();}),"past order end");
            log.finish();
            check(log.bytes()==held&&rejects([&]{log.finish();}),"order replay state");
        }
        return held;
    };
    replay({});
    replay({32399});
    // A global sort, merging the two jobs for a frame, or reading the
    // second frame in lockstep with the first would all scramble this.
    replay({2,126,128,32398,0,130,32396,1,129,32399,3,127,131});
    replay({0,2,4,100,101,103,105,107}); // no observable descent
    OrderLog bad;
    check(rejects([&]{bad.append(32400);}),"order domain");
    bad.append(1);
    check(rejects([&]{bad.append(2);}),"backwards frame");
    OrderLog third;
    third.append(8);third.append(6);
    check(rejects([&]{third.append(4);}),"third order job accepted");

    // Long and short uniform spans on opposite sides of both length
    // limits, then partial words touching the low or high edge only.
    std::vector<Address> spans;
    for(unsigned s=0;s<16200;++s){
        unsigned w=s/64,b=s%64;
        if(w<15||(46<=w&&w<62)||(w==94&&b>=7)||(w==95&&b<11)||
           (w==96&&b%9==1)||(w==97&&b%8==1))spans.push_back(Address(2*s));
    }
    replay(spans);

    // All addresses exactly once, different job boundaries, long empty
    // and full spans, sparse exceptions, and irregular interleaved bits.
    std::vector<Address> full;
    for(unsigned f=0;f<2;++f)for(int job=0;job<2;++job)for(unsigned s=0;s<16200;++s){
        bool mixed=s<2048?s%2==0:s<8192?s==4097:s<14336?true:
                   (s%19<3||s%23==1);
        if(f&&(s==64||s==16199))mixed=!mixed;
        if(int(mixed)==job)full.push_back(Address(2*s+f));
    }
    check(full.size()==32400&&replay(full)<full.size()/8,"unpacked full order");
    std::cout<<"orderLogControls empty=1 tail=1 overlap=1 fourPass=1 full=32400 rewind=1 exact=1\n";
}
} // namespace room::scatter
