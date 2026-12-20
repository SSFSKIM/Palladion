#pragma once
// Strict verifier for the one-shot Screen revision. The renderer
// never reads a diagnostic count or a fresh result to schedule work.
namespace room::revision {
namespace md=motion_detail;
namespace bt=beam_trial;
using std::array;
using std::cout;
using std::vector;
using Pair=beam::Pair;
using Record=pqbeam::Record;
using Type=pqbeam::Type;

inline bool same(double a,double b){
    return std::bit_cast<uint64_t>(a)==std::bit_cast<uint64_t>(b);
}
inline bool same(V a,V b){return same(a.x,b.x)&&same(a.y,b.y)&&same(a.z,b.z);}
inline bool same(const ink::Value& a,const ink::Value& b){
    return same(a.base,b.base)&&same(a.edit,b.edit);
}
inline bool sameField(const Record& a,const Record& b){
    if(a.type!=b.type||a.edges.size()!=b.edges.size())return false;
    for(size_t k=0;k<a.edges.size();++k){
        const auto& l=a.edges[k];const auto& r=b.edges[k];
        if(!same(l.a.x,r.a.x)||!same(l.a.y,r.a.y)||!same(l.b.x,r.b.x)||
           !same(l.b.y,r.b.y)||!same(l.weight,r.weight))return false;
    }
    return true;
}
inline bool same(const Record& a,const Record& b){
    return a.owner==b.owner&&a.raw==b.raw&&sameField(a,b);
}
using Four=array<Hit,4>;
using Openings=vector<array<Four,2>>;
struct Pick {
    uint32_t id;
    bool screen;
    bool operator==(const Pick&)const=default;
};
inline Pick pick(uint32_t stock,const Four& hits){
    // Zero is empty. Keep the namespaces distinct even on an ID collision.
    return stock?Pick{stock,true}:Pick{uint32_t(hits[0].face+1),false};
}
struct Frame {
    ink::Value codes;
    ink::Value linear; // extra audit payload, before the final sRGB encoding
    Pick selected;
};
using Image=vector<array<Frame,2>>;

inline void checkControls(){
    Four lanes{};
    lanes[0]={6,2};lanes[1]={9,1};
    check(pick(0,lanes)==Pick{7,false}&&pick(7,lanes)==Pick{7,true}&&
          pick(0,Four{})==Pick{0,false},"opening priority or namespace");
    Record a;a.type=Type::Boundary;a.edges={{{1,0},{1,1},.5}};
    auto b=a;b.edges[0].a.y=-0.;
    check(!same(a,b),"lost edge bit");
    b=a;b.owner=3;check(!same(a,b)&&sameField(a,b),"lost owner change");
    b=a;b.raw[7]=1;check(!same(a,b),"lost point change");
    ink::Value x{},y{};y.edit.x=-0.;
    check(!same(x,y),"non-bitwise colour comparison");
}

struct Comparison {
    long records=0,frames=0,hits=0,patched=0,changed=0,owner=0,raw=0,field=0;
    long sameRawFieldChange=0,ownerOnly=0,stockPicks=0,underlying=0;
    long pickChanges=0,screenSwitch=0,base=0,edit=0,baseByte=0,editByte=0;
    long stalePicks=0,staleBytes=0;
    long unchangedEndpoint=0,changedBoth=0;
    [[noreturn]] static void fail(Pixel p,int f,int j,const char* why){
        std::cerr<<"revision mismatch x="<<p.first<<" y="<<p.second
                 <<" frame="<<200+f<<" slot="<<j<<" reason="<<why<<'\n';
        throw std::runtime_error("sparse revision differs from cold rebuild");
    }
    void site(Pixel p,const pqbeam::Site& donor,const pqbeam::Site& revised,
              const pqbeam::Site& fresh,uint16_t mask,const array<Four,2>& held,
              const array<Four,2>& queried,const array<Frame,2>& old,
              const array<Frame,2>& output,const array<Frame,2>& expected){
        uint16_t truth=0;
        if(mask)++patched;
        for(int f=0;f<2;++f){
            for(int j=0;j<8;++j){
                int k=8*f+j;
                const auto& a=donor.steps[k];const auto& b=fresh.steps[k];
                ++records;
                if(!same(revised.steps[k],b))fail(p,f,j,"record");
                bool o=a.owner!=b.owner,r=a.raw!=b.raw,t=!sameField(a,b);
                if(o||r||t){++changed;truth|=uint16_t(1u<<k);}
                owner+=o;raw+=r;field+=t;sameRawFieldChange+=!r&&t;ownerOnly+=o&&!r&&!t;
            }
            for(int s=0;s<4;++s){
                const Hit& x=held[f][s];const Hit& y=queried[f][s];
                ++hits;
                if(x.face!=y.face||!same(x.depth,y.depth))fail(p,f,s,"underlying opening");
            }
            const auto& a=old[f];const auto& b=expected[f];const auto& r=output[f];
            ++frames;
            if(r.selected!=b.selected)fail(p,f,0,"selected opening");
            if(!same(r.linear,b.linear)||!same(r.codes,b.codes))fail(p,f,-1,"continuous colour");
            if(peak(md::rounded(r.codes.base)-md::rounded(b.codes.base))||
               peak(md::rounded(r.codes.edit)-md::rounded(b.codes.edit)))fail(p,f,-1,"rounded colour");
            stockPicks+=b.selected.screen;underlying+=!b.selected.screen;
            bool picked=a.selected!=b.selected;
            pickChanges+=picked;screenSwitch+=a.selected.screen!=b.selected.screen;
            bool db=peak(md::rounded(a.codes.base)-md::rounded(b.codes.base))!=0;
            bool de=peak(md::rounded(a.codes.edit)-md::rounded(b.codes.edit))!=0;
            base+=!same(a.codes.base,b.codes.base);edit+=!same(a.codes.edit,b.codes.edit);
            baseByte+=db;editByte+=de;
            stalePicks+=picked&&!db&&!de;staleBytes+=(db||de)&&!picked;
        }
        if(truth!=mask)fail(p,-1,-1,"change mask");
        if(mask){
            if((mask&255)&&(mask>>8))++changedBoth;
            else ++unchangedEndpoint;
        }
    }
    void print(long n,long d)const{
        check(records==16*n&&hits==8*n&&frames==2*n&&patched==d&&
              changedBoth+unchangedEndpoint==patched,"incomplete revision verification");
        cout<<"revisionMatch sites="<<n<<" frames="<<frames<<" records="<<records
            <<" underlyingHits="<<hits<<" selectedScreen="<<stockPicks<<" selected3DorSky="<<underlying
            <<" mismatches=0\n";
        cout<<"revisionSource changedSites="<<patched<<" bothFrames="<<changedBoth
            <<" singleFrame="<<unchangedEndpoint<<" changedRecords="<<changed<<" raw="<<raw
            <<" owner="<<owner<<" transmission="<<field<<" packedEqualTransmissionChange="<<sameRawFieldChange
            <<" ownerOnly="<<ownerOnly<<'\n';
        cout<<"revisionImpact picks="<<pickChanges<<" screenSwitch="<<screenSwitch
            <<" base="<<base<<" coral="<<edit<<" baseRounded="<<baseByte<<" coralRounded="<<editByte
            <<" picksWithoutRounded="<<stalePicks<<" roundedWithoutPick="<<staleBytes<<'\n';
    }
};
} // namespace room::revision
