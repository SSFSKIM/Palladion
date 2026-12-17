// Compile visibility, not colour. No GPU linkage or production light model.
#define LINK_STUDY
#define RELIGHT_ORDER
#include "../2026-12-17-shallow/shallow.cpp"
#include "half.inc"
namespace links {
float decode(U h){
    U e=h>>10 &31,m=h&1023;
    return !e?m*0x1p-24f:bit_cast<float>(((e+112)<<23)|(m<<13));
}
struct Factor {
    U tag;
    float r,g,b,nl;
};
static_assert(sizeof(Factor)==20);
Factor make(Node p){
    return {(p.id<<16)|p.mask,(p.rg&127)/128.f,((p.rg>>16)&127)/128.f,
        (p.ba&127)/128.f,.5f+(p.id%8)/16.f};
}
struct Color {
    U ba,rg;
    auto operator<=>(const Color&)const=default;
};
Color shade(Factor f,int edit){
    U id=f.tag>>16;
    float a=id<=5?.625f:id==14?0:.5f;
    float intensity=edit==0?.25f:7.25f;
    auto lit=[&](float x,float energy){return half_bits((.03125f+(x*energy)*f.nl)*a);};
    U r=lit(f.r,intensity),g=lit(f.g,intensity*.4f),b=lit(f.b,edit<2?0:intensity*.75f);
    return {b|(U(half_bits(a))<<16),r|(g<<16)};
}
struct Sample {
    float r=0,g=0,b=0,w=0,t=1;
    U front=0,layers=0;
    bool operator==(const Sample&)const=default;
    void under(U id,Color c){
        float a=decode(c.ba>>16);
        if(a>0 && !front)front=id;
        r+=t*decode(c.rg);g+=t*decode(c.rg>>16);b+=t*decode(c.ba);w+=t*a;
        t*=1-a;++layers;
    }
    array<U,4> pack()const{
        U o=half_bits(t*.125f);
        return {o|(o<<16),o|(U(half_bits(w))<<16),half_bits(r)|(U(half_bits(g))<<16),half_bits(b)};
    }
};
using PixelResult=array<Sample,4>;
struct Count {
    I px=0,active=0,links=0,ops=0,refs=0,keys=0,checks=0,probes=0,ready=0;
    I deep=0,deepLinks=0,maxRaw=0,maxOps=0,splits=0,ties=0,groups=0,refWords=0;
    I compareFresh=0,sortDepths=0,folds=0,edge=0,pick=0,correct=0,duplicatedPixels=0;
    I waveOps=0,waveLanes=0,shades=0;
    void show()const{
        cout<<"pixels "<<px<<" active "<<active<<" deep "<<deep<<" links "<<links<<" tailLinks "<<deepLinks
            <<" maxRaw "<<maxRaw<<" maxOps "<<maxOps<<" covered "<<refs<<" groups "<<groups
            <<" tiedRefs "<<ties<<endl;
        cout<<"compile depth "<<keys<<" orderComparisons "<<checks<<" candidateHeads "<<probes
            <<" laneTests "<<ready<<" split "<<splits<<" affected "<<duplicatedPixels<<" ops "<<ops<<endl;
        cout<<"bytes rawFactors "<<36*links+8*px<<" rawGeometry "<<44*links+8*px
            <<" colors "<<8*links<<" maskedFactors "<<20*ops+8*px<<" maskedGeometry "<<28*ops+8*px
            <<" lanesFactors "<<20*links+8*px+8*active+4*refWords<<" duplicatedFactors "<<20*refs+8*px
            <<" peakRawPlusMasked "<<36*links+20*ops+16*px<<endl;
        cout<<"issue32 masked "<<waveOps<<" independent "<<waveLanes<<endl;
        cout<<"edits 3 referenceDepths "<<sortDepths<<" comparisons "<<compareFresh<<" folds "<<folds
            <<" shaded "<<shades<<" checkedPixels "<<correct<<" edges "<<edge<<" openingPicks "<<pick<<endl;
    }
} sum;
struct Ref { float z;U index; };
using Lanes=array<vector<Ref>,4>;
struct Program { vector<Factor> op;array<vector<uint16_t>,4> streams; };
// Reusable working vectors, not a claim about local storage on a GPU.
struct Compiler {
    Lanes lanes;
    bool sameGroup(const List& a,Ref u,Ref v){
        return u.z==v.z && a[u.index].id==a[v.index].id;
    }
    bool build(const List& a,Program& out,U cap,vector<U>* origins=nullptr){
        if(a.size()>4096)return false;
        out.op.clear();
        for(int s=0;s<4;s++){
            auto& l=lanes[s];
            auto& dst=out.streams[s];l.clear();dst.clear();
            for(U i=0;i<a.size();i++)if(a[i].mask&(1u<<s)){
                l.push_back({a[i].at(s),i});
                ++sum.keys;
            }
            sort(l.begin(),l.end(),[&](Ref x,Ref y){
                ++sum.checks;
                return tie(x.z,a[x.index].id,x.index)>tie(y.z,a[y.index].id,y.index);
            });
            for(U i=0;i<l.size();i++){
                bool end=i+1==l.size()||!sameGroup(a,l[i],l[i+1]);
                dst.push_back(uint16_t(l[i].index|(U(end)<<12)));
                sum.groups+=end;sum.ties+=!end;
            }
        }
        // At most four current candidates. Issue a hit when every lane
        // needing it is ready. Otherwise split off a ready subset.
        U index[4]{};
        vector<U> remaining;
        for(auto& p:a)remaining.push_back(p.mask);
        for(;;){
            U best=0,source=0;
            for(int s=0;s<4;s++){
                if(index[s]==out.streams[s].size())continue;
                ++sum.probes;
                U i=out.streams[s][index[s]]&4095,mask=0;
                for(int k=0;k<4;k++){
                    ++sum.ready;
                    if(index[k]<out.streams[k].size() && (out.streams[k][index[k]]&4095)==i)mask|=1u<<k;
                }
                if(mask==remaining[i]){best=mask;source=i;break;}
                if(popcount(mask)>popcount(best)){best=mask;source=i;}
            }
            if(!best)break;
            assert((remaining[source]&best)==best);
            remaining[source]^=best;
            sum.splits+=remaining[source]!=0;
            auto f=make(a[source]);
            f.tag=(f.tag&0xffff0000u)|best;
            for(int s=0;s<4;s++)if(best&(1u<<s)){
                if(out.streams[s][index[s]++]&4096)f.tag|=16u<<s;
            }
            if(out.op.size()==cap)return false;
            out.op.push_back(f);
            if(origins)origins->push_back(source);
        }
        for(auto mask:remaining)assert(!mask);
        return true;
    }
};
struct State {
    Sample acc;
    U current=0;
    Color winner{};
    void emit(U draw,Color c,bool end){
        assert(!current||current==draw);
        current=draw;winner=max(winner,c);
        if(end){acc.under(draw,winner);current=0;winner={};}
    }
};
PixelResult masked(const Program& p,int edit){
    State states[4]{};
    for(auto& f:p.op){
        auto c=shade(f,edit);
        for(int s=0;s<4;s++)if((f.tag>>s)&1u)
            states[s].emit(f.tag>>16,c,(f.tag>>(4+s))&1u);
    }
    PixelResult result;
    for(int s=0;s<4;s++){assert(!states[s].current);result[s]=states[s].acc;}
    return result;
}
void oracle(const List& a,const Program& p,int edit){
    auto trial=masked(p,edit);
    vector<Color> table;
    table.reserve(a.size());
    for(auto f:a)table.push_back(shade(make(f),edit));
    sum.shades+=table.size();
    vector<Frag> lane;lane.reserve(a.size());
    bool edge=false;
    for(int s=0;s<4;s++){
        State packed;
        for(auto op:p.streams[s]){
            U i=op&4095;
            packed.emit(a[i].id,table[i],op&4096);
        }
        lane.clear();
        for(U i=0;i<a.size();i++)if((a[i].mask>>s)&1u){
            lane.push_back({a[i].at(s),a[i].id,table[i].rg,table[i].ba});
            ++sum.sortDepths;
        }
        sort(lane.begin(),lane.end(),[](Frag x,Frag y){++sum.compareFresh;return x<y;});
        Sample ref{};
        for(size_t j=0;j<lane.size();j++){
            auto f=lane[j];
            if(j && f.z==lane[j-1].z && f.id==lane[j-1].id)continue;
            ref.under(f.id,{f.ba,f.rg});++sum.folds;
        }
        assert(!packed.current && ref==trial[s] && ref==packed.acc && ref.pack()==trial[s].pack());
        edge|=ref.pack()!=trial[0].pack();
    }
    sum.edge+=edge;sum.pick+=trial[0].front!=0;
    ++sum.correct;
}
#ifndef ADDRESS_STUDY
void consume(const vector<Pixel>& stripe){
    Compiler compile;
    Program p;
    I peak=0,lanes=0,thread=0;
    for(const auto& pixel:stripe){
        auto& a=pixel.list;
        I n=a.size();
        ++sum.px;sum.active+=n>0;sum.deep+=n>8;sum.deepLinks+=n>8?n:0;
        if(n){
            assert(compile.build(a,p,4*n));
            I m=p.op.size(),r=0;
            for(auto& l:p.streams){r+=l.size();lanes=max(lanes,I(l.size()));}
            sum.maxRaw=max(sum.maxRaw,n);sum.maxOps=max(sum.maxOps,m);
            sum.refs+=r;sum.refWords+=(r+1)/2;sum.duplicatedPixels+=m>n;
            sum.ops+=m;sum.links+=n;
            peak=max(peak,m);
            for(int e=0;e<3;e++)oracle(a,p,e);
        }
        if(++thread%8==0){sum.waveLanes+=32*lanes;lanes=0;}
        if(thread%32==0){sum.waveOps+=32*peak;peak=0;}
    }
    assert(thread%32==0);
}
#endif
void stress(){
    Compiler c;
    Program p;
    Node a{.5f,0,0,1,127,0,15},b{.5f,0,0,1,0,127,15};
    List l={a,b};
    assert(c.build(l,p,2));
    for(int e=0;e<3;e++)oracle(l,p,e);
    auto before=masked(p,0),after=masked(p,2);
    assert(before[0].layers==1 && after[0].layers==1 && before[0].r>before[0].b && after[0].r<after[0].b);
    // Winner held from the first edit changes the stored result.
    Program held;
    assert(c.build({a},held,1) && masked(held,2)[0].pack()!=after[0].pack());
    b.z=.5f;b.sx=.125f;l={a,b};
    assert(!c.build(l,p,2));
    assert(c.build(l,p,8) && p.op.size()==3);
    oracle(l,p,2);
    b.sy=.125f;b.sx=0;b.z=.5f+.375f*.125f;
    l={a,b};assert(c.build(l,p,8));oracle(l,p,1);
    auto q=masked(p,1);assert(q[0].layers==1 && q[1].layers==2);
    l.clear();
    for(U j=0;j<4096;j++)l.push_back({.5f,j%2?.25f:-.25f,0,1+j%14,j%127,(j*13)%127,1+j%15});
    assert(c.build(l,p,16384));oracle(l,p,0);oracle(l,p,2);
    auto len=p.op.size();
    l.push_back(a);assert(!c.build(l,p,16388));
    cout<<"ties, split, capacity and 4097 guard OK; deepOps "<<len<<endl;
}
}
#ifndef ADDRESS_STUDY
int main(){
    using namespace links;
    stress();
    for(auto [width,frame]:vector<pair<int,int>>{{320,0},{320,51},{1920,0}}){
        Counts count;Waves wave(count);Routes routes;
        sum={};pose(width,frame,count,wave,routes);
        assert(sum.correct==3*sum.active && sum.folds==3*sum.groups && sum.ops==sum.links+sum.splits);
        cout<<"width "<<width<<" frame "<<frame<<endl;sum.show();
    }
    cout<<"OK"<<endl;
}
#endif
