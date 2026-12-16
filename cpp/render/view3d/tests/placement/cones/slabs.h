#pragma once
#include "cones.h"

// At one pixel and time. Two sets of one-dimensional occupancy masks
// over the same face ordinals. A set bit is not a visibility decision.
struct Slabs {
    static constexpr int N=8;
    using Group=array<uint64_t,2*N>;
    vector<Group> words;
    I projected=0,sets=0,ands=0,peakBytes=0,clears=0;
    static int cell(double t) {
        return clamp(int(floor(t*N)),0,N-1);
    }
    void build(const Camera& cam,int x,int y,const vector<Face>& faces) {
        words.assign((faces.size()+63)/64,Group{});
        clears+=words.size()*2*N;
        peakBytes=max(peakBytes,I(sizeof(Group)*words.size()));
        for(size_t i=0;i<faces.size();i++) {
            auto& f=faces[i];
            int l=N,b=N,r=-1,t=-1;
            for(auto p:{f.a,f.b,f.c}) {
                double z=dot(cam.forward,p);
                if(z<.1) {l=b=0;r=t=N-1;break;}
                ++projected;
                double u=160-x+cam.focal*dot(cam.right,p)/z;
                double v=90-y-cam.focal*dot(cam.up,p)/z;
                l=min(l,cell(u-1e-8));r=max(r,cell(u+1e-8));
                b=min(b,cell(v-1e-8));t=max(t,cell(v+1e-8));
            }
            uint64_t bit=uint64_t(1)<<(i%64);
            for(int j=l;j<=r;j++) words[i/64][j]|=bit;
            for(int j=b;j<=t;j++) words[i/64][N+j]|=bit;
            sets+=r-l+1+t-b+1;
        }
    }
    I query(const vector<Face>& faces,V ray,double x,double y,Stack& stack) {
        stack.clear();
        I tests=0;
        for(size_t i=0;i<words.size();++i) {
            ++ands;
            uint64_t bits=words[i][cell(x)] & words[i][N+cell(y)];
            for(;bits;bits&=bits-1) {
                ++tests;
                int at=int(i*64)+countr_zero(bits);
                auto& f=faces[at];
                V n;
                double z=f.plane(ray,n);
                if(z>=.1 && z<=100) stack.push_back({at,f.draw->id,z,n});
            }
        }
        orderHits(stack);
        return tests;
    }
    void log() const {
        cout<<"slabs projected="<<projected<<" sets="<<sets<<" wordClears="<<clears
            <<" wordAnds="<<ands<<" peakBytes="<<peakBytes<<endl;
    }
};
