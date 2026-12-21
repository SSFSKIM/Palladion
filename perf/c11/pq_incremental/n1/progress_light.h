#pragma once
// Private, single-exposure 8mid -> 24mid. The producer proves the
// nested clocks and the constant backdrop. Each resolver independently
// starts transparent, and must submit every unproved lane, even erasures.
#include "holdout_light.h"
#include <algorithm>
#include <bit>
#include <memory>
#include <span>

namespace pqprogress {
class History {
    friend void lightControls();
    using Stock=std::array<std::uint16_t,8>;
    using Code=pqhold::RGB;
    using Count=std::size_t;
    using Index=std::uint32_t;
    static constexpr Count group=64,page=4096,limit=320ull<<20;
    struct Link {Stock raw;Index previous;};
    struct Head {Index last=0;std::uint16_t changes=0,next=0;};
    static_assert(sizeof(Link)==20&&sizeof(Head)==8);
    using Block=std::array<Head,group>;
    using DirectoryEntry=std::unique_ptr<Block>;
    struct Tape {
        std::unique_ptr<DirectoryEntry[]> index;
        Count blocks=0,submits=0,zeroTests=0,priorTests=0,equal=0,changes=0,erased=0;
        mutable Count probes=0,reads=0;
        int lastStep=-1;
        Head head(Count i)const{
            ++probes;
            if(!index||!index[i/group])return {};
            ++reads;
            return (*index[i/group])[i%group];
        }
    };
    struct Scratch {
        // Only changed entries are written and accessed. No per-frame
        // dense reconstruction or pose-major sorting pass.
        std::array<Stock,24> records;
        Index events=0;
        pqhold::Fold fold;
    };
    enum Phase {Pilot,Extra,Repeated,Done};
    Phase phase=Pilot;
    Count pixels;
    pqhold::Backdrop eight,full;
    pqhold::LightBill previewWork,finalWork;
    Tape pilotTape,extraTape;
    std::array<std::unique_ptr<Link[]>,limit/(page*sizeof(Link))> pages{};
    Count payload=0,allocations=0,allocated=0,links=0,priorLoads=0,aliasTests=0,aliases=0;
    Count previewNodes=0,finalNodes=0,blankPilot=0,copied=0,copiedSeed=0,spans=0,same=0;
    Count pilotBytes=0;
    static void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}

    // Charge every allocation before requesting it. Scratch is one
    // fixed per-pixel workspace; keep additional margin per allocation.
    void charge(Count bytes){
        check(peakBytes()+bytes+64<=limit,"progress light cap: no dense fallback");
        payload+=bytes;
        ++allocations;
    }
    const Link& node(Index i)const{
        check(i&&i<=links,"invalid history link");
        return pages[(i-1)/page][(i-1)%page];
    }
    Index append(const Stock& raw,Index previous){
        if(!(links%page)){
            charge(page*sizeof(Link));
            check(allocated<pages.size(),"progress page directory");
            pages[allocated++]=std::make_unique_for_overwrite<Link[]>(page);
        }
        pages[links/page][links%page]={raw,previous};
        return Index(++links);
    }
    void store(Tape& t,int j,Count i,const Stock& raw){
        check(i<pixels&&j>=0&&j>=t.lastStep,"unordered history event");
        t.lastStep=j;
        if(!t.index){
            Count n=(pixels+group-1)/group;
            charge(n*sizeof(DirectoryEntry));
            t.index=std::make_unique<DirectoryEntry[]>(n);
        }
        auto& block=t.index[i/group];
        if(!block){
            charge(sizeof(Block));
            block=std::make_unique<Block>();
            ++t.blocks;
        }
        Head& h=(*block)[i%group];
        check(j>=h.next,"duplicate history event");
        h.next=std::uint16_t(j+1);++t.submits;
        if(h.last){++t.priorTests;++priorLoads;}
        else ++t.zeroTests;
        if(raw==(h.last?node(h.last).raw:Stock{})){++t.equal;return;}
        ++t.changes;t.erased+=raw==Stock{};
        h.changes|=std::uint16_t(1u<<j);
        // A first nonzero seed can share an immutable one-link chain
        // only after independent replay and exact comparison. The
        // streams do NOT inherit each other's predecessor.
        if(phase==Extra&&j==0){
            Head old=pilotTape.head(i);
            if(old.changes==1){
                ++aliasTests;
                if(raw==node(old.last).raw){h.last=old.last;++aliases;return;}
            }
        }
        h.last=append(raw,h.last);
    }

    // Descending set bits correspond to the newest-first linked list.
    // In final order pilot j maps to 3j+1; extra 2j,2j+1 to 3j,3j+2.
    enum Map {Original,Centre,Sides};
    void unpack(Head h,Map map,Scratch& work){
        while(h.changes){
            int j=int(std::bit_width(h.changes))-1;
            h.changes^=std::uint16_t(1u<<j);
            int k=map==Original?j:map==Centre?3*j+1:3*(j/2)+2*(j%2);
            const auto& v=node(h.last);
            work.records[k]=v.raw;
            work.events|=Index(1)<<k;
            h.last=v.previous;
            if(map==Original)++previewNodes;else ++finalNodes;
        }
        check(!h.last,"unconsumed history link");
    }
    Code render(Head a,Head b,bool dense){
        Scratch s;
        unpack(a,dense?Centre:Original,s);
        if(dense)unpack(b,Sides,s);
        const auto& bg=dense?full:eight;
        auto& bill=dense?finalWork:previewWork;
        const int end=dense?24:8;
        Stock centre{},side{};
        int j=0;
        while(j<end){
            if(s.events&(Index(1)<<j)){
                (!dense||j%3==1?centre:side)=s.records[j];
                s.events&=s.events-1;
            }
            int next=s.events?std::countr_zero(s.events):end;
            check(next>j&&next<=end,"bad history interval");
            if(!dense||centre==side){
                if(dense){++spans;same+=Count(next-j);}
                s.fold.repeat(j,next-j,centre,bg,bill);
                j=next;
            }else{
                // Independent holds can still alternate in merged
                // order. Only adjacent side slots 3k+2,3k+3 can pair.
                ++spans;
                while(j<next){
                    int n=(j%3==2&&j+1<next)?2:1;
                    s.fold.repeat(j,n,j%3==1?centre:side,bg,bill);
                    j+=n;
                }
            }
        }
        return s.fold.finish(bg,bill);
    }

public:
    explicit History(std::array<float,3> bg,Count n=1920*1080)
        :pixels(n),eight(bg,8),full(bg,24){
        check(n&&n<=1920*1080,"invalid progress extent");
        // After binary16 upload, adding <=24 copies and dividing by
        // the count recovers each component exactly in float.
        check(eight.codes()==full.codes(),"progress backdrop changed");
    }
    void pilot(int j,Count i,const Stock& raw){
        check(phase==Pilot&&j<8,"wrong pilot clock");
        store(pilotTape,j,i,raw);
    }
    void preview(std::span<Code> out){
        check(phase==Pilot&&out.size()==pixels,"bad preview span or stage");
        auto blank=eight.codes();
        for(Count i=0;i<pixels;++i){
            Head a=pilotTape.head(i);
            if(!a.changes){out[i]=blank;++blankPilot;}
            else out[i]=render(a,{},false);
        }
        check(previewNodes==pilotTape.changes&&previewWork.pixels+blankPilot==pixels,
              "incomplete pilot fold");
        pilotBytes=bytes();
        phase=Extra;
    }
    void extra(int k,Count i,const Stock& raw){
        check(phase==Extra&&k<16,"wrong residual clock");
        store(extraTape,k,i,raw);
    }
    // Caller has proved that each pilot pose occurs three times.
    // A copied pixel can still have varied within the pilot shutter.
    void finishRepeated(std::span<const Code> previewOut,std::span<Code> out){
        check(phase==Extra&&!extraTape.submits&&previewOut.size()==pixels&&out.size()==pixels,
              "late repeat or bad copy extent");
        std::copy(previewOut.begin(),previewOut.end(),out.begin());
        phase=Repeated;
    }
    void finish(std::span<const Code> previewOut,std::span<Code> out){
        check(phase==Extra&&previewOut.size()==pixels&&out.size()==pixels,"bad final span or stage");
        for(Count i=0;i<pixels;++i){
            Head a=pilotTape.head(i),b=extraTape.head(i);
            // Same constant tuple, never a mask or RGB comparison:
            // one run of weight 8/8 or 24/24 under the same transfer.
            if(a.changes<=1&&b.changes<=1&&a.last==b.last){
                out[i]=previewOut[i];++copied;copiedSeed+=a.last!=0;
            }else out[i]=render(a,b,true);
        }
        check(finalNodes+2*copiedSeed==pilotTape.changes+extraTape.changes&&
              links+aliases==pilotTape.changes+extraTape.changes&&
              finalWork.pixels+copied==pixels&&finalWork.steps==24*finalWork.pixels,
              "incomplete progressive fold");
        phase=Done;
    }
    Count bytes()const{return sizeof(*this)+payload;}
    Count peakBytes()const{return bytes()+sizeof(Scratch)+2*sizeof(Stock)+64*allocations;}
    void report()const{
        check(phase==Done||phase==Repeated,"unsealed histories");
        const Count repeated=phase==Repeated?pixels:0;
        check(copied+repeated+finalWork.pixels==pixels,"unreported final pixels");
        auto tape=[&](const char* label,const Tape& t){
            check(t.submits==t.changes+t.equal&&t.zeroTests+t.priorTests==t.submits,
                  "event accounting");
            std::cout<<"progressTape "<<label<<" submits="<<t.submits
                     <<" zeroTests="<<t.zeroTests<<" priorTests="<<t.priorTests
                     <<" equal="<<t.equal<<" changes="<<t.changes
                     <<" eraseTests="<<t.changes<<" erased="<<t.erased
                     <<" blocks="<<t.blocks<<" head_B="<<t.blocks*sizeof(Block)
                     <<" directory_B="<<(t.index?(pixels+group-1)/group*sizeof(DirectoryEntry):0)
                     <<" headProbes="<<t.probes<<" probeRead_B="<<t.reads*sizeof(Head)
                     <<" submitHeadRW_B="<<2*t.submits*sizeof(Head)<<'\n';
        };
        tape("pilot",pilotTape);tape("extra",extraTape);
        previewWork.print("progress8");finalWork.print("progress24");
        std::cout<<"progressLight pixels="<<pixels<<" pilotSharedBlank="<<blankPilot
                 <<" finalCopiedConstant="<<copied<<" copiedSeeds="<<copiedSeed
                 <<" finalCopiedRepeated="<<repeated<<" finalFolded="<<finalWork.pixels
                 <<" intervalTests="<<spans<<" equalStreamSlots="<<same
                 <<" seedTests="<<aliasTests<<" seedLinksShared="<<aliases
                 <<" links="<<links<<" pages="<<allocated<<" page_B="<<allocated*page*sizeof(Link)
                 <<" pilotLinksRead="<<previewNodes
                 <<" finalLinksRead="<<finalNodes<<" linkWrite_B="<<links*sizeof(Link)
                 <<" compareRead_B="<<(priorLoads+aliasTests)*sizeof(Stock)
                 <<" foldRead_B="<<(previewNodes+finalNodes)*sizeof(Link)
                 <<" input_B="<<(pilotTape.submits+extraTape.submits)*sizeof(Stock)
                 <<" copiedRead_B="<<(copied+repeated)*sizeof(Code)<<" output_B="<<2*pixels*sizeof(Code)
                 <<" pilotState_B="<<pilotBytes<<" retained_B="<<bytes()
                 <<" scratch_B="<<sizeof(Scratch)+2*sizeof(Stock)
                 <<" allocationMargin_B="<<64*allocations<<" peakBudget_B="<<peakBytes()
                 <<" cap_B="<<limit<<" fallback=0\n";
    }
};

inline void lightControls(){
    constexpr size_t n=259;
    using Stock=std::array<std::uint16_t,8>;
    using Code=pqhold::RGB;
    using pqhold::light_detail::require;
    std::array<float,3> bg{.03f,.5f,.75f};
    History h(bg,n);
    std::array<Code,n> low{},high{};
    const Stock clear{},a{0x3400,0,0x3800,0x3800},white{0x3c00,0x3c00,0x3c00,0x3c00};
    auto source=[&](size_t i,int t)->Stock{
        if(!i)return clear;
        if(i==1)return a;                              // static shared seed
        if(i==2)return t==17?clear:a;                 // shared seed, later erase
        if(i==3)return t%3==1?white:a;                // two different constant streams
        if(i==4)return t==22?white:clear;             // late pilot only
        if(i==5)return t>=7&&t<19?white:clear;       // across batch boundaries
        if(i==6){auto r=a;if(t==20)r[7]=0x3c00;return r;}
        if(i==7)return t==23?white:clear;
        return {std::uint16_t(0x3400+t),0,0,0x3c00};
    };
    // Independently sparse input schedules, including a redundant
    // event; never feed the second schedule before publishing the first.
    for(int j=0;j<8;++j)for(size_t i=0;i<n;++i){
        auto v=source(i,3*j+1);
        if(v!=(j?source(i,3*j-2):clear)||(j==3&&i==1))h.pilot(j,i,v);
    }
    h.preview(low);
    bool early=false,duplicate=false,capped=false;
    try{h.pilot(7,0,a);}catch(const std::runtime_error&){early=true;}
    int k=0,prev=-1;
    for(int t=0;t<24;++t)if(t%3!=1){
        for(size_t i=n;i-->0;){
            auto v=source(i,t);
            if(v!=(prev<0?clear:source(i,prev)))h.extra(k,i,v);
        }
        if(!k){
            try{h.extra(0,1,a);}catch(const std::runtime_error&){duplicate=true;}
        }
        ++k;prev=t;
    }
    h.finish(low,high);
    try{h.charge(History::limit);}catch(const std::runtime_error&){capped=true;}
    pqhold::LightBill b8,b24;
    pqhold::Backdrop eight(bg,8),full(bg,24);
    auto exact=[](Code x,Code y){
        for(int c=0;c<3;++c)
            if(std::bit_cast<std::uint64_t>(x[c])!=std::bit_cast<std::uint64_t>(y[c]))return false;
        return true;
    };
    for(size_t i=0;i<n;++i){
        pqhold::Fold x,y;
        for(int t=0;t<24;++t){
            if(t%3==1)x.add(t/3,source(i,t),eight,b8);
            y.add(t,source(i,t),full,b24);
        }
        require(exact(x.finish(eight,b8),low[i])&&exact(y.finish(full,b24),high[i]),
                "ordered history light mismatch");
    }
    require(early&&duplicate&&capped&&h.allocated>1&&h.copied==2&&h.aliases>h.copiedSeed&&
            b8.runs==h.previewWork.runs+h.blankPilot&&b24.runs==h.finalWork.runs+h.copied&&
            h.finalWork.pointOnly==2&&b24.pointOnly==2,"progress light controls");
    std::cout<<"progressLightControls pixels="<<n<<" pages="<<h.allocated
             <<" pointOnly=2 sharedThenErased=1 alternating=1 capRejected=1 duplicateRejected=1\n";
}
} // namespace pqprogress
