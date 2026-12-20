#pragma once
// Include globally after sphere_base.inc and rim::{Pixel,Set}.
// Use only the generic motion bounds and support functions. sweep::Gate
// itself excludes the wrong pair of draws for this comparison.
#include "../2026-12-20-axis-predepth/sweep.h"

namespace rim::screen {
using curved::insist;
inline bool foreign(int id){return id!=1&&id!=5;}

// Check the decision after freezing it. At every R15 and M192 pose use
// the world collector (instantaneous frusta) and clip projected triangles.
// One overlapping triangle does not imply visible contamination: try an
// interior ray through the clipped polygon against the whole hit stack.
inline bool contact(const Camera& c,Pixel p,const Face& face,V& probe){
    using ballLight::Node;
    ballLight::Polygon q,s;
    for(V a:{face.a,face.b,face.c}){
        double d=dot(c.forward,a);
        insist(d>.1&&d<100,"rim audit clip domain");
        q.push({160-p.first+c.focal*dot(c.right,a)/d,
                90-p.second-c.focal*dot(c.up,a)/d,{}});
    }
    s.clip(q,[](Node n){return n.x;});q.clip(s,[](Node n){return 1-n.x;});
    s.clip(q,[](Node n){return n.y;});q.clip(s,[](Node n){return 1-n.y;});
    double twice=0,x=0,y=0;
    for(int i=0;i<q.size;++i){
        Node a=q.p[i],b=q.p[(i+1)%q.size];
        x+=a.x;y+=a.y;twice+=a.x*b.y-a.y*b.x;
    }
    if(abs(twice)<=2e-12)return false;
    probe=c.ray(p.first+x/q.size,p.second+y/q.size);
    return true;
}

inline void audit(const World& world,int f,const Set& sites,const Set& kept,bool auditOnly){
    if(sites.empty())return;
    if(!auditOnly&&f==31){
        insist(sites.count({190,122})&&!kept.count({190,122}),"missing wave refusal");
        ballLight::negative(world,31,190,122);
    }
    if(!auditOnly&&f==32){
        Camera opening(world,320,32);
        for(Pixel p:{Pixel{173,138},Pixel{174,138},Pixel{181,148}}){
            insist(sites.count(p)&&curved::clear(opening,32,p),"missing old positive");
            cout<<"rimWitness f=32 p="<<p.first<<","<<p.second<<" admitted="<<kept.count(p)<<'\n';
        }
    }

    struct Seen {bool overlap=false,first=false,lane=false;};
    std::map<Pixel,Seen> evidence;
    for(auto p:sites)evidence.try_emplace(p);
    vector<Face> faces;
    Stack hits;
    long queries=0,collected=0,clips=0,lanes=0,probes=0,tests=0;
    std::map<int,long> first;
    for(int j=0;j<200;++j){
        Camera c(world,320,f+(j<8?j/15.:.5*(j-8+.5)/192));
        for(auto& [p,e]:evidence){
            // Once confirmed, still finish checking for an R15 lane.
            if(e.lane||(j>=8&&e.first))continue;
            bool allowed=kept.count(p);
            c.collect(p.first,p.second,faces);
            ++queries;collected+=long(faces.size());
            auto trace=[&](V ray,bool lane){
                stackAt(faces,ray,true,hits);tests+=long(faces.size());
                insist(!hits.empty(),"missing rim floor");
                int id=hits.front().draw;
                if(foreign(id)){
                    insist(!allowed,"admitted foreign first hit");
                    if(!e.first)++first[id];
                    e.first=true;e.lane|=lane;
                }
            };
            if(j<8)for(int k=0;k<4;++k){
                auto offset=ballLight::lanes[k];
                ++lanes;trace(c.ray(p.first+offset[0],p.second+offset[1]),true);
                if(j==0&&k==2&&f==31&&p==Pixel{190,122})
                    insist(hits.front().draw==6,"lost opening wave first hit");
            }
            if(!e.first)for(const Face& face:faces){
                if(!foreign(face.draw->id))continue;
                ++clips;
                V ray;
                if(!contact(c,p,face,ray))continue;
                insist(!allowed,"admitted foreign triangle overlap");
                e.overlap=true;
                ++probes;trace(ray,false);
                if(e.first)break;
            }
        }
    }
    long fixed=0,extra=0,projection=0,unknown=0;
    for(auto [p,e]:evidence)if(!kept.count(p)){
        if(e.lane)++fixed;
        else if(e.first)++extra;
        else if(e.overlap)++projection;
        else ++unknown;
    }
    cout<<"rimGuardAudit f="<<f<<" auditOnly="<<auditOnly<<" firstOnR15Lane="<<fixed
        <<" otherFirst="<<extra<<" projectedOnly="<<projection<<" unresolved="<<unknown
        <<" queries="<<queries<<" collected="<<collected<<" clips="<<clips
        <<" laneRays="<<lanes<<" polygonRays="<<probes<<" directTests="<<tests;
    for(auto [id,n]:first)cout<<" firstDraw"<<id<<"="<<n;
    cout<<'\n';
}

struct Bill {
    long corners=0,draws=0,boxes=0,pairs=0,leaves=0,triangles=0,oblique=0,axes=0;
    long domain=0,leafSaved=0;
    std::map<int,long> refused;
};

using Walls=std::array<sweep::Plane,4>;
inline Walls walls(const Camera& c,const Pose& pose,Pixel p){
    auto make=[&](V n){return sweep::Plane{pose.local(n),dot(n,pose.origin)};};
    auto [x,y]=p;
    return {make(c.right+c.forward*((160-x)/c.focal)),
            make(c.right*(-1)+c.forward*((x+1-160)/c.focal)),
            make(c.up*(-1)+c.forward*((90-y)/c.focal)),
            make(c.up+c.forward*((y+1-90)/c.focal))};
}

// Each side is nonnegative throughout the pixel cone. A single strict
// separating side at BOTH ends, padded for angular curvature, excludes a
// whole triangle. A convex combination of two sides is just as safe:
// same bound, no division by depth. Search for that combination when a
// triangle misses the corner but overlaps both raster-axis intervals.
inline bool apart(const Draw& d,std::array<int,3> ids,const Walls& a,const Walls& z,
                  double pad,Bill& w){
    ++w.triangles;
    std::array<std::array<double,4>,6> h;
    int i=0;
    for(const auto* planes:{&a,&z})for(int id:ids){
        V u=d.verts[id].p;
        for(int k=0;k<4;++k){
            const auto& p=(*planes)[k];
            h[i][k]=dot(p.n,u)+p.h+pad;
        }
        ++i;
    }
    for(int k=0;k<4;++k)
        if(std::all_of(h.begin(),h.end(),[&](const auto& t){return t[k]<0;}))return true;
    for(int x:{0,1})for(int y:{2,3}){
        ++w.axes;
        // (1-s)*hx + s*hy < 0 at every vertex of the endpoint pair.
        double lo=0,hi=1;
        for(const auto& t:h){
            double u=t[x],v=t[y];
            if(u>=0&&v>=0){hi=0;break;}
            if(u>=0)lo=max(lo,u/(u-v));
            if(v>=0)hi=min(hi,u/(u-v));
        }
        if(lo>=hi)continue;
        double s=.5*(lo+hi);
        if(std::all_of(h.begin(),h.end(),[&](const auto& t){return (1-s)*t[x]+s*t[y]<0;})){
            ++w.oblique;
            return true;
        }
    }
    return false;
}

struct Cone {
    Camera a,z;
    vector<sweep::Envelope> inputs;
    long total=0;
    Cone(const World& world,int f):a(world,320,f),z(world,320,f+.5){
        insist(f>=30&&f<=32&&a.poses.size()==13&&z.poses.size()==13&&
               a.focal==z.focal&&a.focal>200&&-dot(a.eye,a.forward)>8.01,"rim sweep domain");
        for(int i=0;i<13;++i){
            const auto& left=a.poses[i];
            const auto& right=z.poses[i];
            const Draw& d=*left.d;
            insist(&d==right.d&&d.id==i+1&&!d.boxes.empty(),"rim sweep draw");
            if(!foreign(d.id))continue;
            double pad=0;
            insist(sweep::bound(d,pad),"unknown motion");
            inputs.push_back({&left,&right,pad});
            total+=long(d.faces.size());
        }
        insist(total==993444-2048-9024,"rim competitor set");
    }

    bool clear(Pixel p,Bill& w)const{
        auto [x,y]=p;
        insist(x>=0&&y>=0&&x<320&&y<180,"rim off screen");
        // The camera orbit rotates all floor intersections together.
        // The floor is convex and the entire moving sphere stays above it
        // (centre z >= .6, radius <= .300001). Test even BEHIND the ball.
        for(int u:{x,x+1})for(int v:{y,y+1}){
            ++w.corners;
            V r=a.ray(u,v);
            if(!(r.z<-.1&&dot2(a.eye+r*(-a.eye.z/r.z))<sq(5.99))){
                ++w.domain;
                return false;
            }
        }
        long covered=0,before=w.leaves;
        for(auto input:inputs){
            ++w.draws;
            const Draw& d=*input.a->d;
            const auto start=walls(a,*input.a,p),end=walls(z,*input.z,p);
            auto visit=[&](auto&& self,int n)->bool{
                ++w.boxes;
                const Box& b=d.boxes[n];
                for(int k=0;k<4;++k){
                    ++w.pairs;
                    if(sweep::apart(b,start[k],end[k],input.excess)){
                        covered+=b.end-b.begin;
                        return true;
                    }
                }
                if(b.right)return self(self,n+1)&&self(self,b.right);
                ++w.leaves;
                for(int j=b.begin;j<b.end;++j){
                    if(!apart(d,d.faces[j],start,end,input.excess,w))return false;
                    ++covered;
                }
                return true;
            };
            if(!visit(visit,0)){
                ++w.refused[d.id];
                return false;
            }
        }
        insist(covered==total,"incomplete sweep coverage");
        w.leafSaved+=w.leaves!=before;
        return true;
    }
};
} // namespace rim::screen

namespace rim {
inline Set guard(const World& world,int f,const Set& sites,bool auditOnly){
    screen::Bill w;
    Set pass;
    if(!sites.empty()){
        screen::Cone cone(world,f);
        for(auto p:sites)if(cone.clear(p,w))pass.insert(p);
    }
    long declined=w.domain;
    for(auto it:w.refused)declined+=it.second;
    curved::insist(pass.size()+declined==sites.size(),"rim census accounting");
    cout<<"rimGuard f="<<f<<" auditOnly="<<auditOnly<<" queried="<<sites.size()
        <<" clear="<<pass.size()<<" includingLeafSaves="<<w.leafSaved
        <<" refused="<<declined<<" floorDomain="<<w.domain;
    for(auto [id,n]:w.refused)cout<<" firstUnresolvedDraw"<<id<<"="<<n;
    cout<<" corners="<<w.corners<<" draws="<<w.draws<<" transformedPlanes="<<8*w.draws
        <<" boxes="<<w.boxes<<" planePairs="<<w.pairs<<" leaves="<<w.leaves
        <<" trianglePairs="<<w.triangles<<" vertexPlaneTests="<<24*w.triangles
        <<" cornerAxes="<<w.axes<<" obliqueRejects="<<w.oblique<<'\n';
    screen::audit(world,f,sites,pass,auditOnly);
    return pass;
}
} // namespace rim
