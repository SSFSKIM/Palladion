#pragma once
// Private 8mid -> 24mid Screen-only study. The producer authenticates
// ticks and the constant backdrop; the policy owns the spatial mask.
#include "holdout_light.h"
#include <bit>
#include <memory>
#include <span>
#include <vector>

namespace pqrefine {
class Pilot {
    friend void lightControls();
    using Packed=std::array<std::uint16_t,8>;
    using Code=pqhold::RGB;
    using Count=std::size_t;
    static constexpr Count page=4096,absent=UINT32_MAX;
    static constexpr int low=8,high=24,extra=16;
    static void need(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}

    enum class Stage {Collect,Preview,Repair,Done};
    Stage stage=Stage::Collect;
    Count width,pixels;
    pqhold::Backdrop coarse,fine;
    pqhold::LightBill previewBill,repairBill;

    // Temporal rank chooses the last change at or before j. Spatial
    // rank addresses its literal within that pose's 64-pixel word.
    // Before the first change the raw tuple is identically zero.
    std::vector<std::uint8_t> history;
    std::vector<std::uint64_t> words;
    std::vector<std::uint32_t> base;
    std::vector<std::unique_ptr<Packed[]>> pages;
    Count written=0,literals=0,allocated=0,transitions=0;
    Count zeroTests=0,priorTests=0;
    bool held=false;
    mutable Count literalReads=0,variedReads=0,externalReads=0;

    // Only active 4x4 blocks acquire ordered 24-step accumulators.
    struct Lane {pqhold::Fold fold;std::uint8_t next=0;};
    std::vector<std::uint32_t> rank;
    std::vector<Lane> lanes;
    Count submitted=0;

    Pilot(std::array<float,3> bg,Count w,Count h)
        :width(w),pixels(w*h),coarse(bg,low),fine(bg,high),
         history(pixels),words(pixels/64*low),base(words.size()),
         pages((pixels*low+page-1)/page){
        need(width%64==0&&h%4==0&&pixels&&pixels<=1920*1080,"pilot shape");
    }
    Count word(int j,Count i)const{return Count(j)*(pixels/64)+i/64;}
    Packed fetch(int j,Count i)const{
        unsigned events=unsigned(history[i])&((1u<<(j+1))-1);
        if(!events)return {};
        int last=int(std::bit_width(events))-1;
        Count block=word(last,i);
        auto bit=std::uint64_t{1}<<(i%64);
        Count pos=base[block]+std::popcount(words[block]&(bit-1));
        need((words[block]&bit)&&pos<literals,"invalid pilot rank");
        ++literalReads;
        return pages[pos/page][pos%page];
    }
    Count location(Count i)const{
        Count x=i%width,y=i/width,b=rank[(y/4)*(width/4)+x/4];
        return b==absent?absent:b+(y%4)*4+x%4;
    }
    template<class T>static Count storage(const std::vector<T>& v){
        return v.capacity()*sizeof(T);
    }

    void retain(int j,Count i,const Packed& r){
        ++written;
        Count b=word(j,i);
        if(!(i%64))base[b]=std::uint32_t(literals);
        if(j)++priorTests;
        else ++zeroTests;
        if(r==(j?fetch(j-1,i):Packed{}))return;
        if(!(literals%page)){
            pages[literals/page]=std::make_unique_for_overwrite<Packed[]>(page);
            ++allocated;
        }
        pages[literals/page][literals%page]=r;
        ++literals;transitions+=j!=0;
        words[b]|=std::uint64_t{1}<<(i%64);
        history[i]|=std::uint8_t(1u<<j);
    }

public:
    explicit Pilot(std::array<float,3> bg):Pilot(bg,1920,1080){}
    void put(int j,Count i,const Packed& r){
        need(stage==Stage::Collect&&!held&&j>=0&&j<low&&i<pixels&&written==Count(j)*pixels+i,
             "pilot requires complete ordered slabs");
        retain(j,i,r);
    }
    // Only the caller can certify an SDK-collapsed exposure. One slab
    // suffices: the absence of later change bits extends it through j=7.
    void putHeld(Count i,const Packed& r){
        need(stage==Stage::Collect&&(held||!written)&&i<pixels&&i==written,
             "held pilot requires one exclusive ordered slab");
        held=true;
        retain(0,i,r);
    }
    void preview(std::span<Code> out){
        need(stage==Stage::Collect&&written==pixels*(held?1:low)&&out.size()==pixels,
             "incomplete pilot");
        need(zeroTests==pixels&&zeroTests+priorTests==written&&(!held||!transitions),
             "pilot retention accounting");
        for(Count i=0;i<pixels;++i){
            pqhold::Fold fold;
            unsigned later=history[i]&0xfeu;
            int j=0;
            while(j<low){
                int end=later?std::countr_zero(later):low;
                fold.repeat(j,end-j,fetch(j,i),coarse,previewBill);
                later&=later-1;
                j=end;
            }
            out[i]=fold.finish(coarse,previewBill);
        }
        need(previewBill.runs==pixels+transitions&&previewBill.steps==pixels*low&&
             previewBill.submitted==previewBill.runs,"pilot run count");
        stage=Stage::Preview;
    }
    Packed raw(int j,Count i)const{
        need(stage!=Stage::Collect&&j>=0&&j<low&&i<pixels,"unavailable pilot record");
        ++externalReads;
        return fetch(j,i);
    }
    bool varied(Count i)const{
        need(stage!=Stage::Collect&&i<pixels,"unavailable pilot history");
        ++variedReads;
        return (history[i]&0xfeu)!=0;
    }
    void begin(std::span<const std::uint8_t> mask){
        need(stage==Stage::Preview&&mask.size()==pixels/16,"pilot mask shape");
        rank.resize(mask.size());
        Count count=0;
        for(Count b=0;b<mask.size();++b){
            need(mask[b]<=1,"nonbinary pilot mask");
            rank[b]=std::uint32_t(mask[b]?count:absent);
            count+=16*mask[b];
        }
        lanes.resize(count);
        need(bytes()<=360ull*1024*1024,"pilot retention budget");
        stage=Stage::Repair;
    }
    // k is the ordinal among the sixteen NEW samples, not the index
    // in the full shutter. Each pair surrounds one retained midpoint.
    void submit(int k,Count i,const Packed& r){
        need(stage==Stage::Repair&&i<pixels&&k>=0&&k<extra&&
             !lanes.empty()&&submitted/lanes.size()==Count(k),"unexpected refinement slab");
        Count pos=location(i);
        need(pos<lanes.size()&&lanes[pos].next==k,"duplicate or outside refinement event");
        auto& lane=lanes[pos];
        int j=k/2;
        if(!(k%2)){
            lane.fold.add(3*j,r,fine,repairBill);
            lane.fold.add(3*j+1,fetch(j,i),fine,repairBill);
        }else lane.fold.add(3*j+2,r,fine,repairBill);
        ++lane.next;++submitted;
    }
    void finish(std::span<const Code> pilotOut,std::span<Code> mixedOut){
        need(stage==Stage::Repair&&pilotOut.size()==pixels&&mixedOut.size()==pixels&&
             submitted==extra*lanes.size(),"incomplete refinement");
        for(Count i=0;i<pixels;++i){
            Count pos=location(i);
            if(pos==absent)mixedOut[i]=pilotOut[i];
            else{
                auto& lane=lanes.at(pos);
                need(lane.next==extra,"short refinement history");
                mixedOut[i]=lane.fold.finish(fine,repairBill);
            }
        }
        need(repairBill.pixels==lanes.size()&&repairBill.steps==high*lanes.size(),"repair accounting");
        stage=Stage::Done;
    }
    Count bytes()const{
        return sizeof(*this)+storage(history)+storage(words)+storage(base)+storage(pages)+
               allocated*page*sizeof(Packed)+storage(rank)+storage(lanes);
    }
    Count peakBytes()const{return bytes();} // retained allocations only grow
    void report()const{
        need(stage==Stage::Done,"unsealed pilot");
        previewBill.print("pilot8");repairBill.print("refined24");
        std::cout<<"refineLight pilot="<<previewBill.steps<<" literals="<<literals
            <<" sdkHeld="<<held<<" admitted="<<written<<" heldSaved="<<previewBill.steps-written
            <<" retainZeroTests="<<zeroTests<<" retainPriorTests="<<priorTests
            <<" heldInputSaved_B="<<(previewBill.steps-written)*sizeof(Packed)
            <<" transitions="<<transitions<<" selected="<<lanes.size()
            <<" inherited="<<pixels-lanes.size()<<" newSamples="<<submitted
            <<" reusedSamples="<<low*lanes.size()<<" variedRead_B="<<variedReads
            <<" rawQueries="<<externalReads<<" rankedLoads="<<literalReads
            <<" literalRead_B="<<literalReads*sizeof(Packed)<<" literalWrite_B="<<literals*sizeof(Packed)
            <<" rankRead_B="<<literalReads*(sizeof(words[0])+sizeof(base[0]))
            <<" pilotIndex_B="<<storage(history)+storage(words)+storage(base)+storage(pages)
            <<" pagePayload_B="<<allocated*page*sizeof(Packed)<<" blockMap_B="<<storage(rank)
            <<" foldCapacity_B="<<storage(lanes)<<" statePeak_B="<<peakBytes()
            <<" inheritedCopy_B="<<(pixels-lanes.size())*sizeof(Code)
            <<" externalOutput_B="<<2*pixels*sizeof(Code)<<'\n';
    }
};

inline void lightControls(){
    using Packed=std::array<std::uint16_t,8>;
    using Code=pqhold::RGB;
    using pqhold::light_detail::require;
    constexpr size_t n=64*12;
    constexpr std::array<float,3> bg{.03f,.28f,.49f};
    const Packed a{0x3400,0,0x3800,0x3800},white{0x3c00,0x3c00,0x3c00,0x3c00};
    auto key=[](size_t i){return (i/64/4)*16+i%64/4;};
    auto source=[&](size_t i,int t)->Packed{
        // First block varies only by point words on the pilot. Last
        // block misses a white flash entirely and must stay at eight.
        if(key(i)==0){
            auto p=a;
            if(i==0&&t==4)p[6]=0x3c00;
            if(i==1&&t==23)return white;
            return p;
        }
        if(key(i)==n/16-1)return t==0?white:Packed{};
        if(i==63)return t<7?a:(t<17?Packed{}:white);
        return ((i+size_t(t))%2)?white:a;
    };
    auto exact=[](Code x,Code y){
        for(int c=0;c<3;++c)
            if(std::bit_cast<std::uint64_t>(x[c])!=std::bit_cast<std::uint64_t>(y[c]))return false;
        return true;
    };
    std::vector<Code> low(n),mixed(n);
    Pilot p(bg,64,12);
    for(int j=0;j<8;++j)for(size_t i=0;i<n;++i)p.put(j,i,source(i,3*j+1));
    p.preview(low);
    std::array<std::uint8_t,n/16> mask{};
    for(size_t i=0;i<n;++i){
        bool changed=false;
        for(int j=0;j<8;++j){
            require(p.raw(j,i)==source(i,3*j+1),"pilot literal or implicit zero");
            changed|=p.raw(j,i)!=p.raw(0,i);
        }
        require(p.varied(i)==changed,"pilot change bitmap");
        mask[key(i)]|=std::uint8_t(changed);
    }
    require(mask.front()&&!mask.back()&&p.allocated>1,"pilot block or page control");
    p.begin(mask);
    int k=0;
    for(int t=0;t<24;++t)if(t%3!=1){
        for(size_t i=n;i-->0;)if(mask[key(i)])p.submit(k,i,source(i,t));
        ++k;
    }
    p.finish(low,mixed);
    pqhold::Backdrop b8(bg,8),b24(bg,24);
    pqhold::LightBill bill;
    size_t missed=0;
    for(size_t i=0;i<n;++i){
        pqhold::Fold x,y;
        for(int t=0;t<24;++t){
            auto s=source(i,t);
            y.add(t,s,b24,bill);
            if(t%3==1)x.add(t/3,s,b8,bill);
        }
        auto coarse=x.finish(b8,bill),fine=y.finish(b24,bill);
        require(exact(low[i],coarse)&&exact(mixed[i],mask[key(i)]?fine:coarse),"refine fold order");
        missed+=!mask[key(i)]&&!exact(coarse,fine);
    }
    require(missed==16&&!exact(low[1],mixed[1]),"refine control did not separate clocks");
    require(p.zeroTests==n&&p.priorTests==7*n,"ordinary retention comparisons");
    Pilot held(bg,64,12);
    for(size_t i=0;i<n;++i)held.putHeld(i,i%2?a:Packed{});
    bool mixedMode=false;
    try{held.put(1,0,a);}catch(const std::runtime_error&){mixedMode=true;}
    held.preview(low);
    for(size_t i=0;i<n;++i){
        require(!held.varied(i),"held variation");
        pqhold::Fold dense;
        for(int j=0;j<8;++j){
            Packed expected=i%2?a:Packed{};
            require(held.raw(j,i)==expected,"held record drift");
            dense.add(j,expected,b8,bill);
        }
        require(exact(low[i],dense.finish(b8,bill)),"held light drift");
    }
    mask.fill(0);
    held.begin(mask);held.finish(low,mixed);
    require(mixedMode&&mixed==low&&!held.submitted&&held.lanes.empty()&&
            held.zeroTests==n&&!held.priorTests&&held.literals==n/2,"held refinement");
    std::cout<<"refineLightControls pointOnly=1 reverseLanes=1 pages="<<p.allocated
             <<" selected="<<p.lanes.size()<<" missedFlash="<<missed<<" empty=1"
             <<" heldOneSlab=1 mixedModeRejected=1\n";
}
} // namespace pqrefine
