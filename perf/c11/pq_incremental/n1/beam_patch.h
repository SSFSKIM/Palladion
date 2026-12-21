// Private CPU revision after perf/pq_shot/beam.h. The outer runner
// binds PATCH to an immutable COLD, grid, package pair and settings.
// No donor, fresh reference or view input is available at serialization.
#pragma once
#include <string>

namespace pqbeam {
struct Delta {
    std::vector<Site> changed;
    std::vector<size_t> index;
    std::vector<uint16_t> bits;
};

namespace repair {
using U=uint32_t;
using Rows=std::array<std::vector<Site>,2>;
using Bytes=std::vector<uint8_t>;
constexpr U magic=0x31525042; // BPR1
inline U key(const Site& s){
    demand(s.x>=0&&s.x<1920&&s.y>=0&&s.y<1080);
    return U(1080*s.x+s.y);
}
inline void valid(const Record& r){
    demand(r.type<=Type::Boundary && (r.type==Type::Boundary)==!r.edges.empty());
    for(const auto& e:r.edges){
        auto unit=[](double v){return v>=0&&v<=1;};
        demand(unit(e.a.x)&&unit(e.a.y)&&unit(e.b.x)&&unit(e.b.y)&&
               e.weight!=0&&unit(std::abs(e.weight))&&
               static_cast<long double>(e.a.x)*e.b.y>static_cast<long double>(e.a.y)*e.b.x);
    }
}

// One exposure, reset predictors even when both exposures were sent.
// Never inspect the caller's other eight records, even to plan sizes.
inline void writeBlock(tape::Writer& w,const Record* block){
    U raw=0,owner=0,tags=0;
    uint8_t fields[8]{};
    const Record* last=nullptr;
    for(U k=0;k<8;++k){
        const auto& r=block[k];
        valid(r);
        for(U j=0;j<8;++j)if(r.raw[j]!=(k?block[k-1].raw[j]:0))fields[k]|=1u<<j;
        if(fields[k])raw|=1u<<k;
        if(r.owner!=(k?block[k-1].owner:0))owner|=1u<<k;
        U tag=U(r.type);
        if(r.type==Type::Boundary){
            if(last&&tape::equal(last->edges,r.edges,w.cost))tag=3;
            last=&r;
        }
        tags|=tag<<(2*k);
    }
    w.put(raw,1);w.put(owner,1);w.put(tags,2);
    auto& c=w.cost;
    c.tags+=2;
    size_t at=w.out.size();
    for(U k=0;k<8;++k)if(fields[k]){
        ++c.rawUpdates;
        w.put(fields[k],1);
        for(U j=0;j<8;++j)if(fields[k]&(1u<<j))w.put(block[k].raw[j],2);
    }
    c.stock+=1+w.out.size()-at;
    at=w.out.size();
    for(U k=0;k<8;++k)if(owner&(1u<<k)){
        ++c.ownerUpdates;
        w.var(block[k].owner);
    }
    c.owners+=1+w.out.size()-at;
    at=w.out.size();
    tape::Fans fans;
    for(U k=0;k<8;++k){
        const U tag=(tags>>(2*k))&3;
        const auto& edges=block[k].edges;
        tape::countType(c,tag,edges.size());
        if(tag!=2)continue;
        demand(edges.size()<=UINT32_MAX);
        w.var(U(edges.size()));
        for(const auto& e:edges)fans.send(e,w);
    }
    c.geometry+=w.out.size()-at;
}
inline Bytes encodeRows(const Rows& rows,bool log){
    demand(rows[0].size()<=16200&&rows[1].size()<=16200);
    tape::Writer w;
    w.put(magic,4);
    w.put(rows[0].size(),2);w.put(rows[1].size(),2);
    size_t a=0,b=0,n=0;
    U next=0;
    while(a<rows[0].size()||b<rows[1].size()){
        const U l=a<rows[0].size()?key(rows[0][a]):tape::positions;
        const U r=b<rows[1].size()?key(rows[1][b]):tape::positions;
        const U index=std::min(l,r);
        demand(index>=next&&++n<=16200);
        const U mask=U(l==index)+2*U(r==index);
        const size_t start=w.out.size();
        w.var(((index-next)<<2)|mask);
        next=index+1;
        w.cost.address+=w.out.size()-start;
        if(mask&1)writeBlock(w,rows[0][a++].steps.data());
        if(mask&2)writeBlock(w,rows[1][b++].steps.data()+8);
        w.cost.peakSite=std::max(w.cost.peakSite,w.out.size()-start);
    }
    const auto& c=w.cost;
    demand(w.out.size()==8+c.address+c.stock+c.owners+c.tags+c.geometry);
    if(log)std::cout<<"patchEncode first_sites="<<a<<" second_sites="<<b<<" union_sites="<<n
        <<" both="<<a+b-n<<" submitted="<<8*(a+b)<<" bytes="<<w.out.size()
        <<" header_B=8 address_presence_B="<<c.address<<" raw_B="<<c.stock
        <<" owner_B="<<c.owners<<" types_B="<<c.tags<<" geometry_B="<<c.geometry
        <<" raw_updates="<<c.rawUpdates<<" owner_updates="<<c.ownerUpdates
        <<" fans="<<c.fans<<" copied_fans="<<c.copied<<" edge_tests="<<c.compares
        <<" literals="<<c.literals<<" refs="<<c.refs<<" table_tests="<<c.tests
        <<" largest_site_B="<<c.peakSite<<" output_peak_B="<<c.allocated
        <<" growth_B="<<c.moved<<" scratch_B="<<sizeof(w)+sizeof(tape::Fans)+8+sizeof(tape::Words)
        <<std::endl;
    return std::move(w.out);
}

inline void readBlock(tape::Reader& r,Record* block){
    U raw=U(r.get(1)),owner=U(r.get(1)),tags=U(r.get(2));
    for(U k=0;k<8;++k){
        if(k)block[k].raw=block[k-1].raw;
        if(!(raw&(1u<<k)))continue;
        const U fields=U(r.get(1));
        demand(fields!=0);
        for(U j=0;j<8;++j)if(fields&(1u<<j))block[k].raw[j]=uint16_t(r.get(2));
    }
    U label=0;
    for(U k=0;k<8;++k){
        if(owner&(1u<<k))label=r.var();
        block[k].owner=label;
    }
    tape::Fans fans;
    const Record* last=nullptr;
    for(U k=0;k<8;++k){
        auto& dst=block[k];
        const U tag=(tags>>(2*k))&3;
        dst.type=tag==3?Type::Boundary:Type(tag);
        if(tag==2){
            const U count=r.var();
            demand(count&&count<=r.data.size()/2);
            dst.edges.reserve(count);
            for(U j=0;j<count;++j)dst.edges.push_back(fans.read(r));
            last=&dst;
        }else if(tag==3){
            demand(last!=nullptr);
            dst.edges=last->edges;
        }
        tape::countType(r.cost,tag,dst.edges.size());
        valid(dst);
    }
}

struct Bill {
    size_t checked=0,raw=0,owner=0,type=0,edges=0,sameRaw=0,geometryOnly=0,ownerOnly=0;
    size_t reveals=0,visibleSame=0,blocks=0,poses=0,copiedFans=0,borrowed=0;
    size_t decodedPeak=0,edgeStorage=0;
    bool changed(const Record& before,const Record& now,tape::Cost& w){
        ++checked;
        const bool colour=before.raw!=now.raw;
        const bool id=before.owner!=now.owner;
        const bool shape=before.type!=now.type;
        const bool boundary=!tape::equal(before.edges,now.edges,w);
        raw+=colour;owner+=id;type+=shape;edges+=boundary;
        sameRaw+=!colour&&(id||shape||boundary);
        geometryOnly+=!colour&&!id&&(shape||boundary);
        ownerOnly+=id&&!colour&&!shape&&!boundary;
        reveals+=before.raw[3]==0x3c00&&now.raw[3]!=0x3c00;
        visibleSame+=before.raw[3]!=0x3c00&&now.raw[3]!=0x3c00&&
                     before.type!=Type::Zero&&!shape&&!boundary;
        // Identical packed ink neither identifies the opening pick
        // nor fixes the conditional transmission program.
        return colour||id||shape||boundary;
    }
};

// Directory is already strictly ordered. Fetch may return a reference
// into a dense donor, or decompress one indexed body by value.
template<class Directory,class Address,class Fetch>
inline void visitIndexed(std::span<const uint8_t> bytes,const Directory& prior,
                         Address address,Fetch fetch,bool log,auto reserve,auto stage,
                         const Delta* expanded=nullptr){
    // stage() only receives scratch entries. Even after the last change
    // the packet can still fail its extent check. Publish on return only.
    tape::Reader r{bytes,{}};
    demand(r.get(4)==magic);
    U remaining[2]={U(r.get(2)),U(r.get(2))};
    demand(remaining[0]<=prior.size()&&remaining[1]<=prior.size()&&prior.size()<=16200);
    const size_t bound=std::min(prior.size(),size_t(remaining[0]+remaining[1]));
    reserve(bound);
    size_t n=0;
    U next=0;
    size_t cursor=0,addresses=0,lookups=0;
    Bill bill;
    while(remaining[0]||remaining[1]){
        const U code=r.var(),mask=code&3,gap=code>>2;
        demand(mask&&gap<tape::positions-next);
        const U id=next+gap;
        next=id+1;
        ++addresses;
        const auto found=std::lower_bound(prior.begin()+cursor,prior.end(),id,
            [&](const auto& entry,U at){++lookups;return address(entry)<at;});
        demand(found!=prior.end()&&address(*found)==id);
        const size_t pos=size_t(found-prior.begin());
        const auto& donor=fetch(pos);
        cursor=pos+1;
        Site update{};
        update.x=donor.x;update.y=donor.y;
        U bits=0;
        for(U f=0;f<2;++f)if(mask&(1u<<f)){
            demand(remaining[f]>0);--remaining[f];
            auto* block=update.steps.data()+8*f;
            readBlock(r,block);
            U changes=0;
            for(U j=0;j<8;++j){
                bill.decodedPeak=std::max(bill.decodedPeak,block[j].edges.capacity());
                if(bill.changed(donor.steps[8*f+j],block[j],r.cost))changes|=1u<<j;
            }
            bill.blocks+=changes!=0;
            bits|=changes<<(8*f);
        }
        if(!bits)continue;
        bill.poses+=std::popcount(bits);
        for(U k=0;k<16;++k){
            if(!(mask&(1u<<(k/8)))){
                update.steps[k]=donor.steps[k];
                ++bill.borrowed;
                bill.copiedFans+=donor.steps[k].edges.size();
            }
            bill.edgeStorage+=update.steps[k].edges.capacity()*sizeof(Edge);
        }
        stage(pos,uint16_t(bits),std::move(update));
        ++n;
    }
    demand(r.data.empty());
    if(log)std::cout<<"patchApply packet_B="<<bytes.size()<<" prior_positions="<<prior.size()
        <<" search_tests="<<lookups<<" supplied_sites="<<addresses
        <<" compared="<<bill.checked<<" compared_fans="<<r.cost.compares
        <<" raw_changed="<<bill.raw<<" owner_changed="<<bill.owner
        <<" type_changed="<<bill.type<<" edges_changed="<<bill.edges
        <<" same_raw_changed="<<bill.sameRaw<<" only_transmission="<<bill.geometryOnly
        <<" only_owner="<<bill.ownerOnly<<" revealed="<<bill.reveals
        <<" both_visible_same_transmission="<<bill.visibleSame
        <<" sites="<<n<<" affected_frames="<<bill.blocks<<" changed_poses="<<bill.poses
        <<" whole_site_poses="<<16*n<<" inherited_poses="<<bill.borrowed
        <<" inherited_fans="<<bill.copiedFans<<" decoded_fans="<<r.cost.fans
        <<" copied_fans="<<r.cost.copied<<" labels_and_raw_B="<<20*bill.checked
        <<" delta_B="<<(expanded?expanded->changed.capacity()*sizeof(Site)+bill.edgeStorage+
            expanded->index.capacity()*sizeof(size_t)+expanded->bits.capacity()*sizeof(uint16_t):0)
        <<" scratch_B="<<sizeof(r)+sizeof(Site)+sizeof(tape::Fans)+sizeof(Bill)+
            16*bill.decodedPeak*sizeof(Edge)+sizeof(tape::Words)<<std::endl;
}

template<class Directory,class Address,class Fetch>
inline Delta mergeIndexed(std::span<const uint8_t> bytes,const Directory& prior,
                          Address address,Fetch fetch,bool log){
    Delta result;
    visitIndexed(bytes,prior,address,fetch,log,[&](size_t bound){
        result.changed.reserve(bound);result.bits.reserve(bound);result.index.reserve(bound);
    },[&](size_t pos,uint16_t bits,Site&& update){
        result.changed.push_back(std::move(update));
        result.index.push_back(pos);
        result.bits.push_back(bits);
    },&result);
    return result;
}

inline Delta merge(std::span<const uint8_t> bytes,const std::vector<Site>& prior,bool log){
    U next=0;
    for(const auto& s:prior){
        const U id=key(s);
        demand(id>=next);
        next=id+1;
    }
    return mergeIndexed(bytes,prior,key,[&](size_t i)->const Site&{return prior[i];},log);
}
} // namespace repair

inline void patch(const char* path,const std::array<std::vector<Site>,2>& rows){
    demand(path&&*path&&!std::filesystem::exists(path));
    const auto bytes=repair::encodeRows(rows,true);
    demand(bytes.size()<(1u<<28));
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    out.close();demand(bool(out));
}
inline repair::Bytes repairPacket(const char* path){
    demand(path&&*path);
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    const std::streamoff n=in.tellg();
    demand(in&&n>=8&&n<(1u<<28));
    repair::Bytes bytes(static_cast<size_t>(n));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()),n);
    demand(in&&in.peek()==EOF&&!in.bad());
    return bytes;
}
inline Delta apply(const char* path,const std::vector<Site>& prior){
    return repair::merge(repairPacket(path),prior,true);
}
// Scratch-only handoff controls. Use the actual byte codec, but no
// files, render oracle, chosen label distribution or persistent state.
inline void patchControls(){
    using repair::Rows;
    std::vector<Site> old(5);
    for(int i=0;i<5;++i){old[i].x=2+i*411;old[i].y=800-i;}
    const Edge edge{{1,0},{1,1},.25};
    const Edge other{{1,1},{0,1},-.125};
    for(auto& s:old){
        s.steps[0].raw[3]=0x3c00;
        s.steps[8].owner=9;
        for(unsigned k:{1u,2u,4u,8u,9u,10u}){
            s.steps[k].type=Type::Boundary;
            s.steps[k].edges={edge,other};
        }
    }
    const auto snapshot=old;
    auto run=[&](const Rows& rows){
        const auto bytes=repair::encodeRows(rows,false);
        return repair::merge(bytes,old,false);
    };
    demand(run({}).changed.empty());
    Rows rows{{{old[0],old[1],old[3]},{old[1],old[2],old[4]}}};
    demand(run(rows).changed.empty());
    // Poison unsubmitted halves: neither encoder nor receiver can
    // consult them when inheriting the missing companion exposure.
    rows[0][0].steps[8].edges.clear();
    rows[1][1].steps[0].owner=123;
    rows[0][0].steps[0].owner=UINT32_MAX;
    rows[0][1].steps[2].edges[0].weight=std::nextafter(.25,1.);
    rows[0][1].steps[4].edges[0].a.y=-0.;
    rows[1][0].steps[15].raw[7]=0x3800;
    rows[1][1].steps[10].type=Type::Zero;
    rows[1][1].steps[10].edges.clear();
    rows[1][1].steps[11].type=Type::Zero;
    std::swap(rows[1][2].steps[9].edges[0],rows[1][2].steps[9].edges[1]);
    const auto delta=run(rows);
    demand(delta.index==std::vector<size_t>({0,1,2,4}));
    demand(delta.bits==std::vector<uint16_t>({1,0x8014,0x0c00,0x0200}));
    std::vector<Site> want{old[0],old[1],old[2],old[4]};
    want[0].steps[0].owner=UINT32_MAX;
    want[1].steps[2]=rows[0][1].steps[2];
    want[1].steps[4]=rows[0][1].steps[4];
    want[1].steps[15]=rows[1][0].steps[15];
    want[2].steps[10]=rows[1][1].steps[10];
    want[2].steps[11]=rows[1][1].steps[11];
    want[3].steps[9]=rows[1][2].steps[9];
    compare(want,delta.changed);
    compare(snapshot,old);
    auto rejects=[](auto op){
        try{op();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid patch accepted");
    };
    auto bytes=repair::encodeRows(rows,false);
    bytes.pop_back();
    rejects([&]{repair::merge(bytes,old,false);});
    std::swap(rows[0][0],rows[0][1]);
    rejects([&]{run(rows);});
    rows={};
    rows[1].push_back(old.back());
    ++rows[1][0].x;
    rejects([&]{run(rows);});
    std::cout<<"patchControl empty=1 equal=1 immutable=1 changed_sites=4 changed_poses=7"
             <<" invalid=3"<<std::endl;
}
} // namespace pqbeam
