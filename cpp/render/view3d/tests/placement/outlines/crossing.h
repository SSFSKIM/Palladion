#pragma once
#include "cells.h"
#include "ribbons.h"

// For a pinhole ray r, each face supplies an affine reciprocal
// camera depth dot(r, (u+v+w)/det). Restrict the equal-depth line
// to both projected triangles before extending it in the partition.
struct Crossings {
    bool finite=false;
    I pairs=0,lines=0,cuts=0,sites=0;
    array<array<I,14>,14> byDraw{};
    void add(const Camera& cam,int x,int y,const vector<Face>& faces,vector<Line>& bins) {
        if(bins.empty() || bins.size()>8) return;
        V o=cam.ray(x,y),dx=cam.right/cam.focal,dy=cam.up*(-1./cam.focal);
        auto starting=bins.size();
        for(auto& a:faces) {
            if(a.draw->m.opacity!=1 || abs(a.determinant)<1e-16) continue;
            for(auto& b:faces) {
                if(b.draw->m.opacity==1 || abs(b.determinant)<1e-16) continue;
                ++pairs;
                V eq=(a.u+a.v+a.w)/a.determinant-(b.u+b.v+b.w)/b.determinant;
                double p=dot(eq,o),u=dot(eq,dx),v=dot(eq,dy);
                if(p+min(0.,u)+min(0.,v)>=0 || p+max(0.,u)+max(0.,v)<=0) continue;
                ++lines;
                Point start,end;
                if(abs(u)>abs(v)) {start={-p/u,0};end={-(p+v)/u,1};}
                else {start={0,-p/v};end={1,-(p+u)/v};}
                double low=0,high=1;
                auto clip=[&](double s,double t) {
                    // Keep non-negative linear values.
                    if(s<0 && t<0) {high=-1;return;}
                    if(s<0) low=max(low,s/(s-t));
                    if(t<0) high=min(high,s/(s-t));
                };
                clip(start.x,end.x);clip(1-start.x,1-end.x);
                clip(start.y,end.y);clip(1-start.y,1-end.y);
                auto ray=[&](Point r){return o+dx*r.x+dy*r.y;};
                for(auto face:{&a,&b}) for(V c:{face->u,face->v,face->w}) {
                    if(face->front) c=c*(-1);
                    clip(dot(ray(start),c),dot(ray(end),c));
                }
                if(high-low<=1e-9) continue;
                Point offset{double(x),double(y)};
                if(finite) bins.push_back({offset+start+(end-start)*low,offset+start+(end-start)*high});
                else bins.push_back({offset+start,offset+end});
                ++cuts;
                ++byDraw[a.draw->id][b.draw->id];
                if(bins.size()>(finite?32u:8u)) break;
            }
            if(bins.size()>(finite?32u:8u)) break;
        }
        sites+=bins.size()!=starting;
    }
    vector<Piece> solve(const Camera& cam,int x,int y,const vector<Face>& faces,
                        vector<Line>& lines,I* spills=nullptr) {
        auto n=lines.size();
        add(cam,x,y,faces,lines);
        if(finite && n!=lines.size()) return ribbons(x,y,lines,spills);
        return partitionPixel(x,y,lines,spills);
    }
    void report() const {
        cout<<"opaqueTrans pairs="<<pairs<<" lines="<<lines<<" cuts="<<cuts<<" sites="<<sites<<endl;
        for(int a=1;a<=13;++a) for(int b=1;b<=13;++b) if(byDraw[a][b])
            cout<<"pair="<<a<<","<<b<<" cuts="<<byDraw[a][b]<<endl;
    }
};

// Show which visible layers change, independently of any projected
// boundary predicate. Stop at the first opaque layer as in the film.
void scan(const World& world,int x,int y,int frame) {
    Camera cam(world,320,frame);
    vector<Face> faces;
    cam.collect(x,y,faces);
    Stack stack;
    for(double v:{.125,.5,.875}) {
        vector<int> prev;
        for(int i=0;i<128;++i) {
            double u=(i+.5)/128;
            stackAt(faces,cam.ray(x+u,y+v),true,stack);
            vector<int> state;
            for(auto& hit:stack) {
                state.push_back(hit.draw);
                if(faces[hit.at].draw->m.opacity==1) {
                    // Also identify which box side ends the path.
                    auto n=hit.normal;
                    state.push_back(100+int(round(n.x+3*n.y+9*n.z)));
                    break;
                }
            }
            if(i && state==prev) continue;
            cout<<"row="<<v<<" from="<<u<<" draws";
            for(auto id:state) cout<<" "<<id;
            cout<<endl;
            prev=state;
        }
    }
}
