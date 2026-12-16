#pragma once
#include "trace.h"

// Adversarial search outside the map. Project all triangle centroids
// directly at three times, without the visibility BVH or normal index.
// Rank the closest directions, not the noisiest reference errors.
void audit(const Index& idx,int frame,double rough) {
    auto plan=idx.collect(320,frame,rough);
    vector<double> rank(320*180);
    for(double phase:{.013,.493,.987}) {
        Camera cam(idx.world,320,frame+.5*phase);
        for(auto& pose:cam.poses) {
            auto& d=*pose.d;
            for(auto tri:d.faces) {
                Face f(pose,tri);
                if(!f.front && d.m.opacity==1) continue;
                V p=(f.a+f.b+f.c)/3;
                double z=dot(p,cam.forward);
                if(z<.1 || z>100) continue;
                int x=int(floor(160+cam.focal*dot(p,cam.right)/z));
                int y=int(floor(90-cam.focal*dot(p,cam.up)/z));
                if(x<0 || x>=320 || y<0 || y>=180) continue;
                V n=normalize(f.n0+f.n1+f.n2)*(f.front?1:-1);
                double nh=dot(n,normalize(sun-normalize(p)));
                int key=y*320+x;
                rank[key]=max(rank[key],nh);
            }
        }
    }
    vector<int> sorted;
    for(int i=0;i<320*180;++i) if(!plan.map[i] && rank[i]>0) sorted.push_back(i);
    sort(sorted.begin(),sorted.end(),[&](int i,int j){
        return rank[i]!=rank[j]?rank[i]>rank[j]:i<j;
    });
    if(sorted.empty()) throw runtime_error("missing unmarked controls");
    Trace trace;
    auto sample=[&](int p,int n,int k) {
        // Never use the map to discard reference hits.
        return trace.expose(idx.world,p%320,p/320,frame,rough,n,k,true,~0u);
    };
    int first=sorted.front(),boundary=-1;
    for(int p:sorted) {
        if(p==first) continue;
        auto a=sample(p,4,8);
        if(a.any!=a.all) {boundary=p;break;}
    }
    if(boundary<0) throw runtime_error("missing mixed silhouette control");
    for(int p:{first,boundary}) {
        auto a=sample(p,4,8),b=sample(p,4181,96);
        auto s=sample(p,1597,96),t=sample(p,4181,48);
        double a2=sq(max(.002,sq(rough)));
        double ratio=sq(a2/(1-(1-a2)*sq(rank[p])));
        // Isolate untapered specular sampling error on the reference
        // backdrop. Coverage, emission, and diffuse are fixed.
        auto tail=[&](const Image& u){
            Film fixed=b.beauty;
            fixed.L=fixed.L-b.spec+u.spec;
            return peak(fixed.code()-b.beauty.code());
        };
        auto gap=[&](const Image& u){return peak(u.beauty.code()-b.beauty.code());};
        double visible=max({a.maxRatio,b.maxRatio,s.maxRatio,t.maxRatio});
        cout<<"unmarked "<<frame<<" r="<<rough<<" xy="<<p%320<<","<<p/320
            <<" near="<<(first==p)<<" mixed="<<(a.all!=a.any)<<" ratio="<<ratio
            <<" visible="<<visible<<" W="<<a.beauty.w<<","<<b.beauty.w
            <<" spec="<<peak(a.spec)<<","<<peak(b.spec)
            <<" error="<<gap(a)<<" space="<<gap(s)<<" time="<<gap(t)
            <<" tail="<<tail(a)<<" space="<<tail(s)<<" time="<<tail(t)<<endl;
        if(max(ratio,visible)>.04)
            throw runtime_error("missed core outside swept map");
    }
}
