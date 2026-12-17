#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;

using I = int64_t;
// Exact integer Flicks, positions in 1/S pixel. Tents of radius 3 or
// 96/256 frame have integer slopes in these units (96 and 3).
constexpr int W=128,H=72,B=8,N=W*H/(B*B);
constexpr I U=91875, T=256*U, S=32*U, norm=2*T*S;
struct Box {
    int x,y,center,radius=3,sign=1;
    I at(I t) const {
        I r=radius*U;
        return x*S + sign*(9*S/r)*max<I>(0,r-abs(t-center*U));
    }
};
using Scene=vector<Box>;
struct Tile {
    int x,y;
    vector<int> ids;
};
struct Pose {
    I tick,weight; // in half-Flicks for odd first moments
};
using Plan=vector<Pose>;
struct Image {
    vector<array<I,W*H>> mass; // layer zero is background
    vector<array<I,W*H>> four; // diagnostic: visible mass at four x samples
    explicit Image(size_t n):mass(n+1),four(n+1) {}
    double read(int i,int x,int y) const {return double(mass[i][y*W+x])/norm;}
    void check() const {
        for(int p=0;p<W*H;p++) {
            I sum=0,samples=0;
            for(auto& v:mass) sum+=v[p];
            for(auto& v:four) samples+=v[p];
            if(sum!=norm || samples!=8*T) throw runtime_error("lost visibility mass");
        }
    }
};
struct Bill {
    int bins=0,pairs=0,pieces=0,roots=0,cuts=0,busy=0;
    size_t rows=0,visits=0,records=0,peak=0;
    set<I> ticks;
    set<pair<I,int>> evals;
    void report(string name) const {
        cout<<name<<" poses="<<ticks.size()<<" tileJobs="<<records<<" maxTile="<<peak
            <<" stackVisits="<<visits<<" evalKeys="<<evals.size()
            <<" rowEdges="<<rows<<" planB="<<records*sizeof(Pose)<<'\n';
    }
};
vector<Tile> bin(const Scene& s,Bill& b) {
    vector<Tile> tiles;
    for(int y=0;y<H;y+=B) for(int x=0;x<W;x+=B) tiles.push_back({x,y,{}});
    for(int i=0;i<int(s.size());i++) {
        auto a=s[i];
        int l=a.x+min(0,9*a.sign),r=a.x+18+max(0,9*a.sign);
        for(int y=max(0,a.y)/B;y*B<min(H,a.y+18);y++)
            for(int x=max(0,l)/B;x*B<min(W,r);x++) {
                tiles[y*(W/B)+x].ids.push_back(i);
                b.bins++;
            }
    }
    return tiles;
}
// Raster a whole tile from its simultaneous stack. Sweep x boundaries;
// bit zero wins. Absence of an actor is itself part of the state.
void draw(const Scene& s,const Tile& k,const Plan& plan,Image& out,Bill& b) {
    b.records+=plan.size();
    b.peak=max(b.peak,plan.size());
    if(s.size()>31) throw runtime_error("too many owners");
    vector<pair<I,unsigned>> edges;
    vector<I> left(s.size());
    for(auto [t,w]:plan) {
        if(t<0 || t>=T || w<=0) throw runtime_error("bad time");
        b.ticks.insert(t);
        for(int i:k.ids) {
            left[i]=s[i].at(t);
            b.evals.emplace(t,i);
            ++b.visits;
        }
        for(int y=k.y;y<k.y+B;y++) {
            edges.clear();
            for(int i:k.ids) if(y>=s[i].y && y<s[i].y+18) {
                I l=max(k.x*S,left[i]),r=min((k.x+B)*S,left[i]+18*S);
                if(l<r) {
                    edges.emplace_back(l,1u<<i);
                    edges.emplace_back(r,1u<<i);
                }
            }
            b.rows+=edges.size();
            sort(edges.begin(),edges.end());
            unsigned active=0;
            I x=k.x*S;
            auto fillTo=[&](I end) {
                int owner=active?__builtin_ctz(active)+1:0;
                while(x<end) {
                    int col=x/S;
                    I next=min(end,(col+1)*S);
                    out.mass[owner][y*W+col]+=(next-x)*w;
                    // x positions of the standard four samples, [left,right).
                    for(I j:{1,3,5,7}) {
                        I r=col*S+j*S/8;
                        if(x<=r && r<next) out.four[owner][y*W+col]+=w;
                    }
                    x=next;
                }
            };
            for(auto [end,bit]:edges) {
                fillTo(end);
                active^=bit;
            }
            fillTo((k.x+B)*S);
        }
    }
}
Plan uniformEight() {
    Plan p;
    for(int j=0;j<8;j++) p.push_back({j*T/8,2*T/8});
    return p;
}
enum Mode { U8, Global, Held, Local, NoPairs };
