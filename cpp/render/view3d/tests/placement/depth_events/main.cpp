#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
using I=int64_t;
constexpr I Q=1<<20, T=23520000, base=12582912*Q;
struct Line {
    I start,slope;
    I at(I t) const {return start+t*slope;}
};
using Scene=vector<Line>;
using Counts=vector<I>;
struct Work {
    I spans=0,visits=0,rounds=0,steps=0,near=0;
    int depth=0;
    bool refused=false;
};
void require(bool ok,const char* msg) {
    if(!ok) throw runtime_error(msg);
}
// Control path: exact dyadic depth in double, one conversion to binary32.
int sample(const Scene& s,I t) {
    float best=0;
    int owner=-1;
    for(int i=0;i<int(s.size());i++) {
        float z=float(double(s[i].at(t))*0x1p-44);
        if(z>=best) {best=z;owner=i;}
    }
    return owner;
}
Counts direct(const Scene& s,I n,I& changes,bool midpoint=false) {
    Counts a(s.size());
    int last=-1;
    changes=0;
    for(I j=0;j<n;j++) {
        int id=sample(s,(2*j+(midpoint?1:0))*T/(2*n));
        a[id]++;
        changes+=j>0 && id!=last;
        last=id;
    }
    return a;
}
#include "solver.h"

// Constant screen projections. Two depth ramps exchange the foreground,
// briefly exposing a horizontal depth between them, away from U8 times.
Scene reveal() {
    I c=76*T/256, r=3*T/256;
    I slope=Q/8;
    return {{base+c*slope,-slope},{base-c*slope,slope},{base+r*slope,0}};
}
Scene parallelGap() {
    return {{base+Q/4,Q/16},{base,Q/16}};
}
void check() {
    for(auto s:{reveal(),parallelGap()}) {
        Work w;
        auto a=solve(s,w);
        I n;
        auto b=direct(s,T,n);
        auto u=direct(s,8,n);
        int k=s.size()==3?2:0;
        cout<<"witness owner="<<k<<" direct="<<b[k]<<" U8="<<u[k]
            <<" scheduled="<<(a.empty()?-1:a[k])<<endl;
        require(!a.empty() && a==b,"missed stationary-outline event");
    }
    Work w;
    require(solve({{base,0},{base+Q/2,0},{base,0}},w)==Counts({0,0,T}),"even tie");
    require(solve({{base+Q+Q/2,0},{base+Q,0}},w)==Counts({T,0}),"odd tie");
    cout<<"check passed\n";
}
Counts exhaustive(const Scene& s,I n,I& changes) {
    Counts a(s.size());
    changes=0;
    int last=-1;
    for(I t=0;t<n;t++) {
        int j=sample(s,t);
        ++a[j];
        if(t && j!=last) ++changes;
        last=j;
    }
    return a;
}
void report(string label,const Scene& s,I n,bool refusal=false) {
    Work w,pick;
    auto mass=solve(s,w,n);
    I transitions;
    auto expected=exhaustive(s,n,transitions);
    auto first=solve(s,pick,1);
    int opening=sample(s,0),real=0;
    for(int i=0;i<int(s.size());i++) if(s[i].start>=s[real].start) real=i;
    require(!first.empty() && first[opening]==1,"opening mismatch");
    require(w.refused==refusal && mass.empty()==refusal,"refusal");
    I extra=0;
    if(w.refused) {
        // Cold replay in reverse, same requested ticks, no partial reuse.
        mass.assign(s.size(),0);
        for(I t=n;t>0;--t) ++mass[sample(s,t-1)];
        extra=n*s.size();
    }
    require(mass==expected,"stored-depth replay mismatch");
    cout<<label<<" actors="<<s.size()<<" ticks="<<n<<" openingReal="<<real
        <<" stored="<<opening<<" pickVisits="<<pick.visits
        <<" switches="<<transitions<<" visible="<<count_if(mass.begin(),mass.end(),[](I x){return x>0;})
        <<" spans="<<w.spans<<" depth="<<w.depth<<" visits="<<w.visits<<" near="<<w.near
        <<" sums="<<w.rounds<<" steps="<<w.steps<<" refused="<<w.refused
        <<" replay="<<extra<<" mass=";
    for(size_t i=0;i<min<size_t>(s.size(),5);i++) cout<<(i?",":"")<<mass[i];
    if(n==T) {
        I c;
        auto a=direct(s,8,c),b=direct(s,8,c,true);
        cout<<" U8=";
        for(size_t i=0;i<a.size();i++) cout<<(i?",":"")<<a[i];
        cout<<" mid8=";
        for(size_t i=0;i<b.size();i++) cout<<(i?",":"")<<b[i];
    }
    cout<<endl;
}
void suite() {
    report("reveal",reveal(),T);
    report("quarter",parallelGap(),T);
    report("exactUlp",{{base+Q+Q/2,Q/16},{base+Q/2,Q/16}},T);
    report("drifting",{{base+Q/2,Q/16},{base+Q/4,Q/16+1},{base,Q/16+2}},T);
    Scene hidden,fan;
    for(int i=0;i<1024;i++) {
        I j=i-512;
        hidden.push_back({base-Q*(100000+i),j*128});
        fan.push_back({base-128*j*16384-64*j*j*32,j*128});
    }
    hidden[0]={base,0};
    report("hidden",hidden,32768);
    report("fan",fan,32768,true);

    // Ties, opposite slopes, close parallel draws, and crossings away
    // from the midpoint. Compare every individual actor, not just total.
    uint32_t state=123;
    auto rnd=[&](){state=1664525u*state+1013904223u;return I(state);};
    I total=0,worst=0;
    for(int j=0;j<4096;j++) {
        I n=rnd()%509+1,k=2+rnd()%8;
        I v=rnd()%(Q/4)-Q/8;
        Scene s;
        for(int i=0;i<k;i++) {
            I e=(j%2?rnd()%(3*Q):rnd()%8*(Q/2));
            I drift=j%3?rnd()%16385-8192:rnd()%5-2;
            s.push_back({base+e,v+drift});
        }
        I changes;
        Work w;
        auto a=solve(s,w,n);
        require(a==exhaustive(s,n,changes),"random mismatch");
        total+=n;
        worst=max(worst,w.visits);
    }
    cout<<"random=4096 ticks="<<total<<" maxVisits="<<worst<<" exact\n";
}
int main(int argc,char** argv) try {
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
