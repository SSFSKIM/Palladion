#pragma once
#include "cells.h"
#include <map>

struct Stats {
    I faces=0,edges=0,open=0,projected=0,boxes=0,lines=0;
    void log() const {
        cout<<"faces="<<faces<<" edges="<<edges<<" open="<<open<<" projected="<<projected
            <<" candidates="<<boxes<<" cuts="<<lines<<endl;
    }
};
struct Edge {int v,w,a,b,sign;};
// sign is positive if both incident faces traverse v->w, negative
// if opposite. Magnitude two denotes a normal discontinuity.
// A fold has both projected interiors on the same side of the edge.
bool contour(int a,int b,int sign,bool opaque) {
    if(opaque && a<=0 && b<=0) return false;
    if(abs(sign)==2) return true;
    if(!a || !b) return a!=b;
    return a==sign*b;
}

using Bins=vector<vector<Line>>;
void binSegment(V a,V b,const Camera& cam,Bins& bins,Stats& stats) {
    ++stats.projected;
    double za=dot(a,cam.forward),zb=dot(b,cam.forward);
    if(za<.1 && zb<.1) return;
    if(za<.1) a=a+(b-a)*((.1-za)/(zb-za));
    if(zb<.1) b=b+(a-b)*((.1-zb)/(za-zb));
    auto project=[&](V p) {
        double z=dot(p,cam.forward);
        return Point{160+cam.focal*dot(p,cam.right)/z,90-cam.focal*dot(p,cam.up)/z};
    };
    auto p=project(a),q=project(b),d=q-p;
    if(abs(d.x)+abs(d.y)<1e-12) return;
    // Enumerate only the x range reached on each pixel row.
    int lo=max(0,int(floor(min(p.y,q.y)))),hi=min(179,int(floor(max(p.y,q.y))));
    for(int y=lo;y<=hi;++y) {
        auto at=[&](double v){return p.x+d.x*clamp((v-p.y)/d.y,0.,1.);};
        double u=d.y?at(y):p.x,v=d.y?at(y+1):q.x;
        int l=max(0,int(floor(min(u,v)))),r=min(319,int(floor(max(u,v))));
        for(int x=l;x<=r;++x) {
            ++stats.boxes;
            double c=det(d,Point{double(x),double(y)}-p);
            if(c+min(0.,d.x)-max(0.,d.y)>=0 || c+max(0.,d.x)-min(0.,d.y)<=0) continue;
            bins[y*320+x].push_back({p,q});
            ++stats.lines;
        }
    }
}

struct Topology {
    const World& world;
    vector<vector<Edge>> edges;
    I comparisons=0,raw=0,stitched=0,stored=0,creases=0;
    explicit Topology(const World& w,bool hard=false):world(w) {
        for(auto& d:w.draws) {
            auto& dst=edges.emplace_back();
            struct Arc {int a,b,face,corner;};
            vector<Arc> arcs;
            for(int i=0;i<int(d.faces.size());++i) {
                auto f=d.faces[i];
                for(int j=0;j<3;++j) arcs.push_back({f[j],f[(j+1)%3],i,j});
            }
            auto consume=[&](bool seam) {
                auto key=[](Arc e){return pair{min(e.a,e.b),max(e.a,e.b)};};
                sort(arcs.begin(),arcs.end(),[&](Arc a,Arc b){++comparisons;return key(a)<key(b);});
                size_t left=0;
                for(size_t i=0;i<arcs.size();) {
                    auto first=arcs[i++];
                    if(i<arcs.size() && key(arcs[i])==key(first)) {
                        auto second=arcs[i++];
                        if(i<arcs.size() && key(arcs[i])==key(first)) throw runtime_error("non-manifold edge");
                        int sign=first.a==second.a?1:-1;
                        if(hard && seam) {
                            auto normal=[&](Arc a,int k) {
                                return d.verts[d.faces[a.face][(a.corner+k)%3]].n;
                            };
                            int j=sign<0?1:0;
                            if(dot2(normal(first,0)-normal(second,j))>1e-12 ||
                               dot2(normal(first,1)-normal(second,1-j))>1e-12) {
                                sign*=2;
                                ++creases;
                            }
                        }
                        dst.push_back({first.a,first.b,first.face,second.face,sign});
                        stitched+=seam;
                    } else arcs[left++]=first;
                }
                arcs.resize(left);
            };
            consume(false);
            raw+=arcs.size();
            // Match position seams only among unmatched corners in a
            // rigid draw. Source precision, never a distance tolerance.
            map<array<double,3>,int> leaders;
            auto remap=[&](int v){
                auto p=d.verts[v].p;
                return leaders.emplace(array{p.x,p.y,p.z},v).first->second;
            };
            for(auto& e:arcs) {e.a=remap(e.a);e.b=remap(e.b);}
            consume(true);
            for(auto e:arcs) dst.push_back({e.a,e.b,e.face,-1,0});
            stored+=dst.size();
        }
        cout<<"setup comparisons="<<comparisons<<" unmatched="<<raw<<" pairsStitched="<<stitched
            <<" edges="<<stored<<" edgeBytes="<<stored*sizeof(Edge)<<" creases="<<creases<<endl;
    }
    Bins collect(const Camera& cam,Stats& stats)const{
        Bins bins(320*180);
        for(auto& pose:cam.poses) {
            auto& d=*pose.d;
            vector<V> vertices;
            for(auto v:d.verts) vertices.push_back(pose.origin+pose.rot.map(v.p));
            vector<int8_t> side;
            for(auto f:d.faces) {
                ++stats.faces;
                double s=dot(vertices[f[0]],cross(vertices[f[1]],vertices[f[2]]));
                side.push_back((s<0)-(s>0));
            }
            for(auto e:edges[d.id-1]) {
                ++stats.edges;
                stats.open+=e.b<0;
                if(contour(side[e.a],e.b<0?0:side[e.b],e.sign,d.m.opacity==1))
                    binSegment(vertices[e.v],vertices[e.w],cam,bins,stats);
            }
        }
        return bins;
    }
};
