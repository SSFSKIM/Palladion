#pragma once
// Screen-only private CPU probe. The caller authenticates both clocks
// and proves each omitted side equal to its OWN pilot centre.
#include "holdout_light.h"
#include <bit>
#include <memory>
#include <span>

namespace pqprogress {
class AnchorLight {
    friend void anchorLightControls();
    using Stock=std::array<std::uint16_t,8>;
    using Code=pqhold::RGB;
    using Count=std::size_t;
    using Index=std::uint32_t;
    using Bits=std::uint64_t;
    static constexpr Count maxPixels=1920*1080,cap=320ull<<20,width=64,page=4096;
    static void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}

    // Pilot records are appended in increasing (j,p) order. Only
    // actual changes, including resets to zero, occupy literal space.
    using Ranks=std::array<Index,width>;
    struct Block {
        std::array<Bits,8> bits{};
        std::array<Index,8> base{};
        std::array<std::uint8_t,width> changes{};
        int last=-1;
        Bits seen=0;
        std::unique_ptr<Ranks> rank;
    };
    struct Lane {pqhold::Fold fold;int next=0;};
    std::unique_ptr<std::unique_ptr<Block>[]> directory;
    std::array<std::unique_ptr<Stock[]>,(8*maxPixels+page-1)/page> literals{};
    std::array<std::unique_ptr<Lane[]>,(maxPixels+page-1)/page> lanes{};
    Count pixels;
    pqhold::Backdrop coarse,fine;
    pqhold::LightBill previewWork,finalWork;
    enum Stage {Collect,Repair,Done};
    Stage stage=Collect;
    Count payload=0,allocations=0,blocks=0,maps=0,values=0,active=0;
    Count previous=0,inputs=0,zeroTests=0,priorTests=0,pilotChanges=0;
    Count blank=0,previewBytes=0,sideEvents=0,equal=0,overrides=0,erasures=0;
    Count inherited=0,copied=0,copiedVarying=0;
    int lastPilot=-1,lastSide=-1;
    struct Reads {Count queries=0,loads=0;};
    Reads retain,previewRead,sideRead,catchUp;

    // No growth copies. Charge fixed directories, every allocation, a
    // margin per request and one lane of local fold scratch before use.
    template<class T> void charge(Count n=1){
        need(n<=(cap-peakBytes())/sizeof(T)&&peakBytes()+n*sizeof(T)+64<=cap,
             "anchor light budget: no fallback");
        payload+=n*sizeof(T);
        ++allocations;
    }
    Block& block(Count i){
        auto& p=directory[i/width];
        if(!p){
            charge<Block>();
            p=std::make_unique<Block>();
            ++blocks;
        }
        return *p;
    }
    Stock fetch(const Block& b,Count x,int j,Reads& bill)const{
        ++bill.queries;
        unsigned h=b.changes[x]&((1u<<(j+1))-1);
        if(!h)return {};
        int t=int(std::bit_width(h))-1;
        Bits bit=Bits{1}<<x;
        Count pos=b.base[t]+std::popcount(b.bits[t]&(bit-1));
        need((b.bits[t]&bit)&&pos<values,"broken anchor rank");
        ++bill.loads;
        return literals[pos/page][pos%page];
    }
    Lane& lane(Index id){return lanes[(id-1)/page][(id-1)%page];}
    Lane& start(Block& b,Count x){
        if(!b.rank){
            charge<Ranks>();
            b.rank=std::make_unique<Ranks>();
            ++maps;
        }
        auto& id=(*b.rank)[x];
        if(!id){
            if(!(active%page)){
                charge<Lane>(page);
                lanes[active/page]=std::make_unique<Lane[]>(page);
            }
            id=Index(++active);
        }
        return lane(id);
    }
    // Fill the entire gap, not only missing events from the latest
    // triplet. In the 24-step fold a centre change starts at 3*j,
    // overridden by an explicit left side at that very index if present.
    void advance(Lane& s,const Block& b,Count x,int end,bool full){
        int stride=full?3:1;
        while(s.next<end){
            int j=s.next/stride;
            unsigned later=b.changes[x]&~((1u<<(j+1))-1);
            int stop=later?std::min(end,stride*std::countr_zero(later)):end;
            Stock r=fetch(b,x,j,full?catchUp:previewRead);
            int n=stop-s.next;
            s.fold.repeat(s.next,n,r,full?fine:coarse,full?finalWork:previewWork);
            if(full)inherited+=Count(n);
            s.next=stop;
        }
    }

public:
    explicit AnchorLight(std::array<float,3> bg,Count n=maxPixels)
        :pixels(n),coarse(bg,8),fine(bg,24){
        need(n&&n<=maxPixels&&coarse.codes()==fine.codes(),"anchor extent or backdrop");
        Count size=(n+width-1)/width;
        charge<std::unique_ptr<Block>>(size);
        directory=std::make_unique<std::unique_ptr<Block>[]>(size);
    }
    void pilot(int j,Count i,const Stock& raw){
        need(stage==Collect&&j>=0&&j<8&&i<pixels&&
             (j>lastPilot||(j==lastPilot&&i>previous)),"unordered pilot events");
        lastPilot=j;previous=i;++inputs;
        auto& b=block(i);
        Count x=i%width;
        if(b.changes[x])++priorTests;else ++zeroTests;
        if(raw==fetch(b,x,j,retain))return;
        if(!b.bits[j])b.base[j]=Index(values);
        b.bits[j]|=Bits{1}<<x;
        b.changes[x]|=std::uint8_t(1u<<j);
        if(!(values%page)){
            charge<Stock>(page);
            literals[values/page]=std::make_unique_for_overwrite<Stock[]>(page);
        }
        literals[values/page][values%page]=raw;
        ++values;pilotChanges+=j!=0;
    }
    void preview(std::span<Code> out){
        need(stage==Collect&&out.size()==pixels,"anchor preview phase");
        const Code bg=coarse.codes();
        for(Count i=0;i<pixels;++i){
            const auto& b=directory[i/width];
            if(!b||!b->changes[i%width]){out[i]=bg;++blank;continue;}
            Lane s;
            advance(s,*b,i%width,8,false);
            out[i]=s.fold.finish(coarse,previewWork);
        }
        need(previewWork.runs+blank==pixels+pilotChanges&&previewRead.loads==values,
             "incomplete anchor preview");
        previewBytes=bytes();
        stage=Repair;
    }
    void side(int k,Count i,const Stock& raw){
        need(stage==Repair&&k>=0&&k<16&&k>=lastSide&&i<pixels,"anchor side order");
        lastSide=k;
        Block& b=block(i);
        Count x=i%width;
        Bits bit=Bits{1}<<x;
        if(b.last!=k){b.last=k;b.seen=0;}
        need(!(b.seen&bit),"duplicate anchor side");
        b.seen|=bit;++sideEvents;
        if(raw==fetch(b,x,k/2,sideRead)){++equal;return;}
        ++overrides;erasures+=raw==Stock{};
        Lane& s=start(b,x);
        int t=3*(k/2)+2*(k%2);
        advance(s,b,x,t,true);
        s.fold.add(t,raw,fine,finalWork);
        s.next=t+1;
    }
    void finish(std::span<const Code> pilotOut,std::span<Code> out){
        need(stage==Repair&&pilotOut.size()==pixels&&out.size()==pixels,"anchor publication");
        for(Count i=0;i<pixels;++i){
            const auto& b=directory[i/width];
            Count x=i%width;
            Index id=b&&b->rank?(*b->rank)[x]:0;
            if(!id){
                // Every packed run triples in length. Its share remains
                // m/8 and its average of identical binary16 background
                // terms is exact in float for <=24 steps. Even a moving
                // pilot is reusable under this per-pixel proof.
                ++copied;
                copiedVarying+=b&&bool(b->changes[x]&0xfe);
                out[i]=pilotOut[i];
                continue;
            }
            auto& s=lane(id);
            advance(s,*b,x,24,true);
            out[i]=s.fold.finish(fine,finalWork);
        }
        need(zeroTests+priorTests==inputs&&equal+overrides==sideEvents&&copied+active==pixels&&
             finalWork.pixels==active&&inherited+overrides==24*active&&finalWork.steps==24*active,
             "anchor accounting");
        stage=Done;
    }
    Count bytes()const{return sizeof(*this)+payload;}
    Count peakBytes()const{return bytes()+64*allocations+sizeof(Lane)+2*sizeof(Stock)+sizeof(Code);}
    void report()const{
        need(stage==Done,"unpublished anchors");
        previewWork.print("anchor8");
        finalWork.print("anchor24");
        Count loads=retain.loads+previewRead.loads+sideRead.loads+catchUp.loads;
        std::cout<<"anchorPilot pixels="<<pixels<<" submits="<<inputs<<" zeroTests="<<zeroTests
                 <<" priorTests="<<priorTests<<" literals="<<values<<" transitions="<<pilotChanges
                 <<" blank="<<blank<<" retainLoads="<<retain.loads<<" previewLoads="<<previewRead.loads
                 <<" input_B="<<inputs*sizeof(Stock)<<" literalWrite_B="<<values*sizeof(Stock)
                 <<" literalRead_B="<<(retain.loads+previewRead.loads)*sizeof(Stock)
                 <<" pilotState_B="<<previewBytes<<'\n';
        std::cout<<"anchorLight submits="<<sideEvents<<" implicit="<<16*pixels-sideEvents
                 <<" equal="<<equal<<" overrides="<<overrides<<" erased="<<erasures
                 <<" copied="<<copied<<" copiedVarying="<<copiedVarying<<" folded="<<active
                 <<" centreSlots="<<inherited<<" sideLoads="<<sideRead.loads
                 <<" gapReads="<<catchUp.queries<<" gapLoads="<<catchUp.loads
                 <<" sideInput_B="<<sideEvents*sizeof(Stock)<<" allLiteralRead_B="<<loads*sizeof(Stock)
                 <<" allRankRead_B="<<loads*(sizeof(Bits)+sizeof(Index))
                 <<" copiedRead_B="<<copied*sizeof(Code)<<" output_B="<<2*pixels*sizeof(Code)
                 <<" block_B="<<blocks*sizeof(Block)<<" map_B="<<maps*sizeof(Ranks)
                 <<" literalPages_B="<<(values+page-1)/page*page*sizeof(Stock)
                 <<" foldPages_B="<<(active+page-1)/page*page*sizeof(Lane)
                 <<" retained_B="<<bytes()<<" allocationMargin_B="<<64*allocations
                 <<" peakBudget_B="<<peakBytes()<<" cap_B="<<cap<<" fallback=0\n";
    }
};

inline void anchorLightControls(){
    using Raw=std::array<std::uint16_t,8>;
    using RGB=pqhold::RGB;
    using pqhold::light_detail::require;
    constexpr size_t n=581;
    constexpr std::array<float,3> bg{.025f,.357f,.79f};
    const Raw a{0x3400,0,0x3800,0x3800},white{0x3c00,0x3c00,0x3c00,0x3c00};
    auto centre=[&](size_t i,int j)->Raw{
        if(i==0||i==4)return {};
        if(i==1||i==2)return a;
        if(i==3)return j<3?white:j<7?Raw{}:a;
        return {std::uint16_t(0x3400+j),0,0,0x3c00};
    };
    auto sample=[&](size_t i,int t)->Raw{
        Raw r=centre(i,t/3);
        if(i==0&&t==0)return white;        // pilot-invisible flash
        if(i==1&&(t==2||t==23))return {}; // erase, restore, erase
        if(i==2&&t==9)r[7]=0x3c00;         // one point only
        if(i==3&&(t==8||t==18))return a;  // two different centres
        if(i==n-1&&t==23)return white;     // catch up seven prior changes
        return r;
    };
    auto exact=[](RGB x,RGB y){
        for(int c=0;c<3;++c)
            if(std::bit_cast<std::uint64_t>(x[c])!=std::bit_cast<std::uint64_t>(y[c]))return false;
        return true;
    };
    for(bool matched:{true,false}){
        AnchorLight h(bg,n);
        std::array<RGB,n> low{},high{};
        for(int j=0;j<8;++j)for(size_t i=0;i<n;++i){
            auto r=centre(i,j);
            if(r!=(j?centre(i,j-1):Raw{}))h.pilot(j,i,r);
        }
        h.preview(low);
        bool duplicate=false;
        if(!matched){
            int k=0;
            for(int t=0;t<24;++t)if(t%3!=1){
                for(size_t i=n;i-->0;){
                    auto r=sample(i,t);
                    if(r!=centre(i,t/3)||i==5)h.side(k,i,r);
                }
                if(!k){
                    try{h.side(0,0,white);}catch(const std::runtime_error&){duplicate=true;}
                }
                ++k;
            }
        }
        h.finish(low,high);
        pqhold::Backdrop bg8(bg,8),bg24(bg,24);
        pqhold::LightBill bill;
        for(size_t i=0;i<n;++i){
            pqhold::Fold pilot,full;
            for(int t=0;t<24;++t){
                if(t%3==1)pilot.add(t/3,centre(i,t/3),bg8,bill);
                full.add(t,matched?centre(i,t/3):sample(i,t),bg24,bill);
            }
            require(exact(pilot.finish(bg8,bill),low[i])&&exact(full.finish(bg24,bill),high[i]),
                    "anchor inheritance changed light");
        }
        require(h.values>4096&&h.previewRead.loads==h.values,"missing pilot page");
        if(matched)require(h.copied==n&&h.copiedVarying&&h.previewBytes==h.bytes(),"anchor repeat");
        else require(duplicate&&h.active==5&&h.erasures==2&&h.finalWork.pointOnly==2&&
                     h.equal==16&&!exact(low[0],high[0]),"anchor override controls");
        bool refused=false;
        try{h.charge<Raw>(AnchorLight::cap);}catch(const std::runtime_error&){refused=true;}
        require(refused,"missing anchor cap");
    }
    std::cout<<"anchorLightControls pixels="<<n
             <<" matched=1 varyingCopy=1 flash=1 erase=2 pointOnly=2 late=1 duplicateRejected=1 cap=1\n";
}
} // namespace pqprogress
