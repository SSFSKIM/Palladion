// Private direct Screen packet. Included after the pqbeam types.
// Only the sorted positions depend on other sites. Within each site
// stock fields, owner and transmission have independent predictors.
#pragma once
#include <bit>
#include <span>

namespace pqbeam {
namespace tape {
using U=uint32_t;
using Bits=uint64_t;
using Words=std::array<Bits,5>;
constexpr Bits one=0x3ff0000000000000ull,sign=Bits{1}<<63;
static_assert(sizeof(Edge)==sizeof(Words));
constexpr U positions=1920*1080;

struct Cost {
    size_t address=0,stock=0,owners=0,tags=0,geometry=0;
    size_t rawUpdates=0,ownerUpdates=0,zero=0,constant=0,boundary=0;
    size_t fans=0,copied=0,groups=0,literals=0,refs=0,tests=0,compares=0;
    size_t peakSite=0,moved=0,allocated=0;
    void report(bool sending,size_t n,size_t bytes,size_t scratch) const {
        demand(4+n+address+stock+owners+tags+geometry==bytes);
        demand(zero+constant+boundary==16*n);
        std::cout<<(sending?"beamEncode":"beamDecode")<<" sites="<<n<<" bytes="<<bytes
                 <<" count_B=4 address_B="<<address<<" modes_B="<<n
                 <<" raw_B="<<stock<<" owner_B="<<owners<<" tags_B="<<tags
                 <<" geometry_B="<<geometry<<" stock_literal_B="<<n*16*20
                 <<" fan_literal_B="<<fans*sizeof(Edge)
                 <<" raw_updates="<<rawUpdates<<" owner_updates="<<ownerUpdates
                 <<" zero="<<zero<<" constant="<<constant<<" boundary="<<boundary
                 <<" fan_lists="<<groups<<" fans="<<fans<<" copied_fans="<<copied
                 <<" double_literals="<<literals<<" refs="<<refs<<" lookup_tests="<<tests
                 <<" fan_comparisons="<<compares<<" largest_site_B="<<peakSite
                 <<" scratch_B="<<scratch<<" growth_copy_B="<<moved
                 <<" output_peak_B="<<allocated<<'\n';
    }
};

struct Writer {
    std::vector<uint8_t> out;
    Cost cost;
    void put(Bits word,U len){
        for(U i=0;i<len;++i){
            if(out.size()==out.capacity()){
                const auto old=out.capacity();
                cost.moved+=out.size();
                out.reserve(std::max<size_t>(16,old*2));
                cost.allocated=std::max(cost.allocated,old+out.capacity());
            }
            out.push_back(uint8_t(word>>(8*i)));
        }
    }
    void var(U n){
        while(n>=128){put((n&127)|128,1);n>>=7;}
        put(n,1);
    }
};
struct Reader {
    std::span<const uint8_t> data;
    Cost cost;
    Bits get(U len){
        demand(data.size()>=len);
        Bits v=0;
        for(U i=0;i<len;++i)v|=Bits(data[i])<<(8*i);
        data=data.subspan(len);
        return v;
    }
    U var(){
        U n=0;
        for(U shift=0;;shift+=7){
            const U byte=U(get(1));
            demand(shift<28 || byte<16);
            n|=(byte&127)<<shift;
            if(byte<128)return n;
        }
    }
};

// One 16-bit token per fan. The five 3-bit fields select +0, +1,
// raw 64 bits or one of five recent literals. Weight sign is separate.
// Coordinate -0 is a literal. Tables reset at the next address.
struct Recent {
    std::array<Bits,5> table{};
    size_t writes=0;
    void add(Bits x){table[writes++%5]=x;}
    U code(Bits x,Cost& w){
        if(x==0)return 0;
        if(x==one)return 1;
        for(U i=0;i<5&&i<writes;++i){
            ++w.tests;
            if(x==table[i]){++w.refs;return 3+i;}
        }
        add(x);++w.literals;
        return 2;
    }
    Bits value(U code,Reader& r){
        if(code<2)return code?one:0;
        if(code==2){
            const Bits v=r.get(8);
            add(v);++r.cost.literals;
            return v;
        }
        demand(code-3<writes);
        ++r.cost.refs;
        return table[code-3];
    }
};
struct Fans {
    Recent coordinates,levels;
    void send(const Edge& edge,Writer& w){
        Words v=std::bit_cast<Words>(edge);
        U token=(v[4]&sign)?0x8000:0;
        v[4]&=~sign;
        for(U i=0;i<5;++i)
            token|=(i<4?coordinates:levels).code(v[i],w.cost)<<(3*i);
        w.put(token,2);
        for(U i=0;i<5;++i)if(((token>>(3*i))&7)==2)w.put(v[i],8);
    }
    Edge read(Reader& r){
        const U token=U(r.get(2));
        Words v;
        for(U i=0;i<5;++i)
            v[i]=(i<4?coordinates:levels).value((token>>(3*i))&7,r);
        if(token&0x8000)v[4]|=sign;
        return std::bit_cast<Edge>(v);
    }
};

// Raw and owner modes: all zero; one update at opening; explicit
// update mask; literal channel. Field changes preserve half-word bits,
// even if only one point record changed at an otherwise equal pose.
inline U mode(U mask,U price,U literal){
    if(!mask)return 0;
    if(price+(mask==1?0:2)>=literal)return 3;
    return mask==1?1:2;
}
inline U updates(Reader& r,U mode){
    if(mode==2)return U(r.get(2));
    return mode==3?0xffff:mode;
}
inline bool equal(const std::vector<Edge>& a,const std::vector<Edge>& b,Cost& w){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i){
        ++w.compares;
        if(std::bit_cast<Words>(a[i])!=std::bit_cast<Words>(b[i]))return false;
    }
    return true;
}
struct Plan {
    std::array<uint8_t,16> fields{};
    U raw=0,owner=0,types=0,payload=0;
    explicit Plan(const Site& s,Cost& w){
        const Record* previous=nullptr;
        for(U k=0;k<16;++k){
            const auto& r=s.steps[k];
            for(U j=0;j<8;++j)if(r.raw[j]!=(k?s.steps[k-1].raw[j]:0))
                fields[k]|=1u<<j;
            if(fields[k]){
                raw|=1u<<k;
                payload+=1+2*std::popcount(fields[k]);
            }
            if(r.owner!=(k?s.steps[k-1].owner:0))owner|=1u<<k;
            U tag=U(r.type);
            if(r.type==Type::Boundary){
                if(previous&&equal(previous->edges,r.edges,w))tag=3;
                previous=&r;
            }
            types|=tag<<(2*k);
        }
    }
};
// Tag 3 means repeat the most recent boundary *at this site*, even
// across a zero or constant. No Y5 or owner change ever selects it.
inline constexpr U repeated[3]={0,0x55555555u,0xfffffffeu};
inline void countType(Cost& w,U tag,size_t n){
    w.zero+=tag==0;w.constant+=tag==1;w.boundary+=tag>=2;
    w.groups+=tag==2;w.fans+=n;
    if(tag==3)w.copied+=n;
}

// Predictors are local to one address. The resident receiver can
// index and replace these same bodies without re-encoding a suffix.
inline void writeBody(Writer& w,const Site& s){
    auto& c=w.cost;
    Plan plan(s,c);
    const U raw=mode(plan.raw,plan.payload,256);
    const U owner=mode(plan.owner,4*std::popcount(plan.owner),64);
    U type=0;
    while(type<3 && repeated[type]!=plan.types)++type;
    w.put(raw|(owner<<2)|(type<<4),1);
    size_t at=w.out.size();
    if(raw==2)w.put(plan.raw,2);
    for(U k=0;k<16;++k)if(raw==3||(plan.raw&(1u<<k))){
        ++c.rawUpdates;
        const U mask=raw==3?255:plan.fields[k];
        if(raw!=3)w.put(mask,1);
        for(U j=0;j<8;++j)if(mask&(1u<<j))w.put(s.steps[k].raw[j],2);
    }
    c.stock+=w.out.size()-at;
    at=w.out.size();
    if(owner==2)w.put(plan.owner,2);
    for(U k=0;k<16;++k)if(owner==3||(plan.owner&(1u<<k))){
        ++c.ownerUpdates;
        w.put(s.steps[k].owner,4);
    }
    c.owners+=w.out.size()-at;
    if(type==3){w.put(plan.types,4);c.tags+=4;}
    at=w.out.size();
    Fans fans;
    for(U k=0;k<16;++k){
        const U tag=(plan.types>>(2*k))&3;
        const auto& edges=s.steps[k].edges;
        countType(c,tag,edges.size());
        if(tag!=2)continue;
        demand(edges.size()<=UINT32_MAX);
        w.var(U(edges.size()));
        for(const auto& e:edges)fans.send(e,w);
    }
    c.geometry+=w.out.size()-at;
}
inline void readBody(Reader& r,Site& s,U flags){
    auto& c=r.cost;
    demand(flags<64);
    const U raw=flags&3,owner=(flags>>2)&3,type=flags>>4;
    size_t at=r.data.size();
    const U changes=updates(r,raw);
    for(U k=0;k<16;++k){
        auto& record=s.steps[k];
        if(k)record.raw=s.steps[k-1].raw;
        if(!(changes&(1u<<k)))continue;
        ++c.rawUpdates;
        const U fields=raw==3?255:U(r.get(1));
        demand(fields!=0);
        for(U j=0;j<8;++j)if(fields&(1u<<j))record.raw[j]=uint16_t(r.get(2));
    }
    c.stock+=at-r.data.size();
    at=r.data.size();
    const U labels=updates(r,owner);
    U current=0;
    for(U k=0;k<16;++k){
        if(labels&(1u<<k)){current=U(r.get(4));++c.ownerUpdates;}
        s.steps[k].owner=current;
    }
    c.owners+=at-r.data.size();
    const U types=type<3?repeated[type]:U(r.get(4));
    if(type==3)c.tags+=4;
    at=r.data.size();
    Fans fans;
    const Record* previous=nullptr;
    for(U k=0;k<16;++k){
        auto& record=s.steps[k];
        const U tag=(types>>(2*k))&3;
        record.type=tag==3?Type::Boundary:Type(tag);
        if(tag==2){
            const U count=r.var();
            demand(count&&count<=r.data.size()/2);
            record.edges.reserve(count);
            for(U j=0;j<count;++j)record.edges.push_back(fans.read(r));
            previous=&record;
        }else if(tag==3){
            demand(previous!=nullptr);
            record.edges=previous->edges;
        }
        c.allocated+=record.edges.capacity()*sizeof(Edge);
        countType(c,tag,record.edges.size());
    }
    c.geometry+=at-r.data.size();
}
} // namespace tape

inline std::vector<uint8_t> encode(const std::vector<Site>& all){
    using namespace tape;
    demand(!all.empty()&&all.size()<=16200);
    verify(all);
    Writer w;
    auto& c=w.cost;
    w.out.reserve(16*all.size());
    c.allocated=w.out.capacity();
    w.put(all.size(),4);
    U next=0;
    for(const auto& s:all){
        const size_t start=w.out.size();
        const U index=U(1080*s.x+s.y);
        demand(index>=next&&index<positions);
        w.var(index-next);next=index+1;
        c.address+=w.out.size()-start;
        writeBody(w,s);
        c.peakSite=std::max(c.peakSite,w.out.size()-start);
    }
    c.report(true,all.size(),w.out.size(),sizeof(w)+sizeof(Plan)+sizeof(Fans)+sizeof(Words));
    return std::move(w.out);
}

inline std::vector<Site> decode(std::span<const uint8_t> bytes){
    using namespace tape;
    Reader r{bytes,{}};
    auto& c=r.cost;
    const U n=U(r.get(4));
    demand(n&&n<=16200);
    std::vector<Site> all(n);
    c.allocated=all.capacity()*sizeof(Site);
    U next=0;
    for(auto& s:all){
        const size_t start=r.data.size();
        const U delta=r.var();
        demand(delta<positions-next);
        const U index=next+delta;
        s.x=int(index/1080);s.y=int(index%1080);next=index+1;
        c.address+=start-r.data.size();
        const U flags=U(r.get(1));
        readBody(r,s,flags);
        c.peakSite=std::max(c.peakSite,start-r.data.size());
    }
    demand(r.data.empty());
    verify(all);
    c.report(false,n,bytes.size(),sizeof(r)+sizeof(Fans)+sizeof(Words));
    return all;
}
} // namespace pqbeam
