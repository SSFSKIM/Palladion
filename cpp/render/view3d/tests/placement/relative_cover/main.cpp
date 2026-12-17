#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;

using I=int64_t;
constexpr int P=16,W=8*P,H=4*P;
struct Block {
    int x,y,z,dx,dy,dz; // integer pixels, depth ranks, peak excursions
};
struct Plate {
    int slit; // in sixteenths from 0 to 8 pixels at x=24
};
struct Q {
    I n,d;
    bool operator<(Q b) const {return n*b.d<b.n*d;}
};
struct Work {
    int bound=0,planes=0,clips=0;
};
#include "proof.h"

// Independent continuous oracle: direct covered area by disjoint front
// rectangles, evaluated at all critical times and between them. Uniform
// carrier motion cancels analytically here; point tests below include it.
I overlap(I a,I b,I l,I r) {return max<I>(0,min(b,r)-max(a,l));}
bool visible(Block a,Plate p,Q t) {
    I s=P*t.d,x=s*a.x+P*t.n*a.dx,y=s*a.y+P*t.n*a.dy,z=a.z*t.d+a.dz*t.n;
    I r=x+8*s,b=y+4*s;
    auto rect=[&](I l,I u,I h,I v){return overlap(x,r,l,h)*overlap(y,b,u,v);};
    I covered=0;
    if(z<64*t.d)
        covered+=rect(0,0,32*s,32*s)-rect(24*s,16*s,24*s+p.slit*t.d,18*s);
    if(z<96*t.d) covered+=rect(32*s,0,64*s,32*s);
    return covered<32*s*s;
}
struct Truth {bool any=false;double time=0;};
Truth oracle(Block a,Plate p) {
    vector<Q> t{{0,1},{1,1}};
    auto add=[&](int x,int v,int cut) {
        if(!v) return;
        Q q{cut-x,v};
        if(q.d<0) q={-q.n,-q.d};
        if(q.n>0 && q.n<q.d) t.push_back(q);
    };
    for(int x:{a.x,a.x+8})
        for(int b:{0,24*P,24*P+p.slit,32*P,64*P}) add(x*P,a.dx*P,b);
    for(int y:{a.y,a.y+4})
        for(int b:{0,16,18,32}) add(y,a.dy,b);
    for(int z:{64,96}) add(a.z,a.dz,z);
    sort(t.begin(),t.end());
    // Rest plus two 3/256-frame ramps. t is displacement fraction.
    Truth out;
    if(visible(a,p,t.front())) out.time=250./256;
    for(size_t i=0;i<t.size();i++) {
        auto b=t[i];
        out.any|=visible(a,p,b);
        if(i && t[i-1]<b) {
            auto l=t[i-1];
            Q mid{l.n+b.n,l.d+b.d};
            if(visible(a,p,mid)) {
                out.any=true;
                out.time+=6./256*(double(b.n)/b.d-double(l.n)/l.d);
            }
        }
    }
    return out;
}
// Fixed left U8 times all fall on the rest portion of the relative
// tent at 76/256. The common carrier moves 96 pixels over the frame.
bool four(Block a,Plate p) {
    for(int k=0;k<8;k++) for(int i=0;i<8;i++) for(int j=0;j<4;j++) {
        int carrier=12*k*P;
        for(auto [u,v]:array<pair<int,int>,4>{{{6,2},{14,6},{2,10},{10,14}}}) {
            int x=carrier+(a.x+i)*P+u,y=(a.y+j)*P+v;
            if(x<carrier || x>=carrier+64*P || y<0 || y>=32*P) return true;
            if(x>=carrier+24*P && x<carrier+24*P+p.slit && y>=16*P && y<18*P) return true;
            if(a.z>=(x<carrier+32*P?64:96)) return true;
        }
    }
    return false;
}
void demand(bool ok,const char* msg) {
    if(!ok) throw runtime_error(msg);
}
void witness(string label,Block a,Plate p,bool expect,bool fixed,bool point) {
    Work w;
    auto ref=oracle(a,p);
    bool keep=!reject(a,p,w);
    bool u=visible(a,p,{0,1}),f=four(a,p);
    cout<<label<<" keep="<<keep<<" truth="<<ref.any<<" fraction="<<ref.time
        <<" fixed="<<u<<" four="<<f<<" planes="<<w.planes<<" clips="<<w.clips<<endl;
    demand(expect==ref.any && fixed==u && point==f,"witness");
    demand(ref.any==keep,"shutter decision");
}
void check() {
    witness("carrier",{4,2,48,4,1,3},{1},false,false,false);
    witness("escape",{55,2,48,2,0,0},{1},true,false,false);
    witness("slot",{20,15,48,0,0,0},{1},true,true,false);
    witness("depth",{20,3,48,16,0,32},{1},true,false,false);
    witness("handoff",{20,3,48,24,0,24},{1},false,false,false);
    witness("touch",{20,3,48,24,0,32},{1},false,false,false);
    witness("one-instant",{2,3,48,0,0,16},{1},true,false,false);
}
void run(string label,const vector<Block>& blocks,Plate p) {
    int swept=0,hidden=0,rest=0,fixed=0,instant=0,holes=0,depth=0;
    Work w,cheap;
    for(auto a:blocks) {
        bool c=reject(a,p,cheap,false),r=reject(a,p,w);
        auto b=oracle(a,p);
        demand(b.any!=r && (!c || r),"continuous decision differs from direct coverage");
        bool v=visible(a,p,{0,1}),f=four(a,p);
        demand((!v || b.any) && (!f || v),"fixed exposure implication");
        swept+=c;
        hidden+=r;
        rest+=!v;
        fixed+=!f;
        instant+=b.any && b.time==0;
        holes+=p.slit && b.any && !oracle(a,{0}).any;
        depth+=b.any && !oracle({a.x,a.y,0,a.dx,a.dy,0},p).any;
    }
    int n=blocks.size();
    cout<<label<<" groups="<<n<<" relativeSwept="<<swept<<" continuous="<<hidden
        <<" fixedArea="<<rest<<" fixedFour="<<fixed<<" instant="<<instant
        <<" holeOnly="<<holes<<" depthOnly="<<depth<<" bounds="<<w.bound<<" refine="<<w.planes
        <<" inequalities="<<w.clips<<" leaves="<<32*(n-hidden)<<"/"<<32*n<<endl;
}
void suite() {
    vector<Block> convoy,handoff,loose,stress;
    uint32_t seed=9281;
    auto randInt=[&](int n) {
        seed=1664525u*seed+1013904223u;
        return int((I(seed)*n)>>32);
    };
    for(int i=0;i<1024;i++) {
        int x=randInt(53)+2,y=randInt(25)+2;
        convoy.push_back({x,y,48,randInt(5)-2,randInt(5)-2,randInt(15)-7});
        handoff.push_back({16+randInt(9),y,48,24,randInt(5)-2,16+randInt(25)});
        loose.push_back({x,y,48,randInt(121)-60,randInt(65)-32,randInt(65)-8});
    }
    for(int i=0;i<16384;i++)
        stress.push_back({randInt(57),randInt(29),24+randInt(73),randInt(49)-24,
                          randInt(25)-12,randInt(81)-40});
    run("convoy",convoy,{1});
    run("handoff",handoff,{1});
    run("loose",loose,{1});
    run("stress",stress,{87});
}
int main(int argc,char** argv) try {
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
