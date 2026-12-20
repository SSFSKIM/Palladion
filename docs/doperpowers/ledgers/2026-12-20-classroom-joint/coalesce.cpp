// Private CPU test. Two already-bound BPR1 streams; no COLD, FRESH,
// room, image or donor is needed to collapse a superseded preview.
#include "../../../../perf/pq_shot/beam.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_patch.h"

namespace pqbeam::skip {
using namespace repair;
using View=std::span<const uint8_t>;

// Read one address of lookahead. Each exposure is independently
// predicted: decoding validates even a superseded block, but only
// the original compressed byte span must survive the lookahead.
struct Cursor {
    tape::Reader r;
    U left[2],next=0,at=0;
    View blocks[2];
    size_t edgePeak=0;
    explicit Cursor(View input):r{input,{}}{
        demand(r.get(4)==magic);
        for(auto& n:left){n=U(r.get(2));demand(n<=16200);}
        advance();
    }
    void advance(){
        blocks[0]=blocks[1]={};
        if(!left[0]&&!left[1]){
            demand(r.data.empty());at=tape::positions;return;
        }
        auto code=r.var(),gap=code>>2;
        demand((code&3)&&gap<tape::positions-next);
        at=next+gap;next=at+1;
        for(U f=0;f<2;++f)if(code&(1u<<f)){
            demand(left[f]);--left[f];
            Record bank[8]{};
            const View before=r.data;
            readBlock(r,bank);
            blocks[f]=before.first(before.size()-r.data.size());
            size_t edges=0;
            for(const auto& rec:bank)edges+=rec.edges.capacity();
            edgePeak=std::max(edgePeak,edges);
        }
    }
};

Bytes fold(View ab,View bc,bool log){
    Cursor l(ab),r(bc);
    tape::Writer w;
    w.out.reserve(ab.size()+bc.size());
    w.put(magic,4);w.put(0,4);
    U next=0,count[2]{},kept=0,late=0,over=0,sites=0;
    size_t carried=0,discarded=0;
    while(l.at!=tape::positions||r.at!=tape::positions){
        const U at=std::min(l.at,r.at);
        demand(++sites<=16200&&at>=next);
        View payload[2];
        U mask=0;
        for(U f=0;f<2;++f){
            const View early=l.at==at?l.blocks[f]:View{};
            const View last=r.at==at?r.blocks[f]:View{};
            if(early.empty()&&last.empty())continue;
            mask|=1u<<f;++count[f];
            if(last.empty()){
                ++kept;payload[f]=early;
            }else{
                ++late;payload[f]=last;
                over+=!early.empty();discarded+=early.size();
            }
        }
        demand(mask);
        w.var(((at-next)<<2)|mask);
        next=at+1;
        for(auto block:payload)if(!block.empty()){
            // A merged gap cannot exceed its gap in the contributing
            // stream. One header and at most the two original payloads.
            demand(w.out.size()+block.size()<=ab.size()+bc.size());
            w.out.insert(w.out.end(),block.begin(),block.end());
            carried+=block.size();
        }
        if(l.at==at)l.advance();
        if(r.at==at)r.advance();
    }
    for(U f=0;f<2;++f){
        w.out[4+2*f]=uint8_t(count[f]);
        w.out[5+2*f]=uint8_t(count[f]>>8);
    }
    if(log)std::cout<<"foldWire input_B="<<ab.size()+bc.size()
        <<" earlyOnly="<<kept<<" late="<<late<<" overwritten="<<over
        <<" parsedBlocks="<<kept+late+over<<" unionSites="<<sites
        <<" output_B="<<w.out.size()<<" carried_B="<<carried
        <<" discarded_B="<<discarded<<" outputCapacity_B="<<w.out.capacity()
        <<" scratch_B="<<sizeof(l)+sizeof(r)+sizeof(w)+2*sizeof(View)+8*sizeof(Record)
             +sizeof(tape::Fans)+sizeof(tape::Words)+sizeof(Edge)*std::max(l.edgePeak,r.edgePeak)
        <<'\n';
    return std::move(w.out);
}

// Two exposures at the same coordinate can have different writers.
// Exercise erasure, label-only, sign-bit-only, repeated fan and gap cases.
void controls(){
    Site left{},mid{},right{};
    mid.x=700;mid.y=3;right.x=1919;right.y=1079;
    left.steps[0].owner=UINT32_MAX;
    left.steps[8].owner=43;
    for(int i:{0,1,9,10}){
        mid.steps[i].type=Type::Boundary;
        mid.steps[i].edges={{{1,-0.},{1,1},.125}};
    }
    right.steps[15].raw[7]=0x3800;
    Site erase{};erase.x=mid.x;erase.y=mid.y;
    auto pack=[](std::vector<Site> first,std::vector<Site> second){
        return encodeRows({std::move(first),std::move(second)},false);
    };
    const auto none=pack({},{});
    const auto a=pack({left,mid},{mid});
    const auto b=pack({erase},{left,right});
    const auto both=pack({left,erase},{left,mid,right});
    if(fold(a,b,false)!=both)throw std::runtime_error("lost an earlier exposure or failed to erase");
    demand(fold(b,a,false)==pack({left,mid},{left,mid,right}));
    demand(fold(none,a,false)==a&&fold(a,none,false)==a&&fold(a,a,false)==a);
    // Restore a boundary with only a changed signed zero.
    auto plus=mid;plus.steps[9].edges[0].a.y=0.;
    const auto c=pack({},{plus});
    demand(fold(both,c,false)==pack({left,erase},{left,plus,right}));
    demand(fold(a,fold(b,c,false),false)==fold(both,c,false));
    for(auto v:{a,b}){
        v.pop_back();
        bool rejected=false;
        try{(void)fold(v,b,false);}catch(const std::runtime_error&){rejected=true;}
        demand(rejected);
    }
    std::cout<<"foldControls exposure=1 erase=1 order=1 empty=1 idempotent=1 signedZero=1 associative=1 truncated=2\n";
}

Bytes readPacket(const char* path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    const std::streamoff n=in.tellg();
    demand(in&&n>=8&&n<(1u<<28));
    Bytes data(static_cast<size_t>(n));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()),n);
    demand(in&&in.peek()==EOF&&!in.bad());
    return data;
}

// Independent field-by-field count, not part of the sparse receiver.
bool different(const Record& l,const Record& r){
    if(l.type!=r.type||l.raw!=r.raw||l.owner!=r.owner||l.edges.size()!=r.edges.size())return true;
    for(size_t i=0;i<l.edges.size();++i)
        if(std::bit_cast<tape::Words>(l.edges[i])!=std::bit_cast<tape::Words>(r.edges[i]))return true;
    return false;
}
std::vector<Site> replay(const std::vector<Site>& from,const Delta& d){
    auto out=from;
    for(size_t i=0;i<d.index.size();++i)out.at(d.index[i])=d.changed.at(i);
    return out;
}
void audit(View ab,View bc,View ac,const char* cold,const char* fresh){
    int pos=0;
    const auto a=load(cold,pos);demand(pos==200);
    const auto direct=merge(ac,a,true);
    const auto sealed=replay(a,direct);
    const auto b=replay(a,merge(ab,a,false));
    const auto both=replay(b,merge(bc,b,false));
    const auto skipped=replay(a,merge(bc,a,false));
    const auto c=load(fresh,pos);demand(pos==200);
    compare(c,sealed);compare(c,both);
    size_t j=0,early=0,late=0,shared=0,returned=0,net=0,stale=0,poses=0,owners=0;
    for(size_t i=0;i<c.size();++i){
        U mask=0;
        for(int f=0;f<2;++f){
            bool abHit=false,bcHit=false,acHit=false,wrong=false;
            for(int k=8*f;k<8*f+8;++k){
                const auto& first=a[i].steps[k];
                const auto& mid=b[i].steps[k];
                const auto& last=c[i].steps[k];
                const auto& drop=skipped[i].steps[k];
                abHit|=different(first,mid);bcHit|=different(mid,last);
                if(different(first,last)){mask|=1u<<k;acHit=true;}
                if(different(drop,last)){wrong=true;++poses;}
                owners+=(k%8==0&&last.owner!=drop.owner);
            }
            early+=abHit;late+=bcHit;shared+=abHit&&bcHit;
            returned+=abHit&&!acHit;net+=acHit;stale+=wrong;
        }
        if(mask){
            demand(direct.index.at(j)==i&&direct.bits.at(j)==mask);++j;
        }
    }
    demand(j==direct.index.size()&&net+shared+returned==early+late);
    std::cout<<"foldAudit exposuresAB="<<early<<" exposuresBC="<<late
        <<" shared="<<shared<<" exactReturns="<<returned<<" exposuresAC="<<net
        <<" changedSites="<<j<<" lastOnlyStaleExposures="<<stale
        <<" lastOnlyStaleRecords="<<poses<<" lastOnlyWrongOpeningLabels="<<owners
        <<" comparedRecords="<<16*c.size()<<'\n';
}


} // namespace pqbeam::skip

int main(int argc,char** argv)try{
    using namespace pqbeam;
    using namespace pqbeam::skip;
    controls();
    if(argc==1){std::cout<<"PASS controls\n";return 0;}
    demand(argc==6);
    const auto ab=readPacket(argv[1]),bc=readPacket(argv[2]);
    const auto ac=fold(ab,bc,true);
    demand(!std::filesystem::exists(argv[3]));
    std::ofstream out(argv[3],std::ios::binary);
    out.write(reinterpret_cast<const char*>(ac.data()),ac.size());
    out.close();demand(bool(out));
    std::cout<<"foldSealed bytes="<<ac.size()<<std::endl;
    // Receiver and after-the-fact checks are outside composition.
    audit(ab,bc,ac,argv[4],argv[5]);
    std::cout<<"PASS fold\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL fold: "<<e.what()<<'\n';
    return 1;
}
