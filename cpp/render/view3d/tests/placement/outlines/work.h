#pragma once
#include "pilot.h"
#include "../cones/slabs.h"

struct Routes {
    // Face planes in object space. Only the ordinary, oppositely
    // traversed interior edges can be discarded as a packet.
    struct Packet {
        Bounds normal;
        double lo=1e30,hi=-1e30;
        bool special=false;
        bool keep(V eye) const {
            if(special) return true;
            V c=normal.centre(),r=(normal.hi-normal.lo)*.5;
            double d=dot(c,eye),radius=dot(r,each(eye,[](double a){return abs(a);}));
            return d+lo-radius<1e-8 && d+hi+radius> -1e-8;
        }
    };
    static constexpr int width=16;
    vector<vector<Packet>> packets;
    I groups=0,transforms=0;
    const Topology& topo;
    explicit Routes(const Topology& t):topo(t) {
        I count=0,planes=0;
        for(auto& d:t.world.draws) {
            auto& edges=t.edges[d.id-1];
            auto& all=packets.emplace_back((edges.size()+width-1)/width);
            count+=all.size();
            for(size_t i=0;i<edges.size();++i) {
                auto e=edges[i];
                auto& p=all[i/width];
                if(e.sign!=-1) {p.special=true;continue;}
                for(int j:{e.a,e.b}) {
                    auto ids=d.faces[j];
                    V a=d.verts[ids[0]].p,b=d.verts[ids[1]].p,c=d.verts[ids[2]].p;
                    V n=cross(b-a,c-a);
                    ++planes;
                    if(dot2(n)<1e-24) {p.special=true;continue;}
                    n=normalize(n);
                    p.normal.add(n);
                    double k=-dot(a,n);
                    p.lo=min(p.lo,k);p.hi=max(p.hi,k);
                }
            }
        }
        cout<<"planeTestsAtSetup="<<planes<<" packets="<<count<<" packetBytes="<<count*sizeof(Packet)<<endl;
    }
    Bins collect(const Camera& cam,Stats& stats) {
        Bins bins(320*180);
        for(auto& pose:cam.poses) {
            auto& d=*pose.d;
            auto& edges=topo.edges[d.id-1];
            auto& all=packets[d.id-1];
            V eye=pose.local(pose.origin*(-1));
            vector<int8_t> cached(d.faces.size(),2);
            auto vertex=[&](int i){++transforms;return pose.origin+pose.rot.map(d.verts[i].p);};
            auto side=[&](int i)->int {
                if(i<0) return 0;
                if(cached[i]==2) {
                    ++stats.faces;
                    auto f=d.faces[i];
                    double s=dot(vertex(f[0]),cross(vertex(f[1]),vertex(f[2])));
                    cached[i]=(s<0)-(s>0);
                }
                return cached[i];
            };
            for(size_t j=0;j<all.size();++j) {
                ++groups;
                if(!all[j].keep(eye)) continue;
                for(size_t i=j*width;i<min(edges.size(),(j+1)*width);++i) {
                    auto e=edges[i];
                    ++stats.edges;
                    stats.open+=e.b<0;
                    if(contour(side(e.a),side(e.b),e.sign,d.m.opacity==1))
                        binSegment(vertex(e.v),vertex(e.w),cam,bins,stats);
                }
            }
        }
        return bins;
    }
};

bool same(Point a,Point b){return a.x==b.x && a.y==b.y;}
struct Order {
    I bounded=0,pairs=0,copied=0;
    vector<Face> subset;
    struct Range {size_t begin,end;Bounds box;bool active=false;};
    vector<Range> runs;
    void filter(const vector<Face>& faces) {
        runs.clear();subset.clear();
        if(faces.empty() || faces.front().draw->m.opacity!=1 || faces.back().draw->m.opacity==1) return;
        for(size_t i=0;i<faces.size();) {
            Range r{i,i,{}};
            do {
                ++bounded;
                auto& f=faces[i++];
                r.box.add(f.a);r.box.add(f.b);r.box.add(f.c);
            } while(i<faces.size() && i-r.begin<16 && faces[i].draw==faces[r.begin].draw);
            r.end=i;
            runs.push_back(r);
        }
        auto overlap=[](V hi,V lo){return hi.x+1e-8>=lo.x && hi.y+1e-8>=lo.y && hi.z+1e-8>=lo.z;};
        for(auto& a:runs) {
            if(faces[a.begin].draw->m.opacity!=1) break;
            for(auto& b:runs) if(faces[b.begin].draw->m.opacity!=1) {
                ++pairs;
                if(overlap(a.box.hi,b.box.lo) && overlap(b.box.hi,a.box.lo)) a.active=b.active=true;
            }
        }
        for(auto& r:runs) if(r.active)
            subset.insert(subset.end(),faces.begin()+r.begin,faces.begin()+r.end);
        copied+=subset.size();
    }
};
void measure(Routes& routes,int frame) {
    Stats eager,lazy;
    auto& topo=routes.topo;
    routes.transforms=routes.groups=0;
    Pixel pixel;
    Crossings base,fast;
    base.finite=fast.finite=true;
    Order order;
    Slabs slabs;
    Counter ref,candidate;
    I calls=0,indexed=0;
    for(int j=0;j<8;++j) {
        Camera cam(topo.world,320,frame+.5*j/8);
        auto a=topo.collect(cam,eager),b=routes.collect(cam,lazy);
        for(int i=0;i<320*180;++i) {
            if(a[i].size()!=b[i].size()) throw runtime_error("missing contour");
            for(size_t k=0;k<a[i].size();++k)
                if(!same(a[i][k].a,b[i][k].a) || !same(a[i][k].b,b[i][k].b))
                    throw runtime_error("contour order");
            if(a[i].empty()) continue;
            ++calls;
            int x=i%320,y=i/320;
            cam.collect(x,y,pixel.faces);
            auto full=base.solve(cam,x,y,pixel.faces,a[i]);
            if(b[i].size()<=8) order.filter(pixel.faces);
            else order.subset.clear();
            auto quick=fast.solve(cam,x,y,order.subset,b[i]);
            if(full.size()!=quick.size()) throw runtime_error("lost depth region");
            for(size_t k=0;k<full.size();++k)
                if(full[k].weight!=quick[k].weight || !same(full[k].centre,quick[k].centre))
                    throw runtime_error("changed coverage");
            auto u=pixel.sample(cam,x,y,full,ref);
            bool use=quick.size()>=6;
            indexed+=use;
            auto v=pixel.sample(cam,x,y,quick,candidate,use?&slabs:nullptr);
            if(u.beauty.w!=v.beauty.w || peak(u.beauty.L-v.beauty.L)!=0)
                throw runtime_error("changed visibility");
        }
    }
    cout<<"frame="<<frame<<" eager ";eager.log();
    cout<<"lazy ";lazy.log();
    cout<<"packets="<<routes.groups<<" transforms="<<routes.transforms<<" rangesFaces="<<order.bounded
        <<" rangePairs="<<order.pairs<<" copiedFaces="<<order.copied<<" pairs="<<base.pairs<<","<<fast.pairs
        <<" cuts="<<base.cuts<<","<<fast.cuts<<endl;
    cout<<"calls="<<calls<<" indexed="<<indexed<<" rays="<<ref.rays<<" tests="<<ref.tests<<","<<candidate.tests
        <<" lights="<<ref.lights<<","<<candidate.lights<<endl;
    slabs.log();
    if(lazy.edges>=eager.edges || fast.pairs>=base.pairs || candidate.tests>=ref.tests)
        throw runtime_error("no workload reduction");
}
