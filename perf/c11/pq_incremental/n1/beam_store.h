// Private CPU resident replay. Include after perf/pq_shot/beam.h.
#pragma once
#include "beam_patch.h"
#include <memory>
#include <type_traits>

namespace pqbeam {

// Each slot owns one current compressed body, without a predecessor
// pointer or an append-only pool. The mode byte shares the address
// word: flat clear histories need no heap allocation. A resize cannot
// move a neighbour or invalidate an index.
class Store {
    using U=tape::U;
    using View=std::span<const uint8_t>;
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
    size_t payload=0,tails=0;

    struct Reads {
        size_t sites=0,bytes=0,fans=0,peak=0;
        void add(size_t width,size_t edges,size_t storage){
            ++sites;bytes+=width;fans+=edges;
            peak=std::max(peak,storage);
        }
    };
    struct Work {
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
        directory.reserve(count);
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
            directory.emplace_back(id,mode,start.first(n));
            payload+=n;tails+=n!=0;
            work.index.add(1+n,r.cost.fans-oldFans,r.cost.allocated);
        }
        demand(r.data.empty());
        work.allocated=tails;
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
        work={};external={};
        work.packet=packet.size();
        work.peakResident=bytes();
        auto result=repair::mergeIndexed(packet,directory,[](const Slot& s){return s.key();},
            [&](size_t i){return read(i,work.prior);},log);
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
    }
    // Stream the same full-site decoder into two private destinations.
    // The new playback batch is never an alias of caller state. Keep only
    // the compressed replacements until every site and suffix validates.
    template<class Batch> Batch stage(View packet,bool log=true){
        static_assert(std::is_nothrow_move_constructible_v<Batch>);
        struct Pending {size_t pos;Slot entry;};
        std::vector<Pending> pending;
        tape::Writer writer;
        Work next{};
        Batch batch;
        size_t bytesAdded=0,updatePeak=0;
        next.packet=packet.size();
        repair::visitIndexed(packet,directory,[](const Slot& s){return s.key();},
            [&](size_t pos){return read(pos,next.prior);},log,[&](size_t bound){
                pending.reserve(bound);
                batch.reserve(bound);
            },[&](size_t pos,uint16_t bits,const Site& site){
                const auto& original=directory.at(pos);
                demand(original.key()==repair::key(site));
                size_t scratch=sizeof(site);
                for(const auto& rec:site.steps)scratch+=rec.edges.capacity()*sizeof(Edge);
                updatePeak=std::max(updatePeak,scratch);
                batch.put(site,pos,bits);
                writer.out.clear();
                tape::writeBody(writer,site);
                const auto body=View(writer.out).subspan(1);
                pending.push_back({pos,Slot(original.key(),writer.out.front(),body)});
                bytesAdded+=body.size();
                ++next.writes;
                next.written+=writer.out.size();
                next.allocated+=!body.empty();
                next.released+=original.length!=0;
            });
        next.peakResident=bytes()+bytesAdded;
        next.encoderPeak=sizeof(writer)+writer.cost.allocated+
            sizeof(tape::Plan)+sizeof(tape::Fans)+sizeof(tape::Words)+sizeof(Slot);
        next.growth=writer.cost.moved;
        next.fanTests=writer.cost.compares;
        next.tableTests=writer.cost.tests;
        if(log)std::cout<<"patchStage count="<<pending.size()<<" header_B="<<sizeof(Pending)
            <<" pending_B="<<sizeof(pending)+pending.capacity()*sizeof(Pending)
            <<" replacements_B="<<bytesAdded<<" updatePeak_B="<<updatePeak
            <<" donorPeak_B="<<sizeof(Site)+next.prior.peak<<" writer_B="<<next.encoderPeak
            <<" packet_B="<<packet.size()<<" oldStore_B="<<bytes()<<std::endl;
        // Sorted keys were matched to live slots while decoding; moves
        // and the return cannot allocate or throw after this point.
        for(auto& replace:pending){
            auto& old=directory[replace.pos];
            payload=payload-old.length+replace.entry.length;
            tails=tails-(old.length!=0)+(replace.entry.length!=0);
            old=std::move(replace.entry);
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
    size_t bytes()const{return sizeof(*this)+directory.capacity()*sizeof(Slot)+payload;}
    Site at(size_t i)const{return read(i,external);}
    Delta apply(const char* path){return revise(repairPacket(path),true);}
    template<class Batch> Batch applyStaged(const char* path){
        return stage<Batch>(repairPacket(path));
    }
    void report(const char* label)const{
        const auto& w=work;
        auto scratch=[](const Reads& r){
            return r.sites?sizeof(tape::Reader)+sizeof(tape::Fans)+sizeof(tape::Words)+
                           sizeof(Site)+r.peak:0;
        };
        std::cout<<"beamStore "<<label<<" sites="<<size()<<" packet_B="<<w.packet
            <<" object_B="<<sizeof(*this)<<" slots_B="<<directory.capacity()*sizeof(Slot)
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
    Store source{encode(a)};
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
