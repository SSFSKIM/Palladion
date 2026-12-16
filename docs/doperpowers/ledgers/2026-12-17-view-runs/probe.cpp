// Standalone CPU checker. Not a native rasterizer or production material path.
#include "sweep.h"
#include <cstring>
#ifdef NDEBUG
#error Verification requires assertions
#endif

Word combine(const Result& p) {
    Word out;
    for(int i=0;i<4;i++){
        float a=0;
        for(auto& word:p.lanes) a+=unpack(word[i]);
        out[i]=pack(a*.25f);
    }
    return out;
}
U finalCode(const Stripe& row,int x){
    Film sum;
    for(auto& step:row){
        auto c=combine(step[x]);
        sum.add({{unpack(c[0]),unpack(c[1]),unpack(c[2])},unpack(c[3])},1./T);
    }
    auto v=sum.code();
    auto channel=[](double d){ return U(clamp(lround(d),0L,255L)); };
    return (channel(v.x)<<16)|(channel(v.y)<<8)|channel(v.z);
}
void show(string name,const Work& w) {
    cout<<name<<" walkers "<<w.triangles<<" maxLive "<<w.peakActive<<" edges "<<w.walks
        <<" rows "<<w.rows<<" ends "<<w.ends<<" spans "<<w.spans<<" hits "<<w.hits
        <<" touches "<<w.touches<<" records "<<w.events<<" peak "<<w.peak<<" bytes "<<w.bytes
        <<" highBytes "<<w.highBytes<<" dirWords "<<w.dirs<<" buckets "<<w.buckets
        <<" updates "<<w.updates<<" jointRuns "<<w.naiveRuns<<" runs "<<w.runs
        <<" proofs "<<w.proofs<<" checks "<<w.checks<<" fails "<<w.failed
        <<" sorts "<<w.sorts<<" centre "<<w.centre<<" sample "<<w.samples<<" opaque "<<w.opaque
        <<" compares "<<w.compare<<" shade "<<w.shade<<" fold "<<w.fold<<" stacks "<<w.distinct
        <<" pixels "<<w.active<<" certified "<<w.certified<<" ties "<<w.ties
        <<" refused "<<w.refused<<" unfinished "<<w.wasted<<endl;
}
void clear(Stripe& out,int width) {
    for(auto& p:out) p.assign(width,Result{});
}
void verify(const Case& c,const Views& v,int forceCap=0){
    Work a,b,d,e;
    Direct ref(v,c,a);
    Sweep<1> fresh(v,c,b);
    Sweep<T> shared(v,c,d);
    unique_ptr<Sweep<T>> refused;
    if(forceCap) refused=make_unique<Sweep<T>>(v,c,e,forceCap);
    Stripe gold,one,many,failed;
    I pixel=0,badPick=0,badDepth=0,badFreeze=0,bright=0;
    int stop=-1;
    for(int y=0;y<c.h;y++){
        clear(gold,c.width()); clear(one,c.width()); clear(many,c.width());
        ref.process(gold,v,c,y);
        fresh.process(one,v,c,y);
        shared.process(many,v,c,y);
        assert(gold==one && one==many);
        if(refused){
            clear(failed,c.width());
            try {
                refused->process(failed,v,c,y);
                assert(failed==gold);
            } catch(Overflow&){
                refused.reset();
                stop=y;
            }
        }
        for(int x=0;x<c.width();x++){
            pixel++;
            badPick+=gold[0][x].id!=gold[T-1][x].id;
            badDepth+=gold[0][x].depth!=gold[T-1][x].depth;
            bool same=true;
            for(int t=1;t<T;t++) same&=gold[t][x].lanes==gold[0][x].lanes;
            badFreeze+=!same;
            U rgb=finalCode(gold,x);
            assert(rgb==finalCode(one,x) && rgb==finalCode(many,x));
            bright+=rgb!=0;
        }
    }
    cout<<c.name<<" pixels "<<pixel<<" nonblack "<<bright<<" lane0Exposed "<<ref.exposed
        <<" wrongLastID "<<badPick<<" wrongLastDepth "<<badDepth<<" changedSampleWords "<<badFreeze<<endl;
    show("pixel",a); show("spatial",b); show("batch",d);
    assert(a.hits==halfspaces(v) && a.hits==b.hits && b.hits==d.hits && bright);
    assert(b.runs==d.runs && b.updates==d.updates && b.events==b.updates);
    assert(b.checks==d.checks && b.shade==d.shade && a.shade==b.shade);
    if(c.name=="tie"){
        assert(a.ties && b.failed && badPick && badDepth);
    } else {
        assert(badFreeze);
        if(c.returns) assert(!badPick && !badDepth);
        else assert(badPick);
        if(!c.washer) assert(ref.exposed);
    }
    if(forceCap){
        assert(stop>0 && e.refused==1);
        cout<<"batch refusal at y "<<stop<<" cap "<<forceCap<<endl;
        show("discard",e);
        // Whole-attempt discard. Recompute the control and compare every
        // word of the actual full fresh retry, not a suffix or a prior digest.
        Work rw,qw;
        Sweep<1> retry(v,c,rw);
        Direct check(v,c,qw);
        for(int y=0;y<c.h;y++){
            clear(gold,c.width()); clear(one,c.width());
            check.process(gold,v,c,y); retry.process(one,v,c,y);
            assert(gold==one);
        }
        assert(rw.events==b.events && rw.shade==b.shade);
        show("retry",rw);
    }
}
void tie(){
    Case c{"tie",18,false,false,0,0};
    Views v;
    for(int t=0;t<T;t++){
        auto push=[&](int id,double z,double dx,V n,int shift=0){
            P a{96+shift,32,z,n},b{96+shift+20*S,32,z+dx,n},p{96+shift,32+16*S,z,n};
            Tri f{a,b,p,id,{}};
            if(id==3) swap(f.b,f.c);
            f.setup(); v[t].push_back(f);
        };
        push(1,.05,0,{0,0,1});
        push(1,.05,0,{0,1,0}); // same draw, different colour
        push(2,.05,.000001,{1,0,0},t*64);
        push(3,.051,-.004,{1,0,0},t*256);
        auto f=v[t].back();
        f.a=f.b;
        v[t].push_back(f);
    }
    verify(c,v);
}
int main(){
    cout<<"walker "<<sizeof(Walker)<<" plane "<<sizeof(Plane)<<" result "<<sizeof(Result)<<endl;
    tie();
    constexpr double orbit=.05/30;
    for(auto c:vector<Case>{
        {"disc",1080,false,false,49,orbit},
        {"disc-return",1080,false,false,49,orbit,true},
        {"disc-fast",1080,false,false,49,16*orbit},
        {"washer",1080,true,false,150,orbit},
        {"washer-270",270,true,false,150,orbit},
        {"washer-live",1080,true,true,150,orbit},
        {"washer-drop",1080,true,true,327,orbit}
    }) verify(c,project(c),c.name=="washer-270"?64:0);
    cout<<"OK"<<endl;
}
