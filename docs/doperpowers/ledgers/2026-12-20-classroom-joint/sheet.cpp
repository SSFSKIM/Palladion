// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Private, fixed crop and view. No production path.
#include "compact.h"

namespace room::chain::sheet {
using namespace pqbeam;
using U=uint32_t;
using Bytes=std::vector<uint8_t>;
using Slice=std::span<const uint8_t>;
constexpr size_t count=180*90;
inline Pixel pixel(size_t i){return {896+int(i/90),344+int(i%90)};}

// For a completely covered preview the packet is itself the next
// immutable store. Each offset starts AFTER the address gap. Include
// the following gap in the stored span but not in body comparisons:
// it is always one byte inside a column, two crossing to the next.
struct Page {
    Bytes bytes;
    vector<U> offsets;
    size_t size()const{return offsets.empty()?0:offsets.size()-1;}
    size_t held()const{return sizeof(*this)+bytes.capacity()+offsets.capacity()*sizeof(U);}
    Slice body(size_t i)const{
        U a=offsets.at(i),b=offsets.at(i+1);
        const U gap=i+1==size()?0:((i+1)%90?1:2);
        demand(b>=a+gap);
        return Slice(bytes).subspan(a,b-a-gap);
    }
    Site at(size_t i)const{
        auto [x,y]=pixel(i);
        Site s{x,y,{}};
        tape::Reader r{body(i),{}};
        const U flags=U(r.get(1));
        tape::readBody(r,s,flags);
        demand(r.data.empty());
        return s;
    }
    size_t scan(const char* file,auto submit){
        bytes=repairPacket(file);
        tape::Reader r{bytes,{}};
        demand(r.get(4)==signature&&r.get(4)==200&&r.get(4)==count);
        const auto length=r.get(4);
        demand(length==r.data.size()&&r.get(4)==count);
        offsets.reserve(count+1);
        U next=0;
        size_t peak=0;
        for(size_t i=0;i<count;++i){
            auto [x,y]=pixel(i);
            Site s{x,y,{}};
            const auto id=repair::key(s);
            const size_t start=r.data.size();
            demand(next<=id&&r.var()==id-next);
            if(i)demand(start-r.data.size()==(i%90?1u:2u));
            next=id+1;
            offsets.push_back(U(bytes.size()-r.data.size()));
            const U flags=U(r.get(1));
            r.cost.allocated=0;
            tape::readBody(r,s,flags);
            for(auto& rec:s.steps)repair::valid(rec);
            peak=std::max(peak,r.cost.allocated);
            submit(i,s,Slice(bytes).subspan(offsets.back(),bytes.size()-r.data.size()-offsets.back()));
        }
        offsets.push_back(U(bytes.size()));
        demand(r.data.empty());
        return peak;
    }
};

using Raw=array<uint16_t,8>;
inline link::Decoded decode(const Raw& raw){
    auto h=[&](int k){return double(std::bit_cast<_Float16>(raw[k]));};
    return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},{0,0,-1},0,false};
}
template<class T> size_t heap(const vector<T>& v){return sizeof(T)*v.capacity();}

// In the mixed queue only colour run starts, the opening label and
// visible fan ranges are live. Type and owner bits for all other
// records remain exact in Page, even across an owner-only revision.
struct Pending {
    struct Key {U site,label,base,edge;uint8_t starts,cuts;};
    struct Range {U begin,end;};
    vector<Pixel> sites;
    vector<Key> keys;
    vector<Raw> words;
    vector<Range> ranges;
    boundary::Edges fans;
    static constexpr int first=200;
    size_t bytes()const{
        return sizeof(*this)+heap(sites)+heap(keys)+heap(words)+heap(ranges)+heap(fans);
    }
    void add(size_t i,const Record* block){
        Key k{U(i),block[0].owner,U(words.size()),U(ranges.size()),0,0};
        for(U j=0;j<8;++j){
            auto& d=block[j];
            if(!j||d.raw!=block[j-1].raw){k.starts|=1u<<j;words.push_back(d.raw);}
            if(d.raw[3]==0x3c00)continue;
            demand(d.type!=Type::Zero);
            if(d.type==Type::Boundary){
                k.cuts|=1u<<j;
                const U start=U(fans.size());
                for(auto e:d.edges)fans.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
                ranges.push_back({start,U(fans.size())});
            }
        }
        keys.push_back(k);sites.push_back(pixel(i));
    }
    struct Input {U owner;Type type;};
    Input step(size_t i,int,int j)const{
        auto k=keys.at(i);
        return {k.label,k.cuts&(1u<<j)?Type::Boundary:Type::Constant};
    }
    link::Decoded read(size_t i,int,int j)const{
        auto k=keys.at(i);
        return decode(words.at(k.base+std::popcount(k.starts&((2u<<j)-1))-1));
    }
    boundary::Edges edges(size_t i,int,int j)const{
        auto k=keys.at(i);
        auto r=ranges.at(k.edge+std::popcount(k.cuts&((1u<<j)-1)));
        return {fans.begin()+r.begin,fans.begin()+r.end};
    }
};

struct State {
    Page source;
    rv::LightStore image{count};
    size_t bytes()const{return source.held()+image.bytes();}
    void advance(const World& w,const char* label,const char* path,Audit& audit){
        const bool cold=!source.size();
        Work work;
        rv::Refill openings;
        Page now;
        Pending mixed[2];
        auto put=[&](size_t i,int f,Pixel p,U owner,Frame out){
            Pick prior{};
            if(!cold)prior=image.selected(i,f);
            out.selected=openings.solve(w,p,f,owner,cold?nullptr:&prior,&audit.queried);
            image.put(i,f,out);
        };
        size_t hits=0,reads=0,peakPrior=0,opaque=0,compared=0;
        const auto peakNew=now.scan(path,[&](size_t i,const Site& s,Slice encoded){
            uint16_t bits=0xffff;
            if(!cold){
                auto prev=source.body(i);
                if(prev.size()==encoded.size()){
                    compared+=prev.size();
                    if(std::equal(prev.begin(),prev.end(),encoded.begin())){++hits;return;}
                }
                auto old=source.at(i);
                ++reads;
                size_t edges=0;
                for(auto& rec:old.steps)edges+=heap(rec.edges);
                peakPrior=std::max(peakPrior,edges);
                bits=difference(old,s);
                if(!bits)return;
                audit.index.push_back(i);audit.masks.push_back(bits);
            }
            for(int f=0;f<2;++f)if(bits&(255u<<(8*f))){
                auto data=s.steps.data()+8*f;
                if(std::all_of(data,data+8,[](auto& r){return r.raw[3]==0x3c00;})){
                    // Even on a fully opaque endpoint use the real ordered
                    // reducer including changed point words and run breaks.
                    ink::Runs stream;
                    for(int j=0;j<8;++j)stream.add(decode(data[j].raw).screen,Light{},work.cost.runs);
                    Frame out{};
                    out.codes=stream.finish(work.cost.runs);
                    out.linear={stream.closedBase,stream.closedEdit};
                    put(i,f,pixel(i),data[0].owner,out);
                    ++opaque;++work.frames;work.opaque+=8;
                }else mixed[f].add(i,data);
            }
        });
        check(cold||(!audit.index.empty()&&hits+reads==count),"vacuous sheet revision");
        cout<<"sheetScan "<<label<<" sameBodies="<<hits<<" equalLengthComparedLimit="<<compared
            <<" decodedPrior="<<reads<<" completeOpaque="<<opaque
            <<" pending="<<mixed[0].keys.size()+mixed[1].keys.size()
            <<" oldAndNewPages="<<source.held()+now.held()
            <<" siteCapacityBound="<<(cold?1:2)*sizeof(Site)+peakPrior+peakNew
            <<" mixedCapacity="<<mixed[0].bytes()+mixed[1].bytes()
            <<" mixedWords="<<mixed[0].words.size()+mixed[1].words.size()
            <<" mixedCuts="<<mixed[0].ranges.size()+mixed[1].ranges.size()
            <<" mixedFans="<<mixed[0].fans.size()+mixed[1].fans.size()<<'\n';
        source=std::move(now);
        for(int f=0;f<2;++f){
            auto& batch=mixed[f];
            play(w,batch,nullptr,work,[&](size_t k,int f,Pixel p,U owner,Frame out){
                put(batch.keys.at(k).site,f,p,owner,out);
            },f,f+1);
        }
        work.print(label);openings.print(label,work.frames);
        image.print(label);
        cout<<"sheetSeal "<<label<<" sourceBytes="<<source.held()<<" pictureBytes="<<image.bytes()
            <<" totalBytes="<<bytes()<<std::endl;
    }
};
} // namespace room::chain::sheet

int main(int argc,char** argv)try{
    using namespace room::chain;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    cout<<std::setprecision(15);
    room::check(argc==6,"expected COLD SUB1 SUB2 FRESH1 FRESH2");
    for(int i=1;i<=5;++i)for(int j=1;j<i;++j)
        room::check(!std::filesystem::equivalent(argv[i],argv[j]),"aliased replacement or reference");
    const room::World w(std::cin);
    Audit a,b,c;
    sheet::State state;
    state.advance(w,"A",argv[1],a);
    state.advance(w,"B",argv[2],b);
    const auto saved=state;
    state.advance(w,"C",argv[3],c);
    cout<<"sheetAuditOnly snapshotB="<<saved.bytes()
        <<" masksB="<<b.maskBytes()<<" masksC="<<c.maskBytes()<<std::endl;
    verify(w,argv[1],argv[4],argv[5],saved,state,a,b,c);
    cout<<"PASS sheet\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL sheet: "<<e.what()<<'\n';
    return 1;
}
