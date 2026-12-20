// Private same-host CPU trial. One already-bound packet per invocation.
// Neither picture, previous edit, geometry source nor crop map is input.
// c++ -std=c++20 -O2 beam_spatial.cpp -lzstd -o spatial
#include "../../../pq_shot/beam.h"
#include "beam_patch.h"
#include <zstd.h>
#include <cstring>

namespace pqbeam::spatial {
using Bytes=repair::Bytes;
using View=std::span<const uint8_t>;
using U=uint32_t;
using tape::Reader;
using tape::Writer;

struct Page {
    U first=0; // zero selects BPR1
    std::vector<Site> sites;
    std::vector<uint8_t> present;
    bool has(size_t i,U k)const{return present[i]&(1u<<(k/8));}
    void append(U id,U mask){
        demand(id<tape::positions&&mask&&mask<=3&&sites.size()<16200);
        Site& s=sites.emplace_back();
        s.x=int(id/1080);s.y=int(id%1080);
        present.push_back(uint8_t(mask));
    }
};

Page parse(View input){
    Page p;
    demand(input.size()>=8);
    Header h{};
    if(input.size()>=sizeof(h))std::memcpy(h.data(),input.data(),sizeof(h));
    if(h[0]==signature){
        demand((h[1]==200||h[1]==535)&&h[2]==16200&&h[3]==input.size()-sizeof(h));
        p.first=h[1];
        p.sites=decode(input.subspan(sizeof(h)));
        demand(p.sites.size()==h[2]);
        p.present.assign(h[2],3);
        return p;
    }
    Reader r{input,{}};
    demand(r.get(4)==repair::magic);
    U left[2]={U(r.get(2)),U(r.get(2))},next=0;
    demand(left[0]<=16200&&left[1]<=16200);
    const U bound=std::min(16200u,left[0]+left[1]);
    p.sites.reserve(bound);p.present.reserve(bound);
    while(left[0]||left[1]){
        const U v=r.var(),gap=v>>2,mask=v&3;
        demand(gap<tape::positions-next);
        p.append(next+gap,mask);
        next+=gap+1;
        for(U f=0;f<2;++f)if(mask&(1u<<f)){
            demand(left[f]>0);--left[f];
            repair::readBlock(r,p.sites.back().steps.data()+8*f);
        }
    }
    demand(r.data.empty());
    return p;
}

// The canonical stock encoders are the inverse's final step. Reject
// even a byte difference that decodes to equivalent source records.
Bytes wire(const Page& p){
    if(p.first){
        auto data=encode(p.sites);
        const Header h{signature,p.first,U(p.sites.size()),U(data.size())};
        Bytes out(sizeof(h)+data.size());
        std::memcpy(out.data(),h.data(),sizeof(h));
        std::copy(data.begin(),data.end(),out.begin()+sizeof(h));
        return out;
    }
    repair::Rows rows;
    for(size_t i=0;i<p.sites.size();++i)
        for(U f=0;f<2;++f)if(p.has(i,8*f))rows[f].push_back(p.sites[i]);
    return repair::encodeRows(rows,false);
}

constexpr int level=3;
size_t zstd(const Bytes& b){
    Bytes compressed(ZSTD_compressBound(b.size()));
    const auto n=ZSTD_compress(compressed.data(),compressed.size(),b.data(),b.size(),level);
    demand(!ZSTD_isError(n));
    demand(ZSTD_getFrameContentSize(compressed.data(),n)==b.size());
    Bytes back(b.size());
    demand(ZSTD_decompress(back.data(),back.size(),compressed.data(),n)==b.size()&&back==b);
    return n;
}

// All lanes and their lengths belong to the same independent file.
// Byte planes expose common exponents without quantizing a literal.
enum Lane:U { Address,Mode,Change,Raw,Owner,Geometry,Literal,Count };
constexpr U magic=0x31535042; // BPS1
constexpr size_t header=8+4*Count;
constexpr U width[Count]={1,1,2,2,1,1,8};
using Streams=std::array<Writer,Count>;
struct Bill {
    size_t lengths[Count]{},pred[3]{},exceptions=0,candidates=0,tests=0;
    size_t runs=0,edges=0,capacity=0;
    void report(bool spatial,size_t bytes,size_t compressed)const{
        std::cout<<"spatialWire mode="<<(spatial?"xy":"time")
            <<" total_B="<<bytes<<" zstd_B="<<compressed<<" header_B="<<header
            <<" address_B="<<lengths[Address]<<" modes_B="<<lengths[Mode]
            <<" changes_B="<<lengths[Change]<<" raw_B="<<lengths[Raw]
            <<" owner_B="<<lengths[Owner]<<" geometry_B="<<lengths[Geometry]
            <<" literal_B="<<lengths[Literal]<<" runs="<<runs
            <<" time="<<pred[0]<<" y="<<pred[1]<<" x="<<pred[2]
            <<" exceptions="<<exceptions<<" predictors="<<candidates
            <<" edge_tests="<<tests<<" sent_fans="<<edges
            <<" lane_capacity_B="<<capacity<<" exact=1\n";
    }
};
Bytes join(const Page& p,const Streams& lanes,Bill& b){
    size_t total=header;
    for(U i=0;i<Count;++i){
        b.lengths[i]=lanes[i].out.size();
        demand(b.lengths[i]%width[i]==0&&b.lengths[i]<=UINT32_MAX);
        total+=b.lengths[i];b.capacity+=lanes[i].out.capacity();
    }
    Writer out;
    out.out.reserve(total);
    out.put(magic,4);out.put(p.first,2);out.put(p.sites.size(),2);
    for(auto n:b.lengths)out.put(n,4);
    for(U i=0;i<Count;++i){
        const auto& v=lanes[i].out;
        for(U j=0;j<width[i];++j)
            for(size_t k=j;k<v.size();k+=width[i])out.out.push_back(v[k]);
    }
    demand(out.out.size()==total);
    return std::move(out.out);
}

struct Input {
    std::array<Bytes,Count> storage;
    std::array<Reader,Count> lanes{};
    U first=0,count=0;
    explicit Input(View v){
        Reader r{v,{}};
        demand(r.get(4)==magic);
        first=U(r.get(2));count=U(r.get(2));
        demand(count<=16200&&(!first||((first==200||first==535)&&count==16200)));
        U sizes[Count];
        for(auto& n:sizes)n=U(r.get(4));
        for(U i=0;i<Count;++i){
            const U n=sizes[i];
            demand(n<=r.data.size()&&n%width[i]==0);
            if(width[i]==1)lanes[i].data=r.data.first(n);
            else{
                auto& dst=storage[i];dst.resize(n);
                size_t at=0;
                for(U j=0;j<width[i];++j)
                    for(size_t k=j;k<n;k+=width[i])dst[k]=r.data[at++];
                lanes[i].data=dst;
            }
            r.data=r.data.subspan(n);
        }
        demand(r.data.empty());
    }
};

// An omitted exposure is not zero ink. It provides no prediction
// at all. Mode zero starts against a known blank at each gap.
struct Neighbours {
    std::array<size_t,1080> last{};
    Record blank;
    using Choices=std::array<const Record*,3>;
    Choices get(const Page& p,size_t i,U k)const{
        const auto& s=p.sites[i];
        Choices c{k&&p.has(i,k-1)?&s.steps[k-1]:&blank,nullptr,nullptr};
        if(i&&p.sites[i-1].x==s.x&&p.sites[i-1].y+1==s.y&&p.has(i-1,k))
            c[1]=&p.sites[i-1].steps[k];
        const size_t x=last[s.y];
        if(x&&p.sites[x-1].x+1==s.x&&p.has(x-1,k))c[2]=&p.sites[x-1].steps[k];
        return c;
    }
};

// Low eight bits select exact half-word XORs. Bit 8 changes owner;
// bits 9:10 keep shape, clear to Zero, set Constant, or send a full
// Boundary. Bits 11:12 select the predictor for an exceptional pose.
U difference(const Record& a,const Record& b,tape::Cost& cost){
    U code=U(a.owner!=b.owner)<<8;
    for(U j=0;j<8;++j)if(a.raw[j]!=b.raw[j])code|=1u<<j;
    if(a.type!=b.type||!tape::equal(a.edges,b.edges,cost))
        code|=(1+U(b.type))<<9;
    return code;
}
size_t price(U code,U owner){
    // Literal fan price is identical across all predictors that miss
    // the boundary. Prefer a full match on a tie.
    return 2*std::popcount(code&255)+(std::bit_width(owner)+6)/7+
           ((code>>9)==3?24:0);
}

struct Choice { U pred=0,code=0; };
void emit(Streams& w,tape::Fans& fans,Writer& tmp,const Record& a,const Record& b,
          Choice c,Bill& bill){
    ++bill.exceptions;
    w[Change].put(c.code|(c.pred<<11),2);
    for(U j=0;j<8;++j)if(c.code&(1u<<j))w[Raw].put(a.raw[j]^b.raw[j],2);
    if(c.code&256)w[Owner].var(a.owner^b.owner);
    if((c.code>>9)!=3)return;
    demand(b.edges.size()<=UINT32_MAX);
    w[Geometry].var(U(b.edges.size()));
    for(const auto& e:b.edges){
        tmp.out.clear();
        fans.send(e,tmp);
        ++bill.edges;
        w[Geometry].put(tmp.out[0],1);w[Geometry].put(tmp.out[1],1);
        for(size_t j=2;j<tmp.out.size();++j)w[Literal].put(tmp.out[j],1);
    }
}

Bytes pack(const Page& p,bool spatial,Bill& bill){
    Streams w;
    U next=0;
    for(size_t i=0;i<p.sites.size();){
        const U start=repair::key(p.sites[i]),mask=p.present[i];
        U n=1;
        while(i+n<p.sites.size()&&p.present[i+n]==mask&&
              repair::key(p.sites[i+n])==start+n)++n;
        demand(start>=next);
        w[Address].var(start-next);w[Address].var(((n-1)<<2)|mask);
        next=start+n;i+=n;++bill.runs;
    }
    Neighbours nbr;
    Writer tmp;
    tape::Cost cost;
    for(size_t i=0;i<p.sites.size();++i){
        const auto& s=p.sites[i];
        Choice best[16]{};
        U changed[3]{};
        for(U k=0;k<16;++k)if(p.has(i,k)){
            const auto c=nbr.get(p,i,k);
            const auto& b=s.steps[k];
            size_t low=SIZE_MAX;
            for(U q=0;q<(spatial?3u:1u);++q){
                if(!c[q]){changed[q]|=1u<<k;continue;}
                ++bill.candidates;
                const U code=difference(*c[q],b,cost);
                if(code)changed[q]|=1u<<k;
                const auto n=price(code,c[q]->owner^b.owner);
                if(n<low||(n==low&&!code&&best[k].code)){
                    low=n;best[k]={q,code};
                }
            }
        }
        U mode=0;
        if(spatial)for(U q=1;q<3;++q)
            if(std::popcount(changed[q])<std::popcount(changed[mode]))mode=q;
        const U mask=changed[mode];
        const U form=mask==0?0:mask==1?1:mask==256?2:3;
        w[Mode].put(mode|(form<<2),1);
        if(form==3)w[Mode].put(mask,2);
        tape::Fans fans;
        for(U k=0;k<16;++k)if(p.has(i,k)){
            if(!(mask&(1u<<k))){++bill.pred[mode];continue;}
            const auto c=nbr.get(p,i,k);
            ++bill.pred[best[k].pred];
            emit(w,fans,tmp,*c[best[k].pred],s.steps[k],best[k],bill);
        }
        nbr.last[s.y]=i+1;
    }
    bill.tests=cost.compares;
    return join(p,w,bill);
}

void restore(std::array<Reader,Count>& r,tape::Fans& fans,const Record& a,Record& b,U code){
    b.raw=a.raw;
    for(U j=0;j<8;++j)if(code&(1u<<j))b.raw[j]^=uint16_t(r[Raw].get(2));
    b.owner=a.owner^((code&256)?r[Owner].var():0u);
    const U tag=(code>>9)&3;
    if(!tag){b.type=a.type;b.edges=a.edges;return;}
    b.type=Type(tag-1);
    if(tag!=3)return;
    const U n=r[Geometry].var();
    demand(n&&n<=r[Geometry].data.size()/2);
    b.edges.reserve(n);
    for(U j=0;j<n;++j){
        const U token=U(r[Geometry].get(2));
        std::array<uint8_t,2+sizeof(Edge)> tmp{};
        tmp[0]=uint8_t(token);tmp[1]=uint8_t(token>>8);
        size_t at=2;
        for(U f=0;f<5;++f)if(((token>>(3*f))&7)==2)
            for(U k=0;k<8;++k)tmp[at++]=uint8_t(r[Literal].get(1));
        Reader single{View(tmp).first(at),{}};
        b.edges.push_back(fans.read(single));
        demand(single.data.empty());
    }
}

Page unpack(View bytes){
    Input input(bytes);
    auto& r=input.lanes;
    Page p;
    p.first=input.first;
    p.sites.reserve(input.count);p.present.reserve(input.count);
    U next=0;
    while(p.sites.size()<input.count){
        const U gap=r[Address].var(),v=r[Address].var(),n=(v>>2)+1;
        demand(gap<tape::positions-next&&n<=input.count-p.sites.size());
        demand(!p.first||(v&3)==3);
        next+=gap;
        for(U j=0;j<n;++j)p.append(next++,v&3);
    }
    Neighbours nbr;
    for(size_t i=0;i<p.sites.size();++i){
        auto& s=p.sites[i];
        const U flags=U(r[Mode].get(1)),mode=flags&3,form=flags>>2;
        demand(mode<3&&form<=3);
        const U mask=form==3?U(r[Mode].get(2)):form==2?256:form;
        tape::Fans fans;
        for(U k=0;k<16;++k){
            const bool change=mask&(1u<<k);
            if(!p.has(i,k)){demand(!change);continue;}
            const U code=change?U(r[Change].get(2)):0;
            const U q=change?code>>11:0; // negative: ignore spatial default
            const auto c=nbr.get(p,i,k);
            demand(q<3&&c[q]);
            restore(r,fans,*c[q],s.steps[k],code);
        }
        nbr.last[s.y]=i+1;
    }
    for(const auto& lane:r)demand(lane.data.empty());
    verify(p.sites);
    return p;
}

// Independent BPR1 producer. Both axes must be usable for an exact
// spatial copy, including the sign of zero. The last half appears
// without its companion; no prediction may read an omitted half.
void controls(){
    Site a{};
    a.x=18;a.y=27;
    for(U k=0;k<16;++k){
        auto& r=a.steps[k];
        r.owner=UINT32_MAX-k;
        r.raw.fill(uint16_t(0x3800+k));
        r.type=Type::Boundary;
        r.edges={{{1,-0.},{1,1},-.25},{{1,1},{0,1},.5}};
    }
    auto down=a;down.y++;
    auto right=a;right.x++;
    auto both=right;both.y++;
    both.steps[1].edges[0].a.y=0.;
    both.steps[6].edges[1].weight=std::nextafter(.5,1.);
    std::swap(both.steps[8].edges[0],both.steps[8].edges[1]);
    both.steps[9]={};
    auto last=both;last.y+=2;
    last.steps[15].raw[7]=0x8000;
    last.steps[15].owner=0;
    const auto original=repair::encodeRows(repair::Rows{{{a,down,right,both},{a,down,right,both,last}}},false);
    const auto page=parse(original);
    for(bool spatial:{false,true}){
        Bill bill;
        auto packet=pack(page,spatial,bill);
        demand((bill.pred[1]!=0)==spatial&&(bill.pred[2]!=0)==spatial);
        demand(wire(unpack(packet))==original);
        packet.pop_back();
        bool caught=false;
        try{(void)unpack(packet);}catch(const std::runtime_error&){caught=true;}
        demand(caught);
    }
    const auto empty=repair::encodeRows({},false);
    Bill bill;
    demand(wire(unpack(pack(parse(empty),true,bill)))==empty);
    std::cout<<"spatialControl two_axes=1 omitted=1 geometry=1 empty=1 truncated=1\n";
}

void run(const char* path){
    const auto original=repairPacket(path);
    const auto page=parse(original);
    const auto baseline=zstd(original);
    std::cout<<"spatialInput kind="<<(page.first?"full":"patch")<<" first="<<page.first
             <<" sites="<<page.sites.size()<<" wire_B="<<original.size()
             <<" zstd_B="<<baseline<<" level="<<level<<" zstd="<<ZSTD_versionString()<<'\n';
    for(bool spatial:{false,true}){
        Bill bill;
        const auto packet=pack(page,spatial,bill);
        const auto compressed=zstd(packet);
        demand(wire(unpack(packet))==original);
        bill.report(spatial,packet.size(),compressed);
    }
    std::cout<<"PASS spatial original_bytes="<<original.size()<<" exact=1\n";
}
} // namespace pqbeam::spatial

int main(int argc,char** argv)try{
    if(argc!=2)throw std::runtime_error("expected one verified COLD, PATCH or FRESH file");
    pqbeam::spatial::controls();
    pqbeam::spatial::run(argv[1]);
}catch(const std::exception& e){
    std::cerr<<"FAIL spatial: "<<e.what()<<'\n';
    return 1;
}
