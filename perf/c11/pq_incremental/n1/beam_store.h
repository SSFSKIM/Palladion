// Private CPU resident replay. Include after perf/pq_shot/beam.h.
#pragma once
#include "beam_patch.h"
#include <memory>
#include <type_traits>
#ifdef PQ_SLAB
#ifndef PQ_ARCHIVE
#error "PQ_SLAB requires PQ_ARCHIVE"
#endif
#include "beam_slab.h"
#endif
#ifdef PQ_ARCHIVE
#include "beam_archive.h"
#endif

namespace pqbeam {

#ifdef PQ_SLAB
// The dense comparison stores offsets into one complete generation.
// No old-generation pointers survive a successful installation.
#else
// Each slot owns one current compressed body, without a predecessor
// pointer or an append-only pool. The mode byte shares the address
// word: flat clear histories need no heap allocation. A resize cannot
// move a neighbour or invalidate an index.
#endif
class Store {
    using U=tape::U;
    using View=std::span<const uint8_t>;
#ifdef PQ_SLAB
    using Slot=slab::Head;
    using Pending=slab::Pending;
    slab::Directory directory;
#else
    struct Slot {
        U header,length;
        std::unique_ptr<uint8_t[]> tail;
        U key()const{return header>>8;}
        U flags()const{return header&255;}
        View body()const{return {tail.get(),length};}
        Slot(U id,U mode,View data):header((id<<8)|mode),length(U(data.size())){
            demand(id<tape::positions&&mode<64&&length==data.size());
            if(length){
                tail=std::make_unique_for_overwrite<uint8_t[]>(length);
                std::copy(data.begin(),data.end(),tail.get());
            }
        }
        Slot(const Slot& s):Slot(s.key(),s.flags(),s.body()){}
        Slot(Slot&&) noexcept=default;
        Slot& operator=(Slot&&) noexcept=default;
        Slot& operator=(const Slot& s){return *this=Slot(s);}
    };
    std::vector<Slot> directory;
#endif
    size_t payload=0,tails=0;
    // Live logs belong to one fixed Store for its lifetime. End names
    // identify publications, not equal content or the number of changes.
    uint64_t current=0,issued=0;

#ifndef PQ_SLAB
    // Keep the visitor's staging as the history itself. A staged header
    // uses the position instead of the pixel key (the live slot keeps
    // the key). Reserve only a small slab directory at the packet bound:
    // many submitted addresses can be unchanged, or in both halves.
    struct Pending {
        static constexpr size_t block=128;
        std::vector<std::vector<Slot>> pages;
        size_t count=0,payload=0;
        // Precompute both resident counters once during admission. The
        // reverse trip exchanges them as a unit, not per displaced slot.
        size_t resident=0,tails=0;
        void reserve(size_t bound){pages.reserve((bound+block-1)/block);}
        void append(size_t pos,const Slot& live,U flags,View body){
            if(count%block==0)pages.emplace_back().reserve(block);
            pages.back().emplace_back(U(pos),flags,body);
            ++count;
            payload+=body.size();
            resident=resident-live.length+body.size();
            tails=tails-(live.length!=0)+!body.empty();
        }
#ifdef PQ_ARCHIVE
        // Reserve the final tail once and let the decoder fill it. A
        // failed allocation abandons this unpublished Pending.
        uint8_t* target(size_t pos,const Slot& live,U flags,U length){
            append(pos,live,flags,{});
            auto& entry=pages.back().back();
            if(length){
                entry.tail=std::make_unique_for_overwrite<uint8_t[]>(length);
                entry.length=length;
                payload+=length;
                resident+=length;
                ++tails;
            }
            return entry.tail.get();
        }
#endif
        size_t headers()const{
            size_t n=pages.capacity()*sizeof(pages[0]);
            for(const auto& page:pages)n+=page.capacity()*sizeof(Slot);
            return n;
        }
    };
#endif
public:
    class EdgeLog {
        friend class Store;
#ifdef PQ_SLAB
        friend void storeControls();
        size_t targetBytes=0;
#endif
#ifdef PQ_ARCHIVE
        archive::Tape saved;
#else
        Pending saved;
#endif
        const Store* owner=nullptr;
        uint64_t here=0,other=0;
        size_t flips=0;
    public:
        EdgeLog()=default;
        EdgeLog(const EdgeLog&)=delete;
        EdgeLog& operator=(const EdgeLog&)=delete;
#ifdef PQ_ARCHIVE
        size_t bytes()const{return sizeof(*this)+saved.bytes();}
        void print(const char* label)const{
            saved.print(label,flips,sizeof(*this),sizeof(Slot));
        }
#else
        size_t bytes()const{return sizeof(*this)+saved.headers()+saved.payload;}
        void print(const char* label)const{
            // Logical slot traffic per exchange (record or flip). Only
            // the compressed tail handles move, not their contents.
            const auto traffic=2*saved.count*sizeof(Slot);
            std::cout<<"beamEdge stage="<<label<<" bound="<<bool(owner)
                <<" expected="<<here<<" alternate="<<other<<" flips="<<flips
                <<" slots="<<saved.count<<" pages="<<saved.pages.size()
                <<" object_B="<<sizeof(*this)<<" headers_B="<<saved.headers()
                <<" tails_B="<<saved.payload<<" total_B="<<bytes()
                <<" perSwapRead_B="<<traffic<<" perSwapWrite_B="<<traffic<<'\n';
        }
#endif
    };
private:
#ifndef PQ_SLAB
    // Position order and membership were validated by visitIndexed.
    // No payload read, allocation or failure is possible after admission.
    void exchange(Pending& saved)noexcept{
        const size_t combined=payload+saved.payload;
        for(auto& page:saved.pages)for(auto& entry:page){
            auto& live=directory[entry.key()];
            const U mode=live.flags();
            live.header=(live.key()<<8)|entry.flags();
            entry.header=(entry.key()<<8)|mode;
            std::swap(live.length,entry.length);
            live.tail.swap(entry.tail);
        }
        std::swap(payload,saved.resident);
        std::swap(tails,saved.tails);
        saved.payload=combined-payload;
    }
#endif

    struct Reads {
        size_t sites=0,bytes=0,fans=0,peak=0;
        void add(size_t width,size_t edges,size_t storage){
            ++sites;bytes+=width;fans+=edges;
            peak=std::max(peak,storage);
        }
    };
    struct Work {
#ifdef PQ_SLAB
        slab::Bill slab;
#endif
        size_t packet=0,writes=0,written=0,allocated=0,released=0,peakResident=0;
        size_t encoderPeak=0,growth=0,fanTests=0,tableTests=0;
        Reads index,prior;
    } work;
    mutable Reads external;

    void index(View data){
        work.packet=sizeof(Header)+data.size();
        tape::Reader r{data,{}};
        const U count=U(r.get(4));
        demand(count&&count<=16200);
#ifdef PQ_SLAB
        // Keep offsets into this packet only until its suffix validates.
        // The final arena excludes the packet's keys and modes.
        demand(data.size()<=slab::limit);
        std::vector<U> offsets;
        offsets.reserve(count);
        directory.rows.reserve(count);
#else
        directory.reserve(count);
#endif
        U next=0;
        for(U i=0;i<count;++i){
            const U gap=r.var();
            demand(gap<tape::positions-next);
            const U id=next+gap;
            next=id+1;
            const U mode=U(r.get(1));
            const auto start=r.data;
            Site s{};
            const size_t oldFans=r.cost.fans;
            r.cost.allocated=0;
            tape::readBody(r,s,mode);
            for(const auto& step:s.steps)repair::valid(step);
            const size_t n=start.size()-r.data.size();
#ifdef PQ_SLAB
            directory.push(id,mode,n);
            offsets.push_back(U(data.size()-start.size()));
#else
            directory.emplace_back(id,mode,start.first(n));
#endif
            payload+=n;tails+=n!=0;
            work.index.add(1+n,r.cost.fans-oldFans,r.cost.allocated);
        }
        demand(r.data.empty());
#ifdef PQ_SLAB
        directory.allocate(payload);
        for(size_t i=0;i<count;++i){
            const auto first=directory.offset(i),len=directory.offset(i+1)-first;
            if(len)std::memcpy(directory.bytes.get()+first,data.data()+offsets[i],len);
        }
        work.allocated=directory.allocations();
        work.slab.staging=sizeof(offsets)+offsets.capacity()*sizeof(U);
        work.slab.stagingAlloc=1;
        work.slab.repacked=payload;
        work.slab.headers=count*sizeof(Slot);
        work.slab.target=directory.headers()+payload;
#else
        work.allocated=tails;
#endif
        work.peakResident=bytes();
    }
    Site read(size_t i,Reads& counter)const{
        const auto& slot=directory.at(i);
        Site out{};
        out.x=int(slot.key()/1080);out.y=int(slot.key()%1080);
        tape::Reader r{slot.body(),{}};
        tape::readBody(r,out,slot.flags());
        demand(r.data.empty());
        counter.add(1+slot.length,r.cost.fans,r.cost.allocated);
        return out;
    }
    Delta revise(View packet,bool log=false){
#ifdef PQ_SLAB
        // Legacy expanded callers still get Delta, but their update must
        // publish a complete generation just like a staged packet.
        struct Expanded {
            Delta result;
            void reserve(size_t bound){
                result.index.reserve(bound);
                result.changed.reserve(bound);
                result.bits.reserve(bound);
            }
            void put(Site&& site,size_t pos,uint16_t bits){
                result.index.push_back(pos);
                result.bits.push_back(bits);
                result.changed.push_back(std::move(site));
            }
        };
        return stage<Expanded>(packet,log,nullptr,&Expanded::result).result;
#else
        work={};external={};
        work.packet=packet.size();
        work.peakResident=bytes();
        auto result=repair::mergeIndexed(packet,directory,[](const Slot& s){return s.key();},
            [&](size_t i){return read(i,work.prior);},log);
        // Even the legacy non-transactional writer must invalidate old
        // ends before its first possible replacement.
        if(!result.changed.empty()){
            demand(issued!=UINT64_MAX);
            current=++issued;
        }
        // The complete packet (including the suffix) is validated before
        // mutating the donor. The writer's predictors reset per site;
        // reuse scratch, not predictions. Never retain a Delta or a COLD.
        tape::Writer writer;
        for(size_t j=0;j<result.changed.size();++j){
            auto& slot=directory.at(result.index[j]);
            const auto& site=result.changed[j];
            demand(slot.key()==repair::key(site));
            writer.out.clear();
            tape::writeBody(writer,site);
            const auto body=View(writer.out).subspan(1);
            work.peakResident=std::max(work.peakResident,bytes()+body.size());
            ++work.writes;
            work.written+=writer.out.size();
            work.allocated+=!body.empty();
            work.released+=slot.length!=0;
            const U previous=slot.length;
            slot=Slot(slot.key(),writer.out.front(),body);
            payload=payload-previous+slot.length;
            tails=tails-(previous!=0)+(slot.length!=0);
        }
        work.encoderPeak=sizeof(writer)+writer.cost.allocated+
            sizeof(tape::Plan)+sizeof(tape::Fans)+sizeof(tape::Words)+sizeof(Slot);
        work.growth=writer.cost.moved;
        work.fanTests=writer.cost.compares;
        work.tableTests=writer.cost.tests;
        return result;
#endif
    }
    // Stream the same full-site decoder into two private destinations.
    // The new playback batch is never an alias of caller state. Keep only
    // the compressed replacements until every site and suffix validates.
    template<class Batch> Batch stage(View packet,bool log=true,EdgeLog* edge=nullptr,
                                      Delta Batch::*expanded=nullptr){
        static_assert(std::is_nothrow_move_constructible_v<Batch>);
        static_assert(std::is_nothrow_move_assignable_v<Pending>);
        demand(!edge||!edge->owner);
        Pending pending;
        pending.resident=payload;
        pending.tails=tails;
        tape::Writer writer;
        Work next{};
        Batch batch;
        size_t updatePeak=0;
        next.packet=packet.size();
        repair::visitIndexed(packet,directory,[](const Slot& s){return s.key();},
            [&](size_t pos){return read(pos,next.prior);},log,[&](size_t bound){
                pending.reserve(bound);
                batch.reserve(bound);
            },[&](size_t pos,uint16_t bits,Site&& site){
                const auto& original=directory.at(pos);
                demand(original.key()==repair::key(site));
                size_t scratch=sizeof(site);
                for(const auto& rec:site.steps)scratch+=rec.edges.capacity()*sizeof(Edge);
                updatePeak=std::max(updatePeak,scratch);
                writer.out.clear();
                tape::writeBody(writer,site);
                const auto body=View(writer.out).subspan(1);
                pending.append(pos,original,writer.out.front(),body);
                ++next.writes;
                next.written+=writer.out.size();
                next.allocated+=!body.empty();
                next.released+=!edge&&original.length!=0;
                // The expanded adapter takes ownership of these exact
                // edge allocations; compact consumers read by const&.
                batch.put(std::move(site),pos,bits);
            },expanded?&(batch.*expanded):nullptr);
        demand(issued!=UINT64_MAX);
#ifdef PQ_ARCHIVE
        static_assert(std::is_nothrow_move_assignable_v<archive::Tape>);
        archive::Tape encoded;
        if(edge){
            encoded.build(directory,pending);
            // Commit frees displaced bodies instead of retaining them.
            next.released=tails+next.allocated-pending.tails;
        }
#endif
        next.peakResident=bytes()+pending.payload;
        next.encoderPeak=sizeof(writer)+writer.cost.allocated+
            sizeof(tape::Plan)+sizeof(tape::Fans)+sizeof(tape::Words)+sizeof(Slot);
        next.growth=writer.cost.moved;
        next.fanTests=writer.cost.compares;
        next.tableTests=writer.cost.tests;
        if(log)std::cout<<"patchStage count="<<pending.count<<" header_B="<<sizeof(Slot)
            <<" pending_B="<<sizeof(pending)+pending.headers()
            <<" replacements_B="<<pending.payload<<" updatePeak_B="<<updatePeak
            <<" donorPeak_B="<<sizeof(Site)+next.prior.peak<<" writer_B="<<next.encoderPeak
            <<" packet_B="<<packet.size()<<" oldStore_B="<<bytes()<<std::endl;
#ifdef PQ_SLAB
        slab::Generation target(directory,pending.resident,tails);
        target.forward(pending);
        next.peakResident=bytes()+target.bill.target;
        const auto former=payload;
        target.publish(directory,payload,tails,next);
#else
        // Sorted keys were matched to live slots while decoding; moves
        // and the return cannot allocate or throw after this point.
        exchange(pending);
#endif
        const auto previous=current;
        // A redo can remain parked while we record another child of the
        // same parent. Never recycle an end number, even for empty edges.
        if(edge||pending.count)current=++issued;
        if(edge){
#ifdef PQ_SLAB
            edge->targetBytes=former;
#endif
#ifdef PQ_ARCHIVE
            edge->saved=std::move(encoded);
#else
            edge->saved=std::move(pending);
#endif
            edge->owner=this;
            edge->other=previous;
            edge->here=current;
        }
        work=next;
        external={};
        return batch;
    }
    friend void storeControls();
    explicit Store(View data){index(data);}
public:
    Store(const char* path,int& first){
        demand(path&&*path);
        std::ifstream in(path,std::ios::binary);
        Header h{};
        in.read(reinterpret_cast<char*>(h.data()),sizeof(h));
        demand(in&&h[0]==signature&&(h[1]==200||h[1]==535)&&h[2]==16200&&h[3]<(1u<<28));
        repair::Bytes data(h[3]);
        in.read(reinterpret_cast<char*>(data.data()),h[3]);
        demand(in&&in.peek()==EOF&&!in.bad());
        index(data);
        demand(size()==h[2]);
        first=int(h[1]);
    }
    size_t size()const{return directory.size();}
#ifdef PQ_SLAB
    size_t bytes()const{return sizeof(*this)+directory.headers()+directory.capacityBytes;}
#else
    size_t bytes()const{return sizeof(*this)+directory.capacity()*sizeof(Slot)+payload;}
#endif
    Site at(size_t i)const{return read(i,external);}
    Delta apply(const char* path){return revise(repairPacket(path),true);}
    template<class Batch> Batch applyStaged(const char* path){
        return stage<Batch>(repairPacket(path));
    }
    template<class Batch> Batch record(const char* path,EdgeLog& empty){
        return stage<Batch>(repairPacket(path),true,&empty);
    }
    void flip(EdgeLog& edge){
        demand(edge.owner==this&&edge.here==current);
#ifdef PQ_SLAB
        Work next{};
        slab::Generation target(directory,edge.targetBytes,tails);
        edge.saved.restore(directory,target,next);
        next.peakResident=bytes()+target.bill.target;
        edge.targetBytes=payload;
        target.publish(directory,payload,tails,next);
        work=next;
#elif defined(PQ_ARCHIVE)
        Pending pending;
        pending.resident=payload;
        pending.tails=tails;
        Work next{};
        edge.saved.restore(directory,pending,next);
        next.peakResident=bytes()+pending.payload;
        exchange(pending);
        work=next;
#else
        const auto before=bytes();
        exchange(edge.saved);
#endif
        std::swap(edge.here,edge.other);
        current=edge.here;
        ++edge.flips;
#ifndef PQ_ARCHIVE
        work={};
        work.peakResident=std::max(before,bytes());
#endif
        external={};
    }
    void report(const char* label)const{
        const auto& w=work;
        auto scratch=[](const Reads& r){
            return r.sites?sizeof(tape::Reader)+sizeof(tape::Fans)+sizeof(tape::Words)+
                           sizeof(Site)+r.peak:0;
        };
#ifdef PQ_SLAB
        w.slab.print(label);
        std::cout<<"beamStore "<<label<<" sites="<<size()<<" packet_B="<<w.packet
            <<" object_B="<<sizeof(*this)<<" slots_B="<<directory.headers()
            <<" arena_B="<<directory.capacityBytes<<" arenaSlack_B="<<directory.capacityBytes-payload
            <<" slotSlack_B="<<directory.headers()-size()*sizeof(Slot)
#else
        std::cout<<"beamStore "<<label<<" sites="<<size()<<" packet_B="<<w.packet
            <<" object_B="<<sizeof(*this)<<" slots_B="<<directory.capacity()*sizeof(Slot)
#endif
            <<" tails="<<tails<<" tail_B="<<payload<<" resident_B="<<bytes()
            <<" peak_resident_B="<<w.peakResident
            <<" indexed="<<w.index.sites<<" indexed_B="<<w.index.bytes
            <<" indexed_fans="<<w.index.fans<<" index_scratch_B="<<scratch(w.index)
            <<" donors="<<w.prior.sites<<" donor_B="<<w.prior.bytes
            <<" donor_fans="<<w.prior.fans<<" donor_scratch_B="<<scratch(w.prior)
            <<" rewrites="<<w.writes<<" written_B="<<w.written
            <<" allocations="<<w.allocated<<" frees="<<w.released
            <<" writer_peak_B="<<w.encoderPeak<<" writer_growth_B="<<w.growth
            <<" fan_tests="<<w.fanTests<<" table_tests="<<w.tableTests
            <<" lookups="<<external.sites<<" lookup_B="<<external.bytes
            <<" lookup_fans="<<external.fans<<" lookup_scratch_B="<<scratch(external)
            <<std::endl;
    }
};

// Scratch only: opposite exposures in successive patches must not
// resurrect the first donor. Equal submissions and a corrupt suffix
// must leave the resident state alone.
inline void storeControls(){
    using repair::Rows;
    std::vector<Site> a(4);
    a[0].x=0;a[0].y=0;
    a[1].x=0;a[1].y=1;
    a[2].x=18;a[2].y=1079;
    a[3].x=1919;a[3].y=1079;
    const Edge e{{1,0},{1,1},.25};
    for(int k:{0,3,14}){
        auto& r=a[1].steps[k];
        r.type=Type::Boundary;
        r.edges={e};
    }
    // Charge all-literal stock and owner modes as well as tiny sites.
    for(unsigned j=0;j<16;++j){
        a[2].steps[j].owner=UINT32_MAX-j;
        a[2].steps[j].raw.fill(uint16_t(j+1));
    }
    auto b=a;
    b[0].steps[0].owner=UINT32_MAX;
    b[1].steps[3].edges[0].a.y=-0.;
    b[3].steps[15].type=Type::Zero;
    auto c=b;
    c[1].steps[14].edges[0].weight=std::nextafter(.25,1.);
    c[2].steps[1].raw[7]=0;
    c[3].steps[15].type=Type::Constant;
    auto all=[](const Store& s){
        std::vector<Site> out;
        for(size_t i=0;i<s.size();++i)out.push_back(s.at(i));
        return out;
    };
    const auto cold=encode(a);
    Store source{cold};
    const auto initial=source.bytes();
    compare(a,all(source));
    auto first=repair::encodeRows(Rows{{{b[0],b[1]},{b[3]}}},false);
    auto second=repair::encodeRows(Rows{{{c[2]},{c[1],c[3]}}},false);
    auto d=source.revise(first);
    demand(d.index==std::vector<size_t>({0,1,3}));
    demand(d.bits==std::vector<uint16_t>({1,8,0x8000}));
    compare({b[0],b[1],b[3]},d.changed);
    compare(b,all(source));
    const Store audit=source;
    demand(source.revise(first).changed.empty());
    demand(source.revise(repair::encodeRows({},false)).changed.empty());
    auto bad=second;
    bad.push_back(0);
    bool caught=false;
    try{source.revise(bad);}catch(const std::runtime_error&){caught=true;}
    demand(caught);
    compare(b,all(source));
    struct Batch {
        Delta delta;
        void reserve(size_t){}
        void put(const Site& site,size_t pos,uint16_t mask){
            delta.index.push_back(pos);
            delta.bits.push_back(mask);
            delta.changed.push_back(site);
        }
    };
    Store staged=source;
    const auto retained=staged.bytes();
    auto reject=[&](const auto& input){
        try{(void)staged.stage<Batch>(input,false);}
        catch(const std::runtime_error&){
            compare(b,all(staged));
            demand(staged.bytes()==retained);
            return;
        }
        throw std::logic_error("accepted incomplete patch");
    };
    reject(bad);
    bad=second;
    bad.pop_back();
    reject(bad);
    demand(staged.stage<Batch>(first,false).delta.changed.empty());
    demand(staged.stage<Batch>(repair::encodeRows({},false),false).delta.changed.empty());
    auto checked=staged.stage<Batch>(second,false);
    d=source.revise(second);
    compare(c,all(staged));
    compare(d.changed,checked.delta.changed);
    demand(d.index==checked.delta.index&&d.bits==checked.delta.bits);
    std::cout<<"storeStagedControls suffix=1 truncated=1 empty=1 unchanged=1 masks=1 bodies=1\n";

    // Record via the same packet path as record<Batch>, without files.
    // The archive restores exact compressed bytes, the pointer arm even
    // restores the identities of the original displaced allocations.
    Store live{cold};
    using Log=Store::EdgeLog;
    Log ab,bc;
    auto pointers=[](const Store& x){
#ifdef PQ_ARCHIVE
        std::vector<uint8_t> p;
#ifdef PQ_SLAB
        for(size_t i=0;i<x.size();++i){
            const auto slot=x.directory[i];
            for(auto v:{slot.header,slot.length})for(int j=0;j<4;++j)p.push_back(uint8_t(v>>(8*j)));
            if(slot.length)p.insert(p.end(),slot.body().begin(),slot.body().end());
        }
#else
        for(const auto& slot:x.directory){
            for(auto v:{slot.header,slot.length})for(int j=0;j<4;++j)p.push_back(uint8_t(v>>(8*j)));
            if(slot.length)p.insert(p.end(),slot.tail.get(),slot.tail.get()+slot.length);
        }
#endif
#else
        std::vector<const uint8_t*> p;
        for(const auto& slot:x.directory)p.push_back(slot.tail.get());
#endif
        return p;
    };
    auto denied=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("accepted wrong beam return");
    };
    const auto pa=pointers(live);
    auto forward=live.stage<Batch>(first,false,&ab);
    demand(forward.delta.index==std::vector<size_t>({0,1,3})&&
           forward.delta.bits==std::vector<uint16_t>({1,8,0x8000}));
    compare(b,all(live));
    const auto pb=pointers(live);
    const auto atB=live.bytes()+ab.bytes();
    auto extra=second;
    extra.push_back(0);
    denied([&]{live.stage<Batch>(extra,false,&bc);});
    denied([&]{live.stage<Batch>(bad,false,&bc);}); // truncated
    denied([&]{live.flip(bc);});
    denied([&]{live.stage<Batch>(second,false,&ab);}); // not empty
    demand(live.bytes()+ab.bytes()==atB&&bc.bytes()==sizeof(Log)&&pointers(live)==pb);
    compare(b,all(live));
    auto onward=live.stage<Batch>(second,false,&bc);
    demand(onward.delta.index==d.index&&onward.delta.bits==d.bits);
    compare(c,all(live));
    const auto pc=pointers(live);
#ifdef PQ_ARCHIVE
    const auto total=ab.bytes()+bc.bytes();
#else
    const auto total=live.bytes()+ab.bytes()+bc.bytes();
#endif
    denied([&]{live.flip(ab);}); // C is not B
    Store other{cold};
    other.stage<Batch>(first,false);
    other.stage<Batch>(second,false);
    denied([&]{other.flip(bc);}); // same end number and content, different store
    compare(c,all(other));
#ifdef PQ_SLAB
    // A size disagreement detected at the very last byte must leave
    // both the current generation and the redo direction untouched.
    ++bc.targetBytes;
    denied([&]{live.flip(bc);});
    --bc.targetBytes;
    demand(pointers(live)==pc);
    --bc.targetBytes;
    denied([&]{live.flip(bc);});
    ++bc.targetBytes;
    demand(pointers(live)==pc);
#endif
    auto back=[&](Log& edge,const auto& sites,const auto& addresses){
        live.flip(edge);
#ifdef PQ_ARCHIVE
        if(pointers(live)!=addresses)throw std::logic_error("archive changed compressed source");
        demand(ab.bytes()+bc.bytes()==total);
#else
        demand(live.bytes()+ab.bytes()+bc.bytes()==total&&pointers(live)==addresses);
#endif
        size_t space=0,allocated=0;
#ifdef PQ_SLAB
        for(size_t i=0;i<live.size();++i){
            const auto slot=live.directory.at(i);
            space+=slot.length;allocated+=slot.length!=0;
        }
        demand(space==live.directory.capacityBytes&&live.work.allocated==2&&live.work.released==2);
#else
        for(const auto& slot:live.directory){space+=slot.length;allocated+=bool(slot.tail);}
#endif
        demand(live.payload==space&&live.tails==allocated);
#ifdef PQ_ARCHIVE
        demand(!live.work.prior.sites&&!live.external.sites&&!live.work.encoderPeak&&
               live.work.writes==3&&live.work.allocated<=3&&live.work.released<=3);
#else
        demand(!live.work.prior.sites&&!live.external.sites&&!live.work.writes&&
               !live.work.allocated&&!live.work.released);
#endif
        compare(sites,all(live));
    };
    back(bc,b,pb);
    back(ab,a,pa);
    denied([&]{live.flip(bc);}); // A is not B
    // Revisit identical bytes on a different branch. Depth is not an
    // identity: the original redo must not become valid on this B.
    Log branch;
    live.stage<Batch>(first,false,&branch);
    denied([&]{live.flip(bc);});
    live.flip(branch);
    back(ab,b,pb);
    back(bc,c,pc);
    Log same;
    demand(live.stage<Batch>(second,false,&same).delta.changed.empty());
    denied([&]{live.flip(bc);});
    live.flip(same);
#ifdef PQ_SLAB
    demand(!live.work.allocated&&!live.work.released&&!live.work.slab.copied&&pointers(live)==pc);
#endif
    back(bc,b,pb);
    live.stage<Batch>(second,false); // unrecorded edit also leaves the old end
    denied([&]{live.flip(ab);});
    compare(c,all(live));
    Log empty;
    other.stage<Batch>(repair::encodeRows({},false),false,&empty);
    other.flip(empty);
    other.flip(empty);
    other.revise(first);
    denied([&]{other.flip(empty);});
#ifdef PQ_ARCHIVE
    // Two-plus blocks. No tail on either side of the first mode swap;
    // one-sided literals at both ends, interrupted by position gaps.
    Rows edits;
    auto& wide=edits[0];
    wide.resize(2060);
    for(int j=0;j<2060;++j){wide[j].x=j/1080;wide[j].y=j%1080;}
    wide.back().steps[15].owner=UINT32_MAX;
#ifdef PQ_SLAB
    // A nonempty held run surrounded by replacements, including clear
    // slots on both sides. Any stale offset here will survive two flips.
    wide[2].steps[0].raw.fill(0x3800);
    wide[3].steps[15].owner=47;
#endif
    Store many{encode(wide)};
    const auto before=pointers(many);
    for(auto& site:wide)for(auto& step:site.steps)step.type=Type::Zero;
    wide[1024].steps[0].raw[7]=0x8000;
    wide.back().steps[15].owner=0;
    wide.erase(wide.begin()+1,wide.begin()+5);
    edits[1]=wide;
    struct Discard {
        void reserve(size_t){}
        void put(const Site&,size_t,uint16_t){}
    };
    Log large;
    many.stage<Discard>(repair::encodeRows(edits,false),false,&large);
    const auto after=pointers(many);
#ifdef PQ_SLAB
    demand(before!=after&&many.tails==3);
    compare({wide[0]},std::vector<Site>{many.at(0)});
    const Store independent=many;
    const auto afterBytes=many.bytes();
#else
    demand(before!=after&&many.tails==1);
#endif
    many.flip(large);demand(pointers(many)==before);
    many.flip(large);demand(pointers(many)==after);
#ifdef PQ_SLAB
    demand(many.work.allocated==2&&many.work.released==2&&many.bytes()==afterBytes);
    demand(pointers(independent)==after);
    demand(many.work.slab.held==4&&many.work.slab.copied==
           many.directory[2].length+many.directory[3].length);
#endif
    Log singleton;
    auto tiny=wide[0];
    for(auto& step:tiny.steps)step.type=Type::Constant;
    many.stage<Batch>(repair::encodeRows(Rows{{{tiny},{tiny}}},false),false,&singleton);
    many.flip(singleton);demand(pointers(many)==after);
#ifdef PQ_SLAB
    demand(many.work.slab.held==many.size()-1&&many.work.slab.copied==many.payload);
    Store clear{encode({tiny})};
    Log modeOnly;
    const auto noBody=pointers(clear);
    clear.stage<Discard>(repair::encodeRows(Rows{{{wide[0]},{wide[0]}}},false),false,&modeOnly);
    demand(!clear.payload&&pointers(clear)!=noBody);
    clear.flip(modeOnly);
    demand(pointers(clear)==noBody&&clear.work.allocated==1&&clear.work.released==1);
    std::cout<<"storeSlabControls emptyArena=1 noOp=1 held=1 multiBlock=1"
             <<" short=1 excess=1 atomic=1 deepCopy=1 stable=1\n";
#endif
    std::cout<<"storeEdgeControls suffix=1 truncated=1 empty=1 store=1 order=1 branch=1"
             <<" masks=1 archive=1 compressedBytes=1 pages=1 modeOnly=1 undoRedo=1\n";
#else
    std::cout<<"storeEdgeControls suffix=1 truncated=1 empty=1 store=1 order=1 branch=1"
             <<" masks=1 pointers=1 conserved=1 undoRedo=1\n";
#endif
    demand(d.index==std::vector<size_t>({1,2,3}));
    demand(d.bits==std::vector<uint16_t>({0x4000,2,0x8000}));
    compare({c[1],c[2],c[3]},d.changed);
    compare(c,all(source));
    compare(b,all(audit));
    source.revise(repair::encodeRows(Rows{a,a},false));
    compare(a,all(source));
    demand(source.bytes()==initial);
    std::cout<<"storeControl chained=1 equal=1 empty=1 malformed=1 audit=1 restored=1"<<std::endl;
}
} // namespace pqbeam
