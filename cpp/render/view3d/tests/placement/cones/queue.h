#pragma once
#include "directed.h"

// Order is per-pixel, per-time; a hot pixel needs all draws to determine
// transmittance, even when there is only one light-emitting candidate.
struct QueueRun {
    Budget work;
    Slabs slabs;
    vector<Image> pixels=vector<Image>(320*180);
    I poses=0,project=0,links=0,maxLinks=0,hot=0,groups=0,maxGroup=0;
    I comparisons=0,maxFaces=0;
    void frame(const World& world,const Plan& plan,int frame,double rough,int times) {
        vector<pair<int,int>> bins;
        vector<Face> posed,emitters,blockers;
        for(int j=0;j<times;++j) {
            Camera cam(world,320,frame+.5*(j+.5)/times);
            bins.clear();posed.clear();
            for(auto [draw,id]:plan.keys) {
                auto& pose=cam.poses[draw-1];
                Face f(pose,pose.d->faces[id],id);
                ++poses;
                if(!f.front && f.draw->m.opacity==1) continue;
                int left=320,right=-1,top=180,bottom=-1;
                for(V v:{f.a,f.b,f.c}) {
                    double z=dot(cam.forward,v);
                    if(z<.1) throw runtime_error("queue requires near clipping");
                    ++project;
                    double x=160+cam.focal*dot(cam.right,v)/z;
                    double y=90-cam.focal*dot(cam.up,v)/z;
                    left=min(left,int(floor(x-1e-8)));right=max(right,int(floor(x+1e-8)));
                    top=min(top,int(floor(y-1e-8)));bottom=max(bottom,int(floor(y+1e-8)));
                }
                for(int y=max(0,top);y<=min(179,bottom);++y)
                    for(int x=max(0,left);x<=min(319,right);++x)
                        bins.emplace_back(y*320+x,int(posed.size()));
                posed.push_back(f);
            }
            maxFaces=max(maxFaces,I(posed.size()));
            links+=bins.size();
            maxLinks=max(maxLinks,I(bins.size()));
            sort(bins.begin(),bins.end(),[&](auto a,auto b){++comparisons;return a<b;});
            for(size_t i=0;i<bins.size();) {
                ++groups;
                int p=bins[i].first;
                emitters.clear();
                do {emitters.push_back(posed[bins[i++].second]);}
                while(i<bins.size() && bins[i].first==p);
                maxGroup=max(maxGroup,I(emitters.size()));
                hot+=integrate(cam,p%320,p/320,rough,~0u,times,false,work,pixels[p],
                               emitters,blockers,false,&slabs);
            }
        }
    }
};

void compareQueue(const Index& idx,int frame,double rough,int times) {
    auto plan=idx.collect(320,frame,rough,true);
    QueueRun q;
    q.frame(idx.world,plan,frame,rough,times);
    Budget ref;
    double worst=0;
    I marked=0;
    for(int p=0;p<320*180;p++) {
        auto bits=plan.map[p];
        marked+=bits!=0;
        auto control=directed(idx.world,p%320,p/320,frame,rough,bits,times,.5,false,ref);
        worst=max(worst,peak(q.pixels[p].shine-control.shine));
    }
    cout<<"f="<<frame<<" rough="<<rough<<" times="<<times<<" marked="<<marked
        <<" swept="<<plan.work.kept<<" delta="<<worst<<endl;
    cout<<"eager gathers="<<marked*times<<" ";ref.log();
    q.slabs.log();
    cout<<"sort="<<q.comparisons<<" keyBytes="<<plan.keys.size()*sizeof(Plan::Key)
        <<" maxPosedBytes="<<q.maxFaces*sizeof(Face)<<" maxLinkBytes="<<q.maxLinks*sizeof(pair<int,int>)<<endl;
    cout<<"posed="<<q.poses<<" projected="<<q.project<<" links="<<q.links<<" maxLinks="<<q.maxLinks
        <<" groups="<<q.groups<<" maxGroup="<<q.maxGroup<<" gathers="<<q.hot<<" ";q.work.log();
    if(worst>1e-9 || q.work.lights!=ref.lights) throw runtime_error("queued core mismatch");
    if(q.hot>=marked*times || q.work.cones>=ref.cones) throw runtime_error("did not reduce work");
    if(q.work.tests>=ref.tests) throw runtime_error("visibility still scans entire frustum");
}
