#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
constexpr int N=256;
constexpr float unit=0x1p-24f;
struct Case {
    string name;
    float scale;
    int gap,rate; // second minus first, in ulps at the target depth
    bool rebase=false;
};
// Four products of the packed z row. Orthographic w=1. Exact powers
// of two for the time grid, and for re-basing the first coordinate.
struct Dot {
    array<float,4> a,x;
};
Dot input(Case c,int t,int i) {
    bool moved=i && c.rebase;
    return {{.125f,0x1.000002p0f,0x1.000002p0f,
             .6875f+i*(c.gap+t*c.rate)*unit-(moved?64.f:0.f)},
            {t/256.f+(moved?512.f:0.f),c.scale,-c.scale,1}};
}
struct Order {
    array<int,4> p;
    int mask;
    float eval(const Dot& d) const {
        auto mul=[&](int j){return d.a[p[j]]*d.x[p[j]];};
        if(mask<0) return (mul(0)+mul(1))+(mul(2)+mul(3));
        float v=mul(0);
        for(int j=1;j<4;j++)
            v=(mask&(1<<(j-1)))?fma(d.a[p[j]],d.x[p[j]],v):v+mul(j);
        return v;
    }
};
vector<Order> schedules() {
    vector<Order> orders;
    array<int,4> p{0,1,2,3};
    do {
        for(int i=0;i<8;i++) orders.push_back({p,i});
        if(p[0]==0 && p[2]<p[3]) orders.push_back({p,-1});
    } while(next_permutation(p.begin(),p.end()));
    return orders;
}
enum Rule { Independent, Same, Last };
// Bound each ordered dot separately. The products are dyadic and
// exactly summed in double for these inputs, including the absolute
// scale. Apply a conservative outward pad as in regions::project.
struct Bounds {
    double pad=0;
    bool inside=true;
    explicit Bounds(Case c) {
        for(int i:{0,1}) {
            double worst=0;
            for(int t:{0,N-1}) {
                auto f=input(c,t,i);
                double scale=0,z=0;
                for(int j=0;j<4;j++) {
                    double v=double(f.a[j])*f.x[j];
                    z+=v;
                    scale+=abs(v);
                }
                if(z!=.6875+.125*t/256+i*(c.gap+c.rate*t)*double(unit))
                    throw runtime_error("not the admitted packed line");
                double p=nextafter(8*(scale*numeric_limits<float>::epsilon()
                                    +numeric_limits<float>::min()),INFINITY);
                worst=max(worst,p);
                inside&=z-p>.5 && z+p<1;
            }
            pad=nextafter(pad+worst,INFINITY);
        }
    }
};
int decide(Case c,int l,int r,Rule rule,const Bounds& bound) {
    int a=c.gap+l*c.rate,b=c.gap+(r-1)*c.rate;
    int lo=min(a,b),hi=max(a,b);
    // Same instructions with identical first three products: every
    // candidate expression is monotone in its fourth input.
    if(rule!=Independent && !c.rebase) {
        if(lo>=0) return 1;
        // If the two biases join the very same accumulated prefix
        // last, all upstream error is common. Only final rounding
        // can make them tie. In this binade that takes <= one ulp.
        if(rule==Last && bound.inside && hi < -1) return 0;
    }
    if(lo*double(unit)>bound.pad) return 1;
    if(hi*double(unit)<-bound.pad) return 0;
    return -1;
}
int decide(Case c,int l,int r,Rule rule) {
    return decide(c,l,r,rule,Bounds(c));
}
void demand(bool ok,const char* why) {
    if(!ok) throw runtime_error(why);
}
void check() {
    Case c{"cancellation",65536,-2,0};
    int id=decide(c,0,N,Same),seen=0;
    for(auto& f:schedules()) {
        int k=f.eval(input(c,0,1))>=f.eval(input(c,0,0));
        seen|=1<<k;
    }
    cout<<"early 2 ulp lead opening owners mask="<<seen<<" certified="<<id<<endl;
    demand(seen==3 && id==-1,"same order can still erase the lead");
    demand(decide(c,0,N,Last)==0,"shared last addition");
    demand(decide({"tie",65536,0,0},0,N,Same)==1,"identical transforms");
    cout<<"check passed\n";
}
struct Plan {
    array<int,N> id{};
    int tests=0,replay=0,blocks=0;
    void schedule(Case c,Rule rule,const Bounds& b,int step,int l,int r) {
        ++tests;
        int v=decide(c,l*step,(r-1)*step+1,rule,b);
        if(v<0 && c.rate && r-l>1 && (r-l)*step>16) {
            int mid=(l+r)/2;
            schedule(c,rule,b,step,l,mid);
            schedule(c,rule,b,step,mid,r);
            return;
        }
        ++blocks;
        if(v<0) replay+=r-l;
        for(int j=l;j<r;j++) id[j*step]=v;
    }
};
void study(Case c) {
    Bounds bound(c);
    auto variants=schedules();
    cout<<c.name<<" scale="<<c.scale<<" gap="<<c.gap<<" rate="<<c.rate
        <<" independentPadUlps="<<bound.pad/unit<<" binade="<<bound.inside<<endl;
    for(auto rule:{Independent,Same,Last}) {
        Plan p,u;
        p.schedule(c,rule,bound,1,0,N);
        u.schedule(c,rule,bound,32,0,8);
        int ambiguous=0,opening=0,wrong=0,naive=0;
        int minLater=N,maxLater=0;
        vector<int> later(variants.size());
        for(int t=0;t<N;t++) {
            float amin=1,amax=0,bmin=1,bmax=0;
            int seen=0;
            for(size_t j=0;j<variants.size();j++) {
                auto& f=variants[j];
                if(rule==Last && (f.mask<0 || f.p[3]!=3)) continue;
                float a=f.eval(input(c,t,0)),b=f.eval(input(c,t,1));
                if(!(a>0 && a<1 && b>0 && b<1)) throw runtime_error("depth range");
                amin=min(amin,a);amax=max(amax,a);
                bmin=min(bmin,b);bmax=max(bmax,b);
                later[j]+=b>=a;
                seen|=1<<(b>=a);
            }
            // Extremes are attainable for independently selected
            // expressions; no need to enumerate their Cartesian product.
            if(rule==Independent) seen=(bmin<amax?1:0)|(bmax>=amin?2:0);
            if(!t) opening=seen;
            ambiguous+=seen==3;
            int exact=c.gap+c.rate*t>=0;
            naive+=seen!=(1<<exact);
            if(p.id[t]>=0) wrong+=seen!=(1<<p.id[t]);
            if(t%32==0 && u.id[t]>=0) wrong+=seen!=(1<<u.id[t]);
        }
        for(size_t j=0;j<variants.size();j++) {
            if(rule==Last && (variants[j].mask<0 || variants[j].p[3]!=3)) continue;
            minLater=min(minLater,later[j]);maxLater=max(maxLater,later[j]);
        }
        cout<<" rule="<<int(rule)<<" openingMask="<<opening<<" ambiguous="<<ambiguous
            <<" naiveUnsafe="<<naive<<" wrong="<<wrong<<" tests="<<p.tests
            <<" leaves="<<p.blocks<<" replay="<<p.replay
            <<" tests8="<<u.tests<<" replay8="<<u.replay;
        if(rule!=Independent) cout<<" laterRange="<<minLater<<":"<<maxLater;
        cout<<endl;
        demand(!wrong,"unsound ownership");
        if(c.rebase && rule==Same) demand(ambiguous>0,"missing rebase adversary");
        if(c.name=="cross" && rule==Last) demand(p.replay>0 && p.replay<N/4,"unbounded replay");
    }
}
void suite() {
    cout<<"order variants="<<schedules().size()<<endl;
    for(Case c:vector<Case>{{"clear",.125f,-64,0},{"close",.125f,-2,0},
                           {"tie",65537.25f,0,0},{"later",65537.25f,2,0},
                           {"earlier",65537.25f,-2,0},{"one",65537.25f,-1,0},
                           {"cross",65537.25f,-128,1},{"rebase",65537.25f,0,0,true}})
        study(c);
}
int main(int argc,char** argv) try {
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
