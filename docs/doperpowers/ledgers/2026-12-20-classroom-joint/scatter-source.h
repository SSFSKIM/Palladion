#pragma once
// Private 16,200-site paired Screen trial after compact.h. This is
// one transient playback batch, not another persistent patch receiver.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace room::scatter {
class Source {
    using U=std::uint32_t;
    using H=std::uint16_t;
    using Byte=std::uint8_t;
    using Raw=std::array<H,8>;
    static constexpr U population=16200,pageBits=14,pageSize=1u<<pageBits;
    static constexpr U addressMask=(1u<<21)-1,label0=1u<<21,label1=1u<<22,wide=1u<<23;
    static constexpr size_t limit=64u<<20;
    static constexpr U bodyShift=24,slotShift=50;
    static_assert(wide<(1u<<bodyShift)&&limit==(1u<<(slotShift-bodyShift))&&
                  population<=(1u<<(64-slotShift)));
    static_assert(pqbeam::tape::positions<=addressMask+1&&sizeof(Raw)==16);
    static_assert(sizeof(boundary::Edge)==5*sizeof(double));

    // From low to high: x*1080+y (21), flags (3), paged body (26),
    // original slot (14). Keep visibility beside the raw transitions
    // without growing the directory or conflating it with damage.
    struct Entry {
        std::uint64_t location;
        H bits,raw,visible,hard;
        U slot()const{return U(location>>slotShift);}
        U key()const{return U(location)&addressMask;}
        U labels()const{return U(bool(location&label0))+U(bool(location&label1));}
        U stride()const{return location&wide?16:9;}
        U directory()const{return labels()*4+std::popcount(raw)*stride();}
    };
    static_assert(sizeof(Entry)==16);
    std::vector<Entry> index;

    // Keep a site contiguous even when it needs a dedicated large
    // page. Page-relative references survive directory relocations.
    struct Page {std::unique_ptr<Byte[]> data;size_t capacity,used;};
    std::vector<Page> pages;
    size_t capacity=0,payload=0,growth=0,overlap=0,borrowed=0,decodedPeak=0;
    size_t starts=0,activeHalves=0,changes=0,tapChecks=0,updates=0,full=0;
    size_t lists=0,fans=0,compares=0;
    bool coldInput=false,loaded=false,streamed=false;
    struct Access {
        size_t pixels=0,slots=0,active=0,owners=0,ownerBytes=0;
        size_t visibility=0,starts=0;
        size_t reads=0,implicit=0,rawBytes=0,hard=0,edges=0,lists=0,fans=0,endBytes=0,peak=0;
    };
    mutable Access access;

    static void frame(int f){check(f==0||f==1,"scatter frame");}
    static U bit(int f,int j){
        frame(f);check(j>=0&&j<8,"scatter sample");
        return 1u<<(8*f+j);
    }
    const Entry& item(size_t i)const{
        check(i<index.size(),"scatter site");
        return index[i];
    }
    const Byte* body(const Entry& e)const{
        const U offset=U(e.location>>bodyShift)&(limit-1);
        return pages[offset>>pageBits].data.get()+(offset&(pageSize-1));
    }
    template<class T> static T load(const Byte* src){
        T v;
        std::memcpy(&v,src,sizeof(v));
        return v;
    }
    Byte* allocate(Entry& e,size_t n){
        if(pages.empty()||pages.back().capacity-pages.back().used<n){
            const size_t cap=std::max<size_t>(n,pageSize);
            check(cap<=limit-capacity,"scatter page budget");
            if(pages.size()==pages.capacity()){
                const auto old=pages.capacity()*sizeof(Page);
                growth+=old;overlap=std::max(overlap,old);
            }
            pages.push_back({std::make_unique_for_overwrite<Byte[]>(cap),cap,0});
            capacity+=cap;
        }
        auto& p=pages.back();
        // Even dedicated oversize pages charge at least pageSize.
        check(p.used<pageSize&&pages.size()<=limit/pageSize,"scatter page address");
        const auto offset=((pages.size()-1)<<pageBits)|p.used;
        e.location|=std::uint64_t(offset)<<bodyShift;
        auto* dst=p.data.get()+p.used;
        p.used+=n;
        payload+=n;
        return dst;
    }

    void begin(size_t n,bool cold){
        check(!loaded&&n<=population,"scatter batch domain");
        loaded=true;coldInput=cold;
        index.reserve(n);
    }
    void append(const pqbeam::Site& s,size_t slot,H bits){
        const U key=pqbeam::repair::key(s);
        check(slot<population&&bits&&(index.empty()||
              (slot>index.back().slot()&&key>index.back().key())),
              "scatter source order");
        Entry e{key|(std::uint64_t(slot)<<slotShift),bits,0,0,0};
        changes+=std::popcount(bits);
        activeHalves+=bool(bits&255)+bool(bits>>8);
        const U a=s.steps[0].owner,b=s.steps[8].owner;
        if(a)e.location|=label0;
        if(b!=a)e.location|=label1; // includes an explicit second-frame clear
        starts+=e.labels();
        size_t edgeCount=0,edgeHeap=0;
        const Raw blank{};
        for(U k=0;k<16;++k){
            const auto& r=s.steps[k];
            ++compares;
            if(r.raw!=(k?s.steps[k-1].raw:blank)){
                e.raw|=H(1u<<k);
                // Full half words on any nonbinary tap, even minus zero.
                if(!(e.location&wide))for(U l=4;l<8;++l){
                    ++tapChecks;
                    if(r.raw[l]!=0&&r.raw[l]!=0x3c00){e.location|=wide;break;}
                }
            }
            // Zero and Constant share a tag only after ruling out visible Zero.
            const double alpha=double(std::bit_cast<_Float16>(r.raw[3]));
            const bool opaque=alpha==1;
            check(alpha>=0&&alpha<=1&&(opaque||r.type!=pqbeam::Type::Zero),"scatter source alpha");
            e.visible|=H(U(!opaque)<<k);
            check(r.type<=pqbeam::Type::Boundary&&
                  (r.type==pqbeam::Type::Boundary)==!r.edges.empty(),"scatter transmission");
            if(r.type==pqbeam::Type::Boundary)e.hard|=H(1u<<k);
            edgeCount+=r.edges.size();
            edgeHeap+=r.edges.capacity()*sizeof(pqbeam::Edge);
        }
        if(coldInput)decodedPeak=std::max(decodedPeak,sizeof(s)+edgeHeap);
        else if(!streamed)borrowed+=edgeHeap;
        check(edgeCount<=limit/sizeof(boundary::Edge),"scatter edge budget");
        const U runs=std::popcount(e.raw),groups=std::popcount(e.hard);
        updates+=runs;
        full+=(e.location&wide)?runs:0;
        lists+=groups;fans+=edgeCount;
        const size_t n=e.directory()+4*groups+edgeCount*sizeof(boundary::Edge);
        if(n){
            auto* dst=allocate(e,n);
            auto* out=dst;
            auto put=[&](const auto& v){
                std::memcpy(out,&v,sizeof(v));out+=sizeof(v);
            };
            if(e.location&label0)put(a);
            if(e.location&label1)put(b);
            for(U mask=e.raw;mask;mask&=mask-1){
                const auto& words=s.steps[std::countr_zero(mask)].raw;
                if(e.location&wide)put(words);
                else{
                    std::memcpy(out,words.data(),8);out+=8;
                    Byte taps=0;
                    for(U l=0;l<4;++l)if(words[4+l])taps|=Byte(1u<<l);
                    put(taps);
                }
            }
            // Cumulative ends in boundary rank order. Plain binary64
            // edges: no second fan decoder or stored vector per step.
            U end=0;
            for(U mask=e.hard;mask;mask&=mask-1){
                end+=U(s.steps[std::countr_zero(mask)].edges.size());
                put(end);
            }
            for(U mask=e.hard;mask;mask&=mask-1)
                for(const auto& x:s.steps[std::countr_zero(mask)].edges)
                    put(boundary::Edge{{x.a.x,x.a.y},{x.b.x,x.b.y},x.weight});
            check(size_t(out-dst)==n,"scatter payload extent");
        }
        index.push_back(e);
    }

public:
    // Store::applyStaged owns this empty batch until patch validation
    // finishes. Neither the borrowed site nor its edge vectors survive.
    void reserve(size_t bound){
        begin(bound,false);
        streamed=true;
    }
    void put(const pqbeam::Site& site,size_t pos,H bits){
        check(streamed&&index.size()<index.capacity(),"unreserved scatter append");
        append(site,pos,bits);
    }
    void cold(const pqbeam::Store& store){
        begin(store.size(),true);
        // Exactly one Store lookup per address. The returned Site and
        // all its edge vectors die at this full expression.
        for(size_t i=0;i<store.size();++i)append(store.at(i),i,0xffff);
    }
    void edit(const pqbeam::Delta& d){
        const size_t n=d.changed.size();
        check(d.index.size()==n&&d.bits.size()==n,"scatter delta extent");
        begin(n,false);
        borrowed=sizeof(d)+d.changed.capacity()*sizeof(pqbeam::Site)+
                 d.index.capacity()*sizeof(size_t)+d.bits.capacity()*sizeof(H);
        for(size_t i=0;i<n;++i)append(d.changed[i],d.index[i],d.bits[i]);
    }

    size_t size()const{return index.size();}
    size_t bytes()const{
        return sizeof(*this)+index.capacity()*sizeof(Entry)+pages.capacity()*sizeof(Page)+capacity;
    }
    Pixel pixel(size_t i)const{
        ++access.pixels;
        const auto key=item(i).key();
        return {int(key/1080),int(key%1080)};
    }
    size_t slot(size_t i)const{++access.slots;return item(i).slot();}
    H auditBits(size_t i)const{return item(i).bits;}
    bool active(size_t i,int f)const{
        frame(f);++access.active;
        return item(i).bits&(255u<<(8*f));
    }
    // Both masks describe the current eight samples, including an
    // inactive half. Neither query needs a page or a decoded tuple.
    unsigned visibleMask(size_t i,int f)const{
        frame(f);++access.visibility;
        return (item(i).visible>>(8*f))&255u;
    }
    unsigned rawStarts(size_t i,int f)const{
        frame(f);++access.starts;
        // Raw changes are bitwise, not State::operator==. The stored
        // history spans both frames; force a local start only here so
        // read(i,1,0) still ranks a hold against the preceding frame.
        return ((item(i).raw>>(8*f))&255u)|1u;
    }
    U owner(size_t i,int f)const{
        frame(f);++access.owners;
        const auto& e=item(i);
        const bool second=f&&(e.location&label1);
        if(!second&&!(e.location&label0))return 0;
        access.ownerBytes+=4;
        return load<U>(body(e)+(second&&(e.location&label0)?4:0));
    }
    joint::Input read(size_t i,int f,int j)const{
        const auto& e=item(i);
        const U through=e.raw&((bit(f,j)<<1)-1);
        ++access.reads;
        Raw words{};
        if(through){
            const U rank=std::popcount(through)-1;
            const auto* src=body(e)+4*e.labels()+rank*e.stride();
            access.rawBytes+=e.stride();
            if(e.location&wide)words=load<Raw>(src);
            else{
                std::memcpy(words.data(),src,8);
                for(U l=0;l<4;++l)words[4+l]=(src[8]&(1u<<l))?0x3c00:0;
            }
        }else ++access.implicit;
        auto h=[&](int k){return double(std::bit_cast<_Float16>(words[k]));};
        return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},{0,0,-1},0,false};
    }
    bool hard(size_t i,int f,int j)const{
        ++access.hard;
        return item(i).hard&bit(f,j);
    }
    boundary::Edges edges(size_t i,int f,int j)const{
        ++access.edges;
        const auto& e=item(i);
        const auto b=bit(f,j);
        if(!(e.hard&b))return {};
        const U rank=std::popcount(e.hard&(b-1));
        const Byte* ends=body(e)+e.directory();
        access.endBytes+=rank?8:4;
        const U first=rank?load<U>(ends+4*(rank-1)):0;
        const U end=load<U>(ends+4*rank);
        const Byte* data=ends+4*std::popcount(e.hard);
        boundary::Edges out;
        out.reserve(end-first);
        for(U k=first;k<end;++k)
            out.push_back(load<boundary::Edge>(data+k*sizeof(boundary::Edge)));
        ++access.lists;access.fans+=out.size();
        access.peak=std::max(access.peak,out.capacity()*sizeof(boundary::Edge));
        return out;
    }
    void print(const char* label)const{
        const size_t raw=9*(updates-full)+16*full;
        // The active Store::at decoder and append scratch do not
        // overlap; charge both here as a conservative upper bound.
        // Pages count requested bytes, not allocator overhead.
        const size_t scratch=sizeof(Entry)+sizeof(Raw)+sizeof(boundary::Edge)+
            (coldInput?sizeof(pqbeam::tape::Reader)+sizeof(pqbeam::tape::Fans)+
                       sizeof(pqbeam::tape::Words):0);
        check(loaded&&compares==16*size()&&
              payload==4*starts+raw+4*lists+fans*sizeof(boundary::Edge),"scatter source accounting");
        std::cout<<"scatterSource stage="<<label<<" sites="<<size()<<" endpoints="<<activeHalves
                 <<" records="<<compares<<" changeBits="<<changes<<" storeLookups="<<(coldInput?size():0)
                 <<" rawCompares="<<compares<<" tapTests="<<tapChecks<<" rawChanges="<<updates
                 <<" literalChanges="<<full<<" raw_B="<<raw<<" opening_B="<<4*starts
                 <<" lists="<<lists<<" fans="<<fans<<" ends_B="<<4*lists
                 <<" edges_B="<<fans*sizeof(boundary::Edge)<<" payload_B="<<payload
                 <<" directory_B="<<index.capacity()*sizeof(Entry)<<" pages="<<pages.size()
                 <<" pageHeaders_B="<<pages.capacity()*sizeof(Page)<<" slack_B="<<capacity-payload
                 <<" headerGrowth_B="<<growth<<" streamed="<<streamed<<" batch_B="<<bytes()
                 <<" decodedSitePeak_B="<<decodedPeak<<" namedScratch_B="<<scratch
                 <<" buildBound_B="<<bytes()+overlap+decodedPeak+scratch
                 <<" borrowedDelta_B="<<borrowed<<" withDeltaBound_B="<<bytes()+overlap+decodedPeak+scratch+borrowed<<'\n';
        const auto& a=access;
        // Both halfword capacities are included in directory_B. The
        // raw comparison and opacity test already serve staging; masks
        // require no second pass. Besides routing, read() ranks raw
        // even for implicit clear; each returned Edge list's directory
        // counts raw transitions once to locate the ends after the tuples.
        const auto routing=(a.visibility+a.starts)*sizeof(H);
        const auto ranking=(a.reads+a.lists)*sizeof(H);
        std::cout<<"scatterSourceMasks stage="<<label<<" sites="<<size()
                 <<" reusedAlphaTests="<<compares<<" reusedRawCompares="<<compares
                 <<" visibilityPacks="<<compares
                 <<" maskWrite_B="<<2*sizeof(H)*size()
                 <<" maskCapacity_B="<<2*sizeof(H)*index.capacity()
                 <<" visibleCalls="<<a.visibility<<" rawStartsCalls="<<a.starts
                 <<" routingMaskRead_B="<<routing<<" rawRankRead_B="<<ranking
                 <<" maskRead_B="<<routing+ranking<<'\n';
        std::cout<<"scatterSourceRead stage="<<label<<" pixels="<<a.pixels<<" slots="<<a.slots
                 <<" active="<<a.active<<" openings="<<a.owners<<" reads="<<a.reads
                 <<" implicit="<<a.implicit<<" hard="<<a.hard<<" edgeRequests="<<a.edges
                 <<" lists="<<a.lists<<" fans="<<a.fans<<" raw_B="<<a.rawBytes
                 <<" opening_B="<<a.ownerBytes<<" ends_B="<<a.endBytes
                 <<" edgeCopy_B="<<a.fans*sizeof(boundary::Edge)
                 <<" returnedEdgePeak_B="<<a.peak<<'\n';
    }
};

// No file or receiver oracle. Vary endpoints independently and
// compare against Pair, including inactive halves and hidden fans.
inline void sourceControls(){
    pqbeam::Delta d;
    d.index={0,17,512,16199};
    d.bits={1,0x8000,0x0180,0xffff};
    d.changed.resize(4);
    d.changed[1].y=1079;
    d.changed[2].x=1;
    d.changed[3].x=1919;d.changed[3].y=1079;
    auto& a=d.changed[1].steps;
    a[0].owner=UINT32_MAX; a[8].owner=0;
    a[1].raw[3]=0x3bff; // visible even one half step below opaque
    a[2].raw[3]=a[3].raw[3]=0x3c00; // inactive half, still classified
    a[4].raw[3]=0x8000;
    a[7].raw={1,0x8000,0,0x3800,0,0x3c00,0x3c00,0};
    a[8].raw=a[7].raw; // frame starts on the preceding hold
    a[10].owner=99; // no packed change and not an opening
    a[15].raw[7]=0x3c00;
    auto& b=d.changed[2].steps;
    for(auto& r:b)r.raw={0,0,0,0x3c00,0x3c00,0,0x3c00,0};
    b[0].owner=b[8].owner=7;
    b[1].type=pqbeam::Type::Zero; // opaque: no transmission is needed
    b[10].raw[0]=0x8000; // raw transitions even if State compares equal
    b[13].raw[7]=0x3c00; // tap-only split and return
    // Same raw words at three slots, different fan sequences.
    const pqbeam::Edge fan{{1,-0.},{1,1},.5};
    const pqbeam::Edge other{{1,1},{0,1},-.125};
    for(int j:{0,7,15}){
        b[j].type=pqbeam::Type::Boundary;
        b[j].edges={fan,other};
    }
    b[7].edges[0].a.y=0.;
    std::swap(b[15].edges[0],b[15].edges[1]);
    auto& z=d.changed.back().steps;
    z[8].owner=UINT32_MAX;
    for(int k=0;k<16;++k)z[k].raw[5]=uint16_t(k+1);
    z[15].raw[7]=0x8000;
    z[15].raw[3]=0x3c00;
    z[8].type=pqbeam::Type::Boundary;
    z[8].edges.assign(500,fan); // crosses the normal page limit

    Source sample;
    sample.edit(d);
    const auto bits=d.bits;
    const auto slots=d.index;
    beam::Pair expected(std::vector<pqbeam::Site>(d.changed),200);
    d={};
    check(sample.size()==4,"scatter site count");
    // Low byte first. Neither owner changes nor hidden fan transitions
    // are raw starts. In particular b[8] must reopen b[0], not clear it.
    constexpr unsigned visible[]={0xffff,0xfff3,0,0x7fff};
    constexpr unsigned starts[]={0x0101,0x83b7,0x6d01,0xffff};
    for(size_t i=0;i<sample.size();++i){
        check(sample.slot(i)==slots[i]&&sample.pixel(i)==expected.sites[i],"scatter address");
        check(sample.auditBits(i)==bits[i],"scatter sample mask");
        for(int f=0;f<2;++f){
            check(sample.active(i,f)==bool(bits[i]&(255u<<(8*f)))&&
                  sample.owner(i,f)==expected.step(i,f,0).owner,"scatter opening or endpoint");
            check(sample.visibleMask(i,f)==((visible[i]>>(8*f))&255),"scatter visible mask");
            const auto mask=sample.rawStarts(i,f);
            check(mask==((starts[i]>>(8*f))&255),"scatter raw starts");
            ink::State held{};
            for(int j=0;j<8;++j){
                const auto x=sample.read(i,f,j),y=expected.read(i,f,j);
                if(mask&(1u<<j))held=x.screen;
                check(revision::same(held.o,y.screen.o)&&revision::same(held.a,y.screen.a),
                      "scatter held colour");
                for(int t=0;t<4;++t)check(revision::same(held.b[t],y.screen.b[t]),"scatter held tap");
                check(revision::same(x.screen.o,y.screen.o)&&revision::same(x.screen.a,y.screen.a)&&
                      !x.cut&&x.opacity==0&&x.line.x==0&&x.line.y==0&&x.line.b==-1,"scatter colour");
                for(int t=0;t<4;++t)check(revision::same(x.screen.b[t],y.screen.b[t]),"scatter tap");
                auto edges=sample.edges(i,f,j),ref=expected.edges(i,f,j);
                check(sample.hard(i,f,j)==!ref.empty()&&edges.size()==ref.size(),"scatter edge extent");
                for(size_t k=0;k<edges.size();++k)
                    check(std::bit_cast<pqbeam::tape::Words>(edges[k])==
                          std::bit_cast<pqbeam::tape::Words>(ref[k]),"scatter changed fan");
            }
        }
    }
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid scatter source accepted");
    };
    reject([&]{sample.read(0,0,8);});
    reject([&]{sample.visibleMask(4,0);});
    reject([&]{sample.visibleMask(0,-1);});
    reject([&]{sample.rawStarts(4,1);});
    reject([&]{sample.rawStarts(0,2);});
    reject([&]{sample.owner(0,-1);});
    reject([&]{sample.pixel(4);});
    reject([&]{sample.edit(d);});
    d.changed.resize(2); d.changed[1].y=1;
    d.index={1,1}; d.bits={1,2};
    reject([&]{Source t;t.edit(d);});
    d.index={1,2}; d.bits.back()=0;
    reject([&]{Source t;t.edit(d);});
    d.bits.back()=2; d.changed[1].y=0;
    reject([&]{Source t;t.edit(d);});
    d.changed[1].y=1;
    auto& r=d.changed[1].steps[15]; // unchanged raw words, inactive half
    r.type=pqbeam::Type::Zero;
    reject([&]{Source t;t.edit(d);});
    r.raw[3]=0x3bff; // last half below opaque
    reject([&]{Source t;t.edit(d);});
    r.type=pqbeam::Type::Constant;
    for(auto alpha:{0x8001,0x3c01,0x7c00,0x7e00}){ // negative, above one, infinity, NaN
        r.raw[3]=uint16_t(alpha);
        reject([&]{Source t;t.edit(d);});
    }
    Source empty;
    empty.reserve(1);
    empty.put(pqbeam::Site{},16199,1);
    check(empty.slot(0)==16199&&empty.visibleMask(0,1)==255&&empty.rawStarts(0,1)==1,
          "scatter streamed empty body");
    std::cout<<"scatterSourceControls address=1 endpoint=1 zero=1 alpha=1 taps=1 literal=1"
             <<" visible=1 rawStarts=1 crossHold=1 inactive=1"
             <<" signed=1 hidden=1 page=1 mask=1 order=1 exact=1\n";
}
} // namespace room::scatter
