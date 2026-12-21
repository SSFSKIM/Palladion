#pragma once
// Private CPU return-edge trial, after scatter.cpp includes. The driver
// owns the ordered address stream and binds the current edge endpoint.
#include <bit>
#include <iterator>
#include <memory>

namespace room::scatter {

// One logical XOR per submitted ordinal, never a saved pick. Namespace
// is bit zero; no ID bit is reserved. Playback in either direction walks
// forward, so it needs only a byte cursor, current mask and repeat count.
class PickLog {
    using Pick=revision::Pick;
    using Word=std::uint64_t;
    using Byte=std::uint8_t;
    // 0..127 inline, 128..191 literal 1..64 bytes behind this opcode,
    // 192..249 repeat previous 1..58 more times, 250 + LE16 longer,
    // 251..255 followed by 1..5 little-endian mask bytes.
    using Directory=std::array<std::uint32_t,64>;
    std::unique_ptr<Directory> writer;
    std::vector<Byte> tape;
    enum class Mode {writing,sealed,reading};
    Mode mode=Mode::writing;
    Word current=0;
    size_t count=0,cursor=0,position=0,pending=0;
    size_t unchanged=0,toggles=0,tagOnly=0,refs=0,literals=0,repeats=0;
    size_t high=0,moved=0,probes=0,compareBytes=0,passes=0,reread=0;
    friend void pickLogControls();

    void put(Word x){
        const auto old=tape.capacity();
        tape.push_back(Byte(x));
        if(tape.capacity()!=old){
            moved+=old;
            high=std::max(high,bytes()+old);
        }
    }
    Word load(size_t at,size_t n)const{
        check(n<=5&&at+n<=tape.size(),"pick literal extent");
        Word x=0;
        for(size_t j=0;j<n;++j)x|=Word(tape[at+j])<<(8*j);
        return x;
    }
    void flush(){
        if(!pending)return;
        ++repeats;
        if(pending<=58)put(191+pending);
        else {put(250);put(pending);put(pending>>8);}
        pending=0;
    }
    void encode(Word x){
        if(x<128){put(x);return;}
        // The writer's direct map only nominates a previous literal;
        // compare the actual value. No chains, pointers or reader table.
        if(!writer){
            writer=std::make_unique<Directory>();
            high=std::max(high,bytes());
        }
        ++probes;
        auto& last=(*writer)[(x^(x>>6)^(x>>12)^(x>>18))&63];
        if(last&&tape.size()-(last-1)<=64){
            const size_t at=last-1,n=tape[at]-250;
            compareBytes+=n+1;
            if(load(at+1,n)==x){
                put(127+tape.size()-at);
                ++refs;
                return;
            }
        }
        last=std::uint32_t(tape.size()+1);
        const auto n=(std::bit_width(x)+7)/8;
        put(250+n);
        for(Word k=x;k;k>>=8)put(k);
        ++literals;
    }
    void advance(){
        if(pending){--pending;return;}
        const size_t at=position;
        const auto op=tape.at(position++);
        if(op<128)current=op;
        else if(op<192){
            const size_t distance=op-127;
            check(distance<=at,"pick back reference");
            const size_t n=tape[at-distance]-250;
            check(n>0&&n<distance,"pick reference must name a complete literal");
            current=load(at-distance+1,n);
            reread+=1+n;
        }else if(op<=250){
            check(cursor!=0,"pick repeat without donor");
            pending=op-191;
            if(op==250){pending=load(position,2);position+=2;}
            check(pending&&pending<=count-cursor,"pick repeat overrun");
            --pending;
        }else{
            current=load(position,op-250);
            position+=op-250;
        }
    }

public:
    void append(Pick before,Pick after){
        check(mode==Mode::writing&&count<32400,"pick log append");
        const Word x=(Word(before.id^after.id)<<1)|Word(before.screen!=after.screen);
        unchanged+=x==0;toggles+=x&1;tagOnly+=x==1;
        if(count&&x==current)++pending;
        else {flush();encode(x);current=x;}
        ++count;
    }
    void seal(){
        check(mode==Mode::writing,"pick log seal");
        flush();
        writer.reset();
        if(tape.capacity()!=tape.size()){
            std::vector<Byte> packed(tape);
            high=std::max(high,bytes()+packed.capacity());
            moved+=packed.size();
            tape.swap(packed);
        }
        current=0;
        mode=Mode::sealed;
    }
    void reset(){
        check(mode==Mode::sealed,"pick log rewind");
        mode=Mode::reading;
        position=cursor=pending=0;
        current=0;
    }
    Pick flip(Pick pick){
        check(mode==Mode::reading&&cursor<count,"pick log exhausted");
        advance();
        ++cursor;
        return {pick.id^std::uint32_t(current>>1),pick.screen!=bool(current&1)};
    }
    void finish(){
        check(mode==Mode::reading&&cursor==count&&!pending&&position==tape.size(),
              "incomplete pick pass");
        ++passes;
        current=0;
        mode=Mode::sealed;
    }
    size_t size()const{return count;}
    size_t bytes()const{return sizeof(*this)+tape.capacity()+(writer?sizeof(Directory):0);}
    void print(const char* label)const{
        std::cout<<"returnPick edge="<<label<<" entries="<<count<<" equal="<<unchanged
                 <<" namespaceChanges="<<toggles<<" namespaceOnly="<<tagOnly
                 <<" probes="<<probes<<" compare_B="<<compareBytes<<" wide="<<literals
                 <<" references="<<refs<<" repeats="<<repeats<<" tape_B="<<tape.size()
                 <<" object_B="<<sizeof(*this)<<" held_B="<<bytes()<<" moved_B="<<moved
                 <<" directory_B="<<(probes?sizeof(Directory):0)
                 <<" buildPeak_B="<<std::max(high,bytes())<<" passes="<<passes
                 <<" streamRead_B="<<passes*tape.size()<<" referenceRead_B="<<reread
                 <<" replayHeap_B=0\n";
    }
};

// Submitted order is independent of site order. Exercise both directions,
// including all 33 changing bits and an ID collision across namespaces.
inline void pickLogControls(){
    using Pick=revision::Pick;
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid pick log pass accepted");
    };
    PickLog empty;
    empty.seal();empty.reset();empty.finish();
    PickLog edge;
    constexpr Pick sky{0,false},a{7,false},b{7,true},wide{UINT32_MAX,true};
    constexpr Pick before[]{sky,a,b,wide,sky,sky,sky,sky,sky,sky,sky,sky,sky};
    // 128 repeats after 256; 193 then collides with 128 in the directory.
    constexpr Pick after[]{sky,b,a,sky,{63,true},{64,false},{128,false},{64,false},
                           {96,true},{65536,true},{1u<<24,false},{1u<<31,false},wide};
    static_assert(std::size(before)==std::size(after));
    for(size_t i=0;i<std::size(before);++i)edge.append(before[i],after[i]);
    reject([&]{edge.reset();});
    edge.seal();
    const size_t held=edge.bytes();
    reject([&]{edge.append(sky,sky);});
    reject([&]{edge.flip(sky);});
    edge.reset();
    reject([&]{edge.finish();});
    for(size_t i=0;i<std::size(before);++i)
        check(edge.flip(after[i])==before[i],"pick undo tag or wide ID");
    reject([&]{edge.flip(sky);});
    edge.finish();edge.reset();
    for(size_t i=0;i<std::size(before);++i)
        check(edge.flip(before[i])==after[i],"pick redo tag or wide ID");
    edge.finish();
    check(edge.bytes()==held&&edge.refs>0,"pick literal reuse or growth");

    PickLog runs;
    // Equal entries must advance. Repeat counts on both sides of the
    // short form, a long hold, and a final operation at the extent.
    auto target=[&](int i){return i<59?sky:i<119?wide:i==32399?a:b;};
    for(int i=0;i<32400;++i)runs.append(sky,target(i));
    reject([&]{runs.append(a,b);});
    runs.seal();
    for(bool undo:{true,false}){
        runs.reset();
        for(int i=0;i<32400;++i)
            check(runs.flip(undo?target(i):sky)==(undo?sky:target(i)),"pick repeat extent");
        runs.finish();
    }
    std::cout<<"pickLogControls empty=1 equality=1 sky=1 collision=1 wide=1 ref=1 "
               "extent=32400 undo=1 redo=1 short=1 long=1\n";
}
} // namespace room::scatter
