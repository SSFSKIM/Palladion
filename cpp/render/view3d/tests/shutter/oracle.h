#pragma once
#include "projection.h"
#include <optional>
#include <random>

namespace trial {
constexpr U mask=(1u<<20)-1, limit=96;
struct Span {
    U packed,z0,z1,tag;
    U lane() const { return packed&mask; }
    U len() const { return packed>>20; }
    U depth(U at) const {
        if(len()==1) return z0;
        U n=len()-1, x=(at-lane())/4;
        return ((n-x)*z0+x*z1)/n;
    }
};
static_assert(sizeof(Span)==16);
struct Batch { U start=0,size=0,hits=0; };
struct Input {
    U pixels;
    vector<Span> spans;
    Batch fixed;
    array<Batch,8> movers{};
    explicit Input(U p):pixels(p) { assert(p && p*4<=mask); }
    void add(Batch& b,U lane,U n,U z0,U z1,U id,U entity) {
        assert(n>0 && n<=320 && lane+4*(n-1)<pixels*4 && id<=mask);
        assert(entity>0 && entity<=15 && z0<(1<<24)/2 && z1<(1<<24)/2);
        if(!b.size) b.start=spans.size();
        assert(b.start+b.size==spans.size());
        spans.push_back({lane|(n<<20),z0,z1,id|(entity<<20)});
        b.size++; b.hits+=n;
    }
    void shuffleBatch(Batch b,U seed){
        // Fixed Fisher-Yates so ordering does not depend on the STL.
        mt19937 rng(seed);
        for(U n=b.size;n>1;n--) swap(spans[b.start+n-1],spans[b.start+rng()%n]);
    }
    U cap(bool shared) const {
        U n=0;
        for(auto m:movers) n=max(n,m.hits);
        return max(1u,n+(shared?0:fixed.hits));
    }
};
Input scene(int frame,bool frozen=false) {
    Scene s(320,frame,frozen);
    Input in(s.width*s.height);
    for(int j=-1;j<8;j++){
        auto& b=j<0?in.fixed:in.movers[j];
        for(U id=0;id<s.faces.size();id++){
            auto f=s.faces[id];
            if(s.materials[f.draw].dynamic!=(j>=0)) continue;
            Tri t=s.triangle(id,max(0,j));
            I first=s.height,last=-1;
            for(P p:t) { first=min(first,down(p.y,unit)); last=max(last,down(p.y,unit)); }
            for(int y=max(I(0),first);y<=min(last,I(s.height-1));y++) for(int k=0;k<4;k++) {
                auto [l,r]=scan(t,y,k,s.width);
                if(l==r) continue;
                auto depth=[&](int x){
                    P p{x*unit+dx[k],y*unit+dy[k],0};
                    double z=0;
                    for(int i=0;i<3;i++) z+=t[i].iz*edge(t[(i+1)%3],t[(i+2)%3],p);
                    return U(llround(65536*z/edge(t[0],t[1],t[2])));
                };
                in.add(b,4*(y*s.width+l)+k,r-l,depth(l),depth(r-1),id,f.draw+1);
            }
        }
        in.shuffleBatch(b,12345+j);
    }
    return in;
}
Input deep() {
    Input in(65); // partial final workgroup, mostly empty
    for(U i=0;i<73;i++) in.add(in.fixed,0,1,100+i,100+i,100+i,6+i%7);
    in.add(in.fixed,4,3,480,240,42,8);
    in.add(in.fixed,4,3,240,480,41,9);
    in.add(in.fixed,259,1,42,42,210,10);
    in.shuffleBatch(in.fixed,11);
    for(U j=0;j<8;j++){
        // Equal depth at opening, lower face ID wins. Opaque occluder
        // then uncovers every one of the 73 stationary layers.
        in.add(in.movers[j],0,1,172-j*15,172-j*15,1,1);
        in.add(in.movers[j],4,1,480,480,2,7);
    }
    return in;
}
struct Key {
    U z,tag;
    bool operator==(const Key&) const=default;
    bool operator<(Key b) const { return z!=b.z?z>b.z:(tag&mask)<(b.tag&mask); }
};
using Stack=vector<Key>;
struct Picture {
    U red=0,green=0,blue=0,weight=0,code=0,id=0,digest=0,count=0;
    bool operator==(const Picture&) const=default;
};
static_assert(sizeof(Picture)==32);
void fold(Picture& p,U step,U lane,const Stack& a) {
    U w=65535;
    p.digest=p.digest*16777619u+(step*4+lane+1);
    for(auto [z,tag]:a){
        p.digest=(p.digest*16777619u+z)*16777619u+tag;
        p.count++;
        U ent=tag>>20;
        U weight=ent<=5?w:(w+1)/2;
        p.red+=weight*((ent*43)&255);
        p.green+=weight*((ent*23)&255);
        p.blue+=weight*((z>>3)&255);
        p.weight+=weight;
        w-=weight;
    }
    if(!step && !lane && !a.empty()) p.id=a.front().tag>>20;
    if(step==7 && lane==3) {
        auto code=[](U c){return (c+16*65535)/(32*65535);};
        p.code=code(p.red)|(code(p.green)<<8)|(code(p.blue)<<16)|0xff000000u;
    }
}
struct Oracle {
    vector<Picture> picture;
    U peak=0;
    I raw=0,hidden=0,ties=0,late=0;
    explicit Oracle(const Input& in,const function<void(U,U,const Stack&)>& check={}):picture(in.pixels) {
        for(U j=0;j<8;j++){
            vector<Stack> layers(in.pixels*4);
            for(auto b:{in.fixed,in.movers[j]}) for(U i=b.start;i<b.start+b.size;i++){
                auto s=in.spans[i];
                for(U x=0;x<s.len();x++) {
                    U n=s.len()-1;
                    // Independent wide arithmetic for the diagnostic depth.
                    U z=n?U(((n-x)*I(s.z0)+x*I(s.z1))/n):s.z0;
                    layers[s.lane()+4*x].push_back({z,s.tag});
                }
            }
            for(U i=0;i<layers.size();i++){
                auto& a=layers[i];
                sort(a.begin(),a.end());
                peak=max(peak,U(a.size()));
                assert(peak<=limit);
                bool blocked=false;
                for(U k=0;k<a.size();k++){
                    raw++; hidden+=blocked;
                    blocked|=(a[k].tag>>20)<=5;
                    if(k && a[k-1].z==a[k].z) {
                        ties++;
                        assert((a[k-1].tag&mask)<(a[k].tag&mask));
                    }
                }
                if(check) check(j,i,a);
                fold(picture[i/4],j,i%4,a);
                if(j==7 && i%4==0) late+=picture[i/4].id!=(a.empty()?0:a.front().tag>>20);
            }
        }
    }
};
}
