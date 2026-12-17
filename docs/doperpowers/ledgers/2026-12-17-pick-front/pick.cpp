// Private accepted-list experiment, not a new root, shader or pick path.
#define LINK_STUDY
#include "../2026-12-17-shallow/shallow.cpp"
#include "half.inc"
#include <optional>
#include <random>

namespace links {
constexpr U nil=UINT32_MAX,limit=4096;
U key(U draw,U sub=0){assert(draw<65535 && sub<65535);return (draw<<16)|sub;}
float h(U v){
    v&=65535;
    float mag=(v&0x7fff)<1024?(v&1023)*0x1p-24f:bit_cast<float>(((v&0x7fff)<<13)+(112u<<23));
    return v&32768?-mag:mag;
}
U opaque(const Pixel& p,int lane=0){
    auto o=p.back[lane];return o.draw?key(o.draw-1):nil;
}
U entity(U id,U revision=0){
    // Synthetic current table with a valid foreground whose entity is 0.
    if(id==nil||id==key(33))return 0;
    return 100000+revision+(id>>16)*1009+(id&65535);
}
U combine(U front,U overlay,U revision=0){return overlay?overlay:entity(front,revision);}
struct SortWork {
    I links=0,depths=0,compares=0,groups=0;
    void add(const SortWork& q){
        links+=q.links;depths+=q.depths;compares+=q.compares;groups+=q.groups;
    }
};
// All benchmark layers are scene-referred, with diagnostic premultiplied
// codes. The opaque endpoint is included even after total attenuation.
using Words=array<uint16_t,7>;
struct Fold {
    U front=nil;
    float c[3]{},t=1,w=0;
    void add(Frag f){
        float a=h(f.ba>>16);
        if(a>0 && front==nil)front=f.id;
        c[0]+=t*h(f.rg);c[1]+=t*h(f.rg>>16);c[2]+=t*h(f.ba);
        w+=t*a;t*=1-a;
    }
    Words end(const Pixel& p,int s){
        auto b=p.back[s];
        if(b.draw){
            if(front==nil)front=opaque(p,s);
            for(int j=0;j<3;j++)c[j]+=t*float(b.colour>>(8*j)&255)/256.f;
            w+=t;t=0;
        }
        return {half_bits(t*.125f),half_bits(t*.25f),half_bits(t*.375f),half_bits(w),
                half_bits(c[0]),half_bits(c[1]),half_bits(c[2])};
    }
};
void sorted(const Pixel& p,int sample,vector<Frag>& tmp,SortWork& b){
    tmp.clear();b.links+=p.list.size();
    for(auto& r:p.list)if(r.mask&(1u<<sample)){
        tmp.push_back({r.at(sample),r.id,r.rg,r.ba});++b.depths;
    }
    sort(tmp.begin(),tmp.end(),[&](const Frag& a,const Frag& d){
        ++b.compares;return a<d; // descending depth, key, BA and RG
    });
}
bool same(const Frag& a,const Frag& b){return a.z==b.z && a.id==b.id;}
U sortedPick(const Pixel& p,vector<Frag>& tmp,SortWork& b){
    sorted(p,0,tmp,b);
    for(size_t i=0;i<tmp.size();i++)if(!i || !same(tmp[i-1],tmp[i])){
        ++b.groups;
        if(h(tmp[i].ba>>16)>0)return tmp[i].id;
    }
    return opaque(p);
}
struct Bill {
    I raw=0,depths=0,tests=0,negative=0,redos=0;
    SortWork fallback{};
};
struct Rank {float depth=-1;U id=0;};
bool ahead(Rank a,Rank b){return a.depth>b.depth || (a.depth==b.depth && a.id>b.id);}
// No sentinel collision with draw zero. Positive binary16 patterns
// dominate +0 in BA. Any sign-set pattern can dominate a positive
// at the same depth and key. Don't drop it before election.
U reduce(const Pixel& p,Bill& b,vector<Frag>& tmp){
    assert(p.list.size()<=limit);
    Rank best,veto;
    b.raw+=p.list.size();
    for(auto& r:p.list)if(r.mask&1){
        U alpha=r.ba>>16;
        assert((alpha&0x7c00)!=0x7c00);
        if(alpha==0)continue;
        Rank v{r.at(0),r.id};++b.depths;
        auto& row=(alpha&32768)?veto:best;
        b.negative+=alpha>>15;b.tests+=row.depth>=0;
        if(ahead(v,row))row=v;
    }
    if(best.depth<0)return opaque(p);
    if(veto.depth>=0 && !ahead(best,veto)){
        ++b.redos;return sortedPick(p,tmp,b.fallback);
    }
    return best.id;
}
struct Pose {
    I pixels=0,raw=0,edges=0,upper=0,tail=0,maxRaw=0,heads=0;
    array<I,4> queues{};
    bool truncated=false;
    SortWork full{},zero{};
    Bill all{},sparse{};
    I queries=0,mesh=0,solid=0,none=0;
    void observe(const Pixel& p){
        ++pixels;I n=p.list.size();raw+=n;maxRaw=max(maxRaw,n);
        heads+=n!=0;
        if(n>limit){truncated=true;return;}
        if(n>8){++tail;++queues[n<=32?0:n<=128?1:n<=512?2:3];}
        // Nonempty lists may differ even with every mask full.
        // With no lists this model only needs equality of the opaque
        // ends, including absence. Native would need domain + colour.
        bool possible=n!=0;
        for(int i=1;i<4;i++)possible|=p.back[i].draw!=p.back[0].draw || p.back[i].colour!=p.back[0].colour;
        upper+=possible;
    }
};
struct Reference { U picked=nil;bool edge=false; };
Reference reference(const Pixel& p,SortWork& b,vector<Frag>& tmp){
    assert(p.list.size()<=limit);
    Reference result;Words first{};
    for(int s=0;s<4;s++){
        sorted(p,s,tmp,b);Fold acc;
        for(size_t i=0;i<tmp.size();i++)if(!i||!same(tmp[i-1],tmp[i])){
            acc.add(tmp[i]);++b.groups;
        }
        auto words=acc.end(p,s);
        if(s)result.edge|=words!=first;
        else{first=words;result.picked=acc.front;}
    }
    return result;
}
// The count ceiling below is not a substitute for a clean graph or a
// successful recording. Unknown is a request for normal adjudication.
enum class State {Fit,Replay,Refuse,Unknown};
struct Cap {
    I nodes,edges;
    array<I,4> queues;
    bool complete=true;
};
State judge(const Pose& a,Cap c,bool bound){
    if(!c.complete || !c.nodes || !c.edges)return State::Unknown;
    if(a.truncated)return State::Refuse;
    if(a.raw>c.nodes)return State::Replay;
    for(int j=0;j<4;j++)if(c.queues[j]<a.queues[j])return State::Replay;
    if(bound && a.upper>c.edges)return State::Unknown;
    return (!bound && a.edges>c.edges)?State::Replay:State::Fit;
}
struct Verdict {
    bool done=false,clean=false;
    vector<State> checks;
    optional<U> publish(U candidate,size_t expected)const{
        if(done && clean && checks.size()==expected &&
           all_of(checks.begin(),checks.end(),[](auto s){return s==State::Fit;}))return candidate;
        return {};
    }
};
Pose* bill=nullptr;
int step=0,width=0;
void consume(const vector<Pixel>& stripe){
    Pose& a=*bill;
    vector<Frag> tmp;
    Pixel p;
    for(auto& src:stripe){
        I ix=a.pixels;
        p.back=src.back;p.list.clear();
        for(auto z:src.list){
            z.id=key(z.id-1);
            z.rg=half_bits((z.rg&255)/256.f)|(U(half_bits((z.rg>>16)/256.f))<<16);
            z.ba=half_bits((z.ba&255)/256.f)|(U(half_bits(.5f))<<16);
            p.list.push_back(z);
        }
        a.observe(p);assert(!a.truncated);
        auto r=reference(p,a.full,tmp);a.edges+=r.edge;
        if(step)continue;
        auto z=sortedPick(p,tmp,a.zero);
        assert(z==r.picked && reduce(p,a.all,tmp)==r.picked);
        a.none+=z==nil;a.solid+=z!=nil && z==opaque(p);a.mesh+=z!=nil && z!=opaque(p);
        if((ix%width)%16==0 && (ix/width)%16==0){
            ++a.queries;assert(reduce(p,a.sparse,tmp)==r.picked);
        }
    }
}
void run(int w,int frame){
    width=w;
    vector<Pose> stats(8);
    I total=0,edges=0,upper=0,tail=0,peak=0,pixels=0,coldFits=0,coldActual=0;
    SortWork all;
    Verdict control;
    for(step=0;step<8;step++){
        auto& s=stats[step];bill=&s;
        Counts c;Waves wave(c);Routes routes;
        pose(w,frame+.5*step/8,c,wave,routes);
        assert(s.pixels==I(width)*(width*9/16) && s.edges<=s.upper);
        total+=s.raw;edges+=s.edges;upper+=s.upper;all.add(s.full);
        tail+=s.tail;peak=max(peak,s.maxRaw);pixels+=s.pixels;
        // Isolate edge capacity, granting exact node and queue demand.
        Cap cap{max<I>(1,s.raw),max<I>(1,s.pixels/16),s.queues};
        coldFits+=judge(s,cap,true)==State::Fit;
        coldActual+=judge(s,cap,false)==State::Fit;
        cap.edges=max<I>(1,s.edges);
        auto gate=judge(s,cap,true);
        if(gate==State::Unknown)gate=judge(s,cap,false);
        control.checks.push_back(gate);
    }
    control.done=control.clean=true;assert(control.publish(0,8).has_value());
    auto& o=stats.front();
    cout<<"width "<<w<<" frame "<<frame<<" poses 8 positions "<<pixels<<" raw "<<total
        <<" rawB "<<32*total<<" tail "<<tail<<" peakRaw "<<peak<<" edges "<<edges
        <<" upper "<<upper<<" initialFits "<<coldActual<<" upperFits "<<coldFits<<endl;
    cout<<"fullU8 visits "<<all.links<<" depths "<<all.depths<<" compares "<<all.compares
        <<" folds "<<all.groups<<" openRaw "<<o.raw<<" openEdge "<<o.edges<<" openUpper "<<o.upper<<endl;
    cout<<"fullOpen visits "<<o.full.links<<" depths "<<o.full.depths<<" compares "<<o.full.compares
        <<" folds "<<o.full.groups<<" mesh "<<o.mesh<<" opaque "<<o.solid<<" none "<<o.none<<endl;
    cout<<"sortedZero visits "<<o.zero.links<<" depths "<<o.zero.depths<<" compares "<<o.zero.compares
        <<" groupChecks "<<o.zero.groups<<" reducedVisits "<<o.all.raw<<" depths "<<o.all.depths
        <<" compares "<<o.all.tests<<" redos "<<o.all.redos<<endl;
    cout<<"grid16 queries "<<o.queries<<" visits "<<o.sparse.raw<<" depths "<<o.sparse.depths
        <<" compares "<<o.sparse.tests<<" redos "<<o.sparse.redos<<endl;
    bill=nullptr;
}
// Synthetic fixtures use the actual draw+1 opaque convention. Accept
// the final post-depth mask, not the primitive's launch mask.
Node node(U id,float z,U half,U mask=15,U blue=0,U rg=0){
    return Node{z,0,0,id,rg,(half<<16)|blue,mask};
}
void append(Pixel& p,Node n,bool card=false){
    if(card && !((n.ba|n.rg)&0x7fff7fffu))return;
    for(int j=0;j<4;j++)if((n.mask>>j)&1){
        auto o=p.back[j];auto v=n.at(j);
        if(o.draw && !(v>o.z || (v==o.z && (n.id>>16)+1>o.draw)))n.mask&=~(1u<<j);
    }
    if(n.mask)p.list.push_back(n);
}
void controls(){
    vector<Frag> tmp;SortWork cost;Bill b;
    auto test=[&](const Pixel& p,U want){
        auto r=reference(p,cost,tmp);
        assert(r.picked==want && sortedPick(p,tmp,cost)==want && reduce(p,b,tmp)==want);
    };
    Pixel p;
    test(p,nil);append(p,node(key(0),0,1,1));test(p,0);
    p={};p.back[0]={.5f,5,1};
    append(p,node(key(3),.5f,0x3c00));assert(p.list[0].mask==14);test(p,key(4));
    append(p,node(key(5),.5f,1));test(p,key(5));
    append(p,node(key(33),.9f,0x3400,2));test(p,key(5));
    append(p,node(key(33),.85f,0x3400,1));test(p,key(33));
    assert(!combine(key(33),0) && combine(key(33),91)==91 && combine(key(5),0,1)!=combine(key(5),0));
    // Glyph ordinals with gaps; near-zero alpha can still have colour.
    p={};p.back[0]={.3f,1,23};
    U under=half_bits(0x1p-25f),tiny=half_bits(0x1p-24f);
    assert(!under && tiny==1 && half_bits(-0.f)==0x8000);
    append(p,node(key(72,7),.8f,under),true);assert(p.list.empty());
    append(p,node(key(72,7),.8f,under,1,0x3c00),true);
    assert(p.list.size()==1 && reference(p,cost,tmp).edge);test(p,0);
    append(p,node(key(72,3),.8f,tiny,1),true);test(p,key(72,3));
    append(p,node(key(72,7),.8f,tiny,1),true);test(p,key(72,7));
    append(p,node(key(72,7),.8f,0x8000,1,1),true);test(p,key(72,3));
    // Sign-set zero wins unsigned BA against the positive alpha.
    // If the same bit pattern lies at another depth it cannot veto.
    p.list.back().z=.85f;test(p,key(72,7));
    p.list.back().z=.8f;p.list.back().mask=2;test(p,key(72,7));
    p={};
    auto sloped=node(key(8),.55f,tiny);sloped.sy=.25f;
    append(p,sloped);append(p,node(key(7),.5f,1));test(p,key(7));
    p={};
    append(p,node(key(65400,65534),-0.f,1,15),true);
    append(p,node(key(65400,65534),+0.f,0x8000,15,1),true);
    test(p,nil);
    // Packed alpha signs and priorities on randomly permuted, partially
    // covered duplicates. These include defensive, non-authoring inputs.
    mt19937 gen(171227);
    constexpr U alphas[]={0,1,0x8000,0x0400,0x3800,0x3c00};
    for(int i=0;i<8192;i++){
        p={};p.back[0]={.125f,U(1+gen()%3),19};
        int n=1+gen()%35;
        for(int j=0;j<n;j++){
            auto r=node(key(gen()%5,gen()%3),(gen()%6)/8.f,alphas[gen()%6],1+gen()%15,
                        gen()%0x3c00,gen()%0x3c00);
            append(p,r);
        }
        U want=reference(p,cost,tmp).picked;
        shuffle(p.list.begin(),p.list.end(),gen);test(p,want);
    }
    cout<<"controls random 8192 signed "<<b.negative<<" laneRedos "<<b.redos
        <<" redoLinks "<<b.fallback.links<<" redoCompares "<<b.fallback.compares<<endl;
    assert(b.redos>1);
}
void pressure(){
    Pixel deep;
    for(U j=0;j<limit;j++)append(deep,node(key(j),.5f,0x3800));
    SortWork full,zero;Bill b;vector<Frag> tmp;
    U want=key(limit-1);
    auto q=reference(deep,full,tmp);
    assert(q.picked==want && sortedPick(deep,tmp,zero)==want && reduce(deep,b,tmp)==want);
    assert(!q.edge && full.groups==4*limit);
    cout<<"deep raw "<<deep.list.size()<<" sortedOpenComparisons "<<zero.compares
        <<" fullFolds "<<full.groups<<" reducerTests "<<b.tests<<endl;
    // 4096 coincident, fully attenuated or other-lane links still
    // consume as many walk slots. The 4097th is unpublishable.
    Pixel shadow;
    shadow.list.assign(limit,node(key(0),.9f,0,2,1));
    assert(reduce(shadow,b,tmp)==nil);
    Pose ok;ok.observe(deep);ok.observe(shadow);
    ok.edges=int(q.edge)+reference(shadow,full,tmp).edge;
    Cap fit{ok.raw,ok.upper,ok.queues};
    assert(judge(ok,fit,true)==State::Fit);
    Verdict a{true,true,{State::Fit,State::Fit}};
    assert(a.publish(want,2)==want);
    shadow.list.push_back(shadow.list.front());
    Pose bad;bad.observe(shadow);
    auto cut=judge(bad,fit,true);assert(cut==State::Refuse);
    for(U pose:{0u,1u}){
        auto r=a;r.checks[pose]=cut;
        assert(!r.publish(want,2) && !r.publish(combine(want,71),2));
    }
    for(int issue=0;issue<3;issue++){
        auto cap=fit;
        if(!issue)--cap.nodes;
        if(issue==1)--cap.queues[3];
        if(issue==2)cap.complete=false;
        auto r=a;r.checks[1]=judge(ok,cap,true);
        assert(!r.publish(want,2));
    }
    a.clean=false;assert(!a.publish(want,2));a.clean=true;
    a.done=false;assert(!a.publish(want,2));a.done=true;
    assert(!a.publish(want,3));
    // The upper bound alone may defer a fit, and equal counts
    // needn't imply equal edge demand. Retry only from a fresh verdict.
    Pixel e{},g{};
    e.list={node(key(2),.5f,0x3800,15)};
    g.list={node(key(2),.5f,0x3800,14)};
    Pose flat,mixed;
    for(int i=0;i<2;i++){
        flat.observe(e);mixed.observe(g);
        flat.edges+=reference(e,full,tmp).edge;
        mixed.edges+=reference(g,full,tmp).edge;
    }
    Cap small{2,1,{}};
    assert(flat.raw==mixed.raw && flat.upper==mixed.upper && !flat.edges && mixed.edges==2);
    assert(judge(flat,small,true)==State::Unknown && judge(mixed,small,true)==State::Unknown);
    assert(judge(flat,small,false)==State::Fit && judge(mixed,small,false)==State::Replay);
    a.checks[0]=judge(mixed,small,true);assert(!a.publish(want,2));
    small.edges=2;a.checks[0]=judge(mixed,small,true);assert(a.publish(want,2)==want);
    cout<<"raw4097 blocked bothPoses 1 adverseNodeQueueStream 3 equalRaw "<<flat.raw
        <<" edges "<<flat.edges<<" "<<mixed.edges<<" retryFit 1"<<endl;
}
}
int main(){
    links::controls();links::pressure();
    links::run(320,7);links::run(320,51);links::run(1920,51);
    cout<<"OK"<<endl;
}
