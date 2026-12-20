// Shared CPU control from 0eac81e9c, shutter/gloss. The light direction is a parameter here.
#pragma once
#include "film.h"
struct Box {
    V lo{1e9,1e9,1e9},hi{-1e9,-1e9,-1e9};
    int begin,end,right=0;
    void add(V p){
        lo={min(lo.x,p.x),min(lo.y,p.y),min(lo.z,p.z)};
        hi={max(hi.x,p.x),max(hi.y,p.y),max(hi.z,p.z)};
    }
};
struct Vertex { V p,n; };
struct Draw {
    int id;
    Material m;
    Motion kind;
    V anchor;
    vector<Vertex> verts;
    vector<array<int,3>> faces;
    vector<Box> boxes;
    int build(int l,int r){
        Box b; b.begin=l; b.end=r;
        for(int i=l;i<r;i++) for(int v:faces[i]) b.add(verts[v].p);
        int slot=boxes.size();boxes.push_back(b);
        if(r-l>6){
            int mid=(l+r)/2;
            V d=b.hi-b.lo;
            auto key=[&](auto f){
                V p=verts[f[0]].p+verts[f[1]].p+verts[f[2]].p;
                return d.x>max(d.y,d.z)?p.x:d.y>d.z?p.y:p.z;
            };
            nth_element(faces.begin()+l,faces.begin()+mid,faces.begin()+r,
                [&](auto a,auto b){return key(a)<key(b);});
            build(l,mid);
            int right=build(mid,r); boxes[slot].right=right;
        }
        return slot;
    }
};
struct World {
    vector<Draw> draws;
    World(){
        auto add=[&](const Mesh& m,bool trans,array<float,4> base,array<float,3> emission,
                     float rough,Motion kind=Motion::Static,V anchor=V{}) {
            Draw d;
            d.id=int(draws.size())+1;
            d.m={{base[0],base[1],base[2]},{emission[0],emission[1],emission[2]},base[3],rough};
            d.kind=kind; d.anchor=anchor;
            assert((base[3]<1)==trans);
            auto read=[](const auto& a,size_t i)->V{return {float(a[i]),float(a[i+1]),float(a[i+2])};};
            for(size_t i=0;i<m.positions.size();i+=3)
                d.verts.push_back({read(m.positions,i),read(m.normals,i)});
            for(size_t i=0;i<m.indices.size();i+=3)
                d.faces.push_back({int(m.indices[i]),int(m.indices[i+1]),int(m.indices[i+2])});
            d.build(0,d.faces.size());
            draws.push_back(std::move(d));
        };
        #include "draws.inc"
        assert(draws.size()==13);
    }
};
struct Pose {
    const Draw* d;
    V origin;
    Matrix rot;
    V local(V v) const {return rot.a*v.x+rot.b*v.y+rot.c*v.z;}
};
struct Frustum {
    struct Plane {V n; double h;};
    array<Plane,5> planes;
    bool intersects(const Box& b) const {
        for(auto [n,h]:planes){
            V p{n.x>0?b.hi.x:b.lo.x,n.y>0?b.hi.y:b.lo.y,n.z>0?b.hi.z:b.lo.z};
            if(dot(n,p)+h < -1e-8) return false;
        }
        return true;
    }
};
struct Face {
    const Draw* draw;
    V a,b,c,n0,n1,n2;
    V u,v,w;
    double determinant;
    bool front;
    int index;
    Face(const Pose& pose,array<int,3> ids,int ordinal=-1):draw(pose.d),index(ordinal){
        auto vertex=[&](int id,V& p,V& n){
            auto q=draw->verts[id];
            p=pose.origin+pose.rot.map(q.p);
            n=pose.rot.map(q.n);
        };
        vertex(ids[0],a,n0);vertex(ids[1],b,n1);vertex(ids[2],c,n2);
        u=cross(b,c);v=cross(c,a);w=cross(a,b);
        determinant=dot(a,u);front=determinant<0;
    }
    // Projective interpolation. Allow extrapolation only for the
    // pixel-rate model, where the centre need not touch this triangle.
    double plane(V ray,V& n,bool extrapolate=false) const {
        double i=dot(ray,u),j=dot(ray,v),k=dot(ray,w);
        double sum=i+j+k;
        if(!extrapolate) {
            if(front?max({i,j,k})>0:min({i,j,k})<0) return 0;
            if(abs(sum)<1e-18) return 0;
        }
        V raw=n0*i+n1*j+n2*k;
        if(dot2(raw)<1e-40) return 0;
        n=normalize(raw)*((sum>0)==front?1:-1);
        return determinant/sum;
    }
    // Independently intersect and interpolate for the reference.
    double direct(V ray,V& n) const {
        V e=b-a,f=c-a,p=cross(ray,f),q=a*(-1),r=cross(q,e);
        double d=dot(e,p);
        if(abs(d)<1e-18) return 0;
        double s=dot(q,p)/d,t=dot(ray,r)/d;
        if(s<0 || t<0 || s+t>1) return 0;
        n=normalize(n0*(1-s-t)+n1*s+n2*t)*(d>0?1:-1);
        return dot(f,r)/d;
    }
};
struct Camera {
    int width,height;
    V eye,forward,right,up;
    double focal;
    vector<Pose> poses;
    Camera(const World& world,int w,double frame,int pin=-1):width(w),height(w*9/16) {
        double time=frame/60.;
        eye=camera_eye(pin>=0?pin/60.:time);forward=normalize(kTarget-eye);
        right=normalize(cross(forward,{0,0,1}));up=cross(right,forward);
        focal=.5*height/tan(.5*float(40*kPi/180));
        for(auto& d:world.draws) {
            auto m=motion(d.kind,d.anchor,time);
            auto row=[&](int i)->V{return {m.at(i,0),m.at(i,1),m.at(i,2)};};
            V offset{m.at(0,3),m.at(1,3),m.at(2,3)};
            poses.push_back({&d,offset-eye,{row(0),row(1),row(2)}});
        }
    }
    V ray(double x,double y) const {
        return forward+right*((x-.5*width)/focal)+up*((.5*height-y)/focal);
    }
    void collect(int x,int y,vector<Face>& candidates) const {
        candidates.clear();
        for(auto& p:poses){
            auto plane=[&](V a,double delta=0)->Frustum::Plane{return {p.local(a),dot(a,p.origin)+delta};};
            Frustum area{{plane(forward,-.1),
                plane(right+forward*((width*.5-x)/focal)),
                plane(right*(-1)+forward*((x+1-width*.5)/focal)),
                plane(up+forward*((y+1-height*.5)/focal)),
                plane(up*(-1)+forward*((height*.5-y)/focal))}};
            auto visit=[&](auto&& self,int i)->void{
                auto& b=p.d->boxes[i];
                if(!area.intersects(b)) return;
                if(b.right){self(self,i+1);self(self,b.right);return;}
                for(int j=b.begin;j<b.end;j++){
                    Face f(p,p.d->faces[j],j);
                    if(!f.front && p.d->m.opacity==1) continue;
                    bool miss=false;
                    for(int k=0;k<5;k++){
                        auto [n,h]=area.planes[k];
                        auto outside=[&](int v){return dot(n,p.d->verts[v].p)+h < -1e-8;};
                        auto ids=p.d->faces[j];
                        if(outside(ids[0]) && outside(ids[1]) && outside(ids[2])) {miss=true;break;}
                    }
                    if(!miss) candidates.push_back(f);
                }
            };
            visit(visit,0);
        }
    }
};
struct Hit {int at,draw;double z;V normal;};
using Stack=vector<Hit>;
void orderHits(Stack& stack) {
    sort(stack.begin(),stack.end(),[](auto a,auto b){
        if(a.z!=b.z) return a.z<b.z;
        return a.draw>b.draw;
    });
    auto last=unique(stack.begin(),stack.end(),[](auto a,auto b){return a.draw==b.draw && a.z==b.z;});
    stack.erase(last,stack.end());
}
void stackAt(const vector<Face>& faces,V ray,bool direct,Stack& stack) {
    stack.clear();
    for(int i=0;i<int(faces.size());i++){
        auto& f=faces[i]; V n;
        double z=direct?f.direct(ray,n):f.plane(ray,n);
        if(z>=.1 && z<=100) stack.push_back({i,f.draw->id,z,n});
    }
    orderHits(stack);
}