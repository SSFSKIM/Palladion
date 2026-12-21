// Private mixed shutter test. Index order is x-major over the fixed
// panel. The outer trial authenticates the SDK package and clock.
// The stream carries the actual Flicks; never synthesize a nominal grid.
#pragma once
#include "../../../pq_shot/beam.h"
#include "beam_patch.h"
#include <cstdio>

namespace pqbeam::time {
namespace detail {
using U=uint32_t;
using View=std::span<const uint8_t>;
constexpr U magic=0x314b4342; // BCK1
constexpr int frames=2,sites=16*90;
constexpr size_t prefix=20,stamp=12;

template<int steps> inline size_t slot(int f,int j){
    static_assert(steps==128||steps==48||steps==8||steps==16);
    demand(f>=0&&f<frames&&j>=0&&j<steps);
    return size_t(f*steps+j);
}

template<int steps> inline void header(tape::Reader& r){
    demand(r.get(4)==magic&&r.get(4)==200&&r.get(2)==frames&&r.get(2)==steps&&
           r.get(2)==918&&r.get(2)==344&&r.get(2)==16&&r.get(2)==90);
}

// Apply one pose to its preceding decoded slab. A new frame starts
// from blank records. A gap means exact repeat, never missing data.
inline int64_t restore(tape::Reader& r,int f,int j,std::span<Record> dst){
    demand(r.get(1)==U(f)&&r.get(1)==U(j));
    const int64_t tick=std::bit_cast<int64_t>(r.get(8));
    const U count=U(r.get(2));
    demand(dst.size()==sites&&count<=sites);
    tape::Fans fans;
    U next=0;
    for(U n=0;n<count;++n){
        const U code=r.var(),mask=code&15,gap=code>>4;
        demand(mask&&gap<sites-next);
        auto& d=dst[next+gap];
        next+=gap+1;
        if(mask&1){
            const U fields=U(r.get(1));
            demand(fields);
            for(U k=0;k<8;++k)if(fields&(1u<<k))d.raw[k]=uint16_t(r.get(2));
        }
        if(mask&2)d.owner=r.var();
        if(mask>>2){
            d.type=Type((mask>>2)-1);
            std::vector<Edge> edges;
            if(d.type==Type::Boundary){
                const U size=r.var();
                demand(size&&size<=r.data.size()/2);
                edges.reserve(size);
                for(U k=0;k<size;++k)edges.push_back(fans.read(r));
            }
            d.edges=std::move(edges);
            repair::valid(d);
        }
    }
    return tick;
}

template<int steps> struct Encoder {
    static constexpr int poses=steps*frames;
    tape::Writer w;
    std::vector<Record> prior;
    size_t cursor=0,changed=0,raw=0,owner=0,shape=0,edges=0,sent=0;
    size_t slabPeak=0,predictorPeak=0,auditTests=0;
    int64_t previous=0;
    Encoder():prior(sites){
        w.put(magic,4);w.put(200,4);
        w.put(frames,2);w.put(steps,2);
        w.put(918,2);w.put(344,2);w.put(16,2);w.put(90,2);
        demand(w.out.size()==prefix);
    }
    void add(int f,int j,int64_t tick,std::span<const Record> rows){
        demand(slot<steps>(f,j)==cursor&&rows.size()==sites&&(!cursor||tick>previous));
        if(!j)for(auto& r:prior)r={};
        const size_t begin=w.out.size();
        w.put(U(f),1);w.put(U(j),1);w.put(std::bit_cast<uint64_t>(tick),8);
        w.put(0,2);
        U next=0,count=0;
        tape::Fans fans;
        for(U i=0;i<sites;++i){
            const auto& a=prior[i];const auto& b=rows[i];
            repair::valid(b);
            edges+=b.edges.size();
            const bool geometry=a.type!=b.type||!tape::equal(a.edges,b.edges,w.cost);
            const U mask=U(a.raw!=b.raw)|(U(a.owner!=b.owner)<<1)|
                         (geometry?((U(b.type)+1)<<2):0);
            if(!mask)continue;
            ++count;
            w.var(((i-next)<<4)|mask);next=i+1;
            if(mask&1){
                ++raw;
                U fields=0;
                for(U k=0;k<8;++k)if(a.raw[k]!=b.raw[k])fields|=1u<<k;
                w.put(fields,1);
                for(U k=0;k<8;++k)if(fields&(1u<<k))w.put(b.raw[k],2);
            }
            if(mask&2){++owner;w.var(b.owner);}
            if(geometry){
                ++shape;
                if(b.type==Type::Boundary){
                    demand(b.edges.size()<=UINT32_MAX);
                    w.var(U(b.edges.size()));sent+=b.edges.size();
                    for(const auto& e:b.edges)fans.send(e,w);
                }
            }
        }
        w.out[begin+stamp-2]=uint8_t(count);
        w.out[begin+stamp-1]=uint8_t(count>>8);
        // Check even the steps without a matching 8-left record.
        tape::Reader check{View(w.out).subspan(begin),{}};
        demand(restore(check,f,j,prior)==tick&&check.data.empty());
        size_t allocated=prior.capacity()*sizeof(Record);
        for(U i=0;i<sites;++i){
            const auto& a=prior[i];const auto& b=rows[i];
            demand(a.raw==b.raw&&a.owner==b.owner&&a.type==b.type&&
                   tape::equal(a.edges,b.edges,check.cost));
            allocated+=a.edges.capacity()*sizeof(Edge);
        }
        predictorPeak=std::max(predictorPeak,allocated);
        auditTests+=check.cost.compares;
        slabPeak=std::max(slabPeak,w.out.size()-begin);
        previous=tick;++cursor;changed+=count;
    }
    View data()const{
        demand(cursor==poses&&w.out.size()<(1u<<28));
        return w.out;
    }
    void report()const{
        std::cout<<"timeEncode poses="<<cursor<<" records="<<cursor*sites
            <<" bytes="<<w.out.size()<<" header_B="<<prefix<<" stamps_B="<<stamp*cursor
            <<" changed="<<changed<<" raw="<<raw<<" owners="<<owner<<" shapes="<<shape
            <<" fans="<<edges<<" sent_fans="<<sent<<" tested_fans="<<w.cost.compares
            <<" audit_fans="<<auditTests<<" exact_records="<<sites*cursor
            <<" peak_pose_B="<<slabPeak<<" predictor_B="<<predictorPeak
            <<" output_peak_B="<<w.cost.allocated<<" growth_B="<<w.cost.moved<<'\n';
    }
};
} // namespace detail

template<int steps> class ClockWriter {
    std::string path;
    detail::Encoder<steps> encoder;
public:
    explicit ClockWriter(const char* file):path(file?file:""){
        demand(!path.empty()&&!std::filesystem::exists(path));
    }
    void add(int f,int j,int64_t flick,std::span<const Record> rows){
        encoder.add(f,j,flick,rows);
    }
    size_t finish(){
        auto data=encoder.data();
        auto* file=std::fopen(path.c_str(),"wbx");
        if(!file)throw std::runtime_error("clock requires a new file");
        const auto n=std::fwrite(data.data(),1,data.size(),file);
        const auto closed=std::fclose(file);
        demand(!closed&&n==data.size()&&std::filesystem::file_size(path)==n);
        encoder.report();
        return n;
    }
};

template<int steps> class ClockReader {
    static constexpr int poses=steps*detail::frames;
    std::array<int64_t,poses> times{};
    std::vector<Record> rows;
    size_t storage=0;
    template<int> friend void clockControls();
    ClockReader(detail::View data,bool log){
        using namespace detail;
        tape::Reader r{data,{}};
        header<steps>(r);
        rows.resize(poses*sites);
        size_t fans=0;
        storage=sizeof(*this)+rows.capacity()*sizeof(Record);
        for(int f=0;f<frames;++f)for(int j=0;j<steps;++j){
            const size_t k=slot<steps>(f,j);
            auto dst=std::span(rows).subspan(k*sites,sites);
            if(j)std::copy_n(rows.data()+(k-1)*sites,sites,dst.begin());
            times[k]=restore(r,f,j,dst);
            demand(!k||times[k]>times[k-1]);
            for(const auto& record:dst){
                storage+=record.edges.capacity()*sizeof(Edge);
                fans+=record.edges.size();
            }
        }
        demand(r.data.empty());
        if(log)std::cout<<"timeDecode poses="<<poses<<" records="<<rows.size()
            <<" first="<<times.front()<<" last="<<times.back()<<" fans="<<fans
            <<" packet_B="<<data.size()<<" decoded_B="<<storage<<'\n';
    }
public:
    explicit ClockReader(const char* file):ClockReader(repairPacket(file),true){}
    int64_t tick(int f,int j)const{return times[detail::slot<steps>(f,j)];}
    int index(int f,int64_t flick)const{
        auto start=times.begin()+detail::slot<steps>(f,0),end=start+steps;
        auto found=std::lower_bound(start,end,flick);
        demand(found!=end&&*found==flick);
        return int(found-start);
    }
    const Record& at(size_t i,int f,int j)const{
        demand(i<detail::sites);
        return rows[detail::slot<steps>(f,j)*detail::sites+i];
    }
    size_t bytes()const{return storage;}
};

// Both clocks coexist in the playback TU. The BCK1 step count
// identifies the selected layout before allocating any records.
using Writer=ClockWriter<128>;
using Reader=ClockReader<128>;
using Writer48=ClockWriter<48>;
using Reader48=ClockReader<48>;

// One bounded in-memory signal. Nonuniform, >32-bit timestamps make
// reconstructed ticks, truncation and accidental cross-frame hits visible.
template<int steps> void clockControls(){
    using namespace detail;
    constexpr int poses=frames*steps;
    auto rejects=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid clock access accepted");
    };
    auto clock=[](int k){return int64_t{5000000000}+int64_t(k)*73+k%3;};
    std::vector<Record> slab(sites);
    auto& a=slab.front();
    auto& b=slab.back();
    a.type=Type::Boundary;
    a.edges={{{1,-0.},{1,1},.25},{{1,1},{0,1},-.5}};
    b.owner=UINT32_MAX;
    b.raw[7]=0x8000;
    Encoder<steps> source;
    rejects([&]{source.add(0,1,clock(0),slab);});
    rejects([&]{source.add(0,0,clock(0),std::span(slab).first(1));});
    for(int k=0;k<poses;++k){
        if(k==1)rejects([&]{source.add(0,1,clock(0),slab);});
        if(k==7)a.edges[0].a.y=0.;
        if(k==15)std::swap(a.edges[0],a.edges[1]);
        if(k==16){b.owner=0;b.raw[7]=0;}
        if(k==17)b.type=Type::Zero;
        if(k==steps)a.edges[0].weight=std::nextafter(-.5,0.);
        if(k==poses-1)a={};
        if constexpr(steps==48)slab[1].owner=U(k+1);
        source.add(k/steps,k%steps,clock(k),slab);
    }
    const auto packet=source.data();
    constexpr std::array<uint8_t,20> header{
        'B','C','K','1',200,0,0,0,2,0,steps,0,150,3,88,1,16,0,90,0};
    demand(packet.size()>=prefix&&std::equal(header.begin(),header.end(),packet.begin()));
    using Other=ClockReader<steps==48?128:48>;
    rejects([&]{Other wrong{packet,false};});
    const ClockReader<steps> decoded{packet,false};
    for(int k=0;k<poses;++k){
        const int f=k/steps,j=k%steps;
        demand(decoded.tick(f,j)==clock(k)&&decoded.index(f,clock(k))==j);
        if constexpr(steps==48)demand(decoded.at(1,f,j).owner==U(k+1));
    }
    rejects([&]{decoded.index(0,clock(5)+1);});
    rejects([&]{decoded.index(0,clock(steps));});
    rejects([&]{decoded.at(sites,0,0);});
    rejects([&]{decoded.tick(1,steps);});
    demand(std::signbit(decoded.at(0,0,6).edges.at(0).a.y));
    demand(!std::signbit(decoded.at(0,0,7).edges.at(0).a.y));
    demand(decoded.at(0,0,steps-1).edges.at(0).weight==-.5);
    demand(decoded.at(0,1,0).edges.at(0).weight==std::nextafter(-.5,0.));
    demand(decoded.at(0,1,steps-1).edges.empty()&&decoded.at(0,1,steps-1).type==Type::Constant);
    const auto& held=decoded.at(sites-1,0,15);
    const auto& erased=decoded.at(sites-1,0,16);
    demand(held.owner==UINT32_MAX&&held.raw[7]==0x8000);
    demand(!erased.owner&&!erased.raw[7]&&erased.type==Type::Constant);
    demand(decoded.at(sites-1,1,steps-1).type==Type::Zero);
    std::cout<<"timeControl exact_ticks="<<poses
        <<" missing=1 frame=1 order=1 duplicate=1 extent=1 bits=1 reset=1\n";
}
inline void controls(){clockControls<128>();}
inline void controls48(){clockControls<48>();}
} // namespace pqbeam::time
