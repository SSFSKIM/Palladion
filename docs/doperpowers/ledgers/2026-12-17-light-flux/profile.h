// The projected shadow boundary is the sum of CCW triangle boundaries,
// NOT a parity mask. Folded surfaces can contribute two copies of an edge.
#pragma once
#include "pilot.h"
#include <map>
#include <tuple>

struct Meter {
    Cost ray;
    long faces=0,insertions=0,edgeKeys=0,filtered=0,candidates=0,signs=0;
    long lines=0,pairs=0,slabs=0,visits=0,sorts=0,cells=0,lookups=0,angles=0,brdf=0;
    long scratch=0;
};
struct FaceSign {
    V n;
    double d;
    int at(V p) const {double v=d-dot(n,p);return (v>0)-(v<0);}
};
struct Edge {
    V a,b;
    int fixed=0;
    vector<FaceSign> varying;
};
V project(V v,V p) {return p+(v-p)*(H/v.z);}
struct Patch {
    vector<Edge> edges;
    Patch(const Mesh& world,V lo,V hi,Meter& m) {
        auto less=[](V a,V b){return tie(a.x,a.y,a.z)<tie(b.x,b.y,b.z);};
        auto cmp=[&](pair<V,V> a,pair<V,V> b){
            ++m.edgeKeys;
            if(less(a.first,b.first))return true;
            if(less(b.first,a.first))return false;
            return less(a.second,b.second);
        };
        map<pair<V,V>,Edge,decltype(cmp)> pool(cmp);
        for(auto f:world.t) {
            ++m.faces;
            V n=cross(f[1]-f[0],f[2]-f[0]);
            // Orientation is affine in receiver position. Its extrema over
            // the entire patch decide which signs vary from site to site.
            V a{n.x<0?hi.x:lo.x,n.y<0?hi.y:lo.y,0};
            FaceSign test{n,dot(n,f[0])};
            int sa=test.at(a),sb=test.at(hi+lo-a);
            for(int j=0;j<3;j++){
                V x=f[j],y=f[(j+1)%3];
                int dir=less(x,y)?1:-1;
                if(dir<0) swap(x,y);
                ++m.insertions;
                auto& e=pool[{x,y}];
                e.a=x;e.b=y;
                if(sa==sb) e.fixed+=dir*sa;
                else e.varying.push_back({n*dir,test.d*dir});
            }
        }
        for(auto& [key,e]:pool) {
            if(!e.fixed&&e.varying.empty()) continue;
            ++m.filtered;
            V a=project(e.a,hi),b=project(e.b,hi);
            V c=project(e.a,lo),d=project(e.b,lo);
            // Keep edges below -R too: they set the initial winding.
            if(min(a.x,b.x)>R||max(c.x,d.x)<-R||min(a.y,b.y)>R)continue;
            edges.push_back(move(e));
        }
    }
};
struct Trap {
    double a,b,la,lb,ha,hb;
    double area() const {return (b-a)*.5*(ha+hb-la-lb);}
    bool inside(V l) const {
        if(l.x<a||l.x>=b) return false;
        double t=(l.x-a)/(b-a);
        return l.y>=la+(lb-la)*t&&l.y<ha+(hb-ha)*t;
    }
};
struct Line {
    double a,b,y,slope;
    int jump;
    double at(double x) const {return y+(x-a)*slope;}
};
vector<Trap> solve(const Patch& patch,V p,Meter& m,bool parity=false) {
    vector<Line> lines{{-R,R,-R,0,0},{-R,R,R,0,0}};
    vector<double> cut{-R,R};
    m.candidates+=patch.edges.size();
    for(auto& e:patch.edges) {
        int d=e.fixed;
        for(auto t:e.varying) {++m.signs; d+=t.at(p);}
        if(!d)continue;
        V a=project(e.a,p),b=project(e.b,p);
        if(a.x>b.x){swap(a,b);d=-d;}
        double l=max(-R,a.x),r=min(R,b.x);
        if(l>=r||min(a.y,b.y)>R)continue;
        double k=(b.y-a.y)/(b.x-a.x);
        Line next{l,r,a.y+(l-a.x)*k,k,d};
        cut.push_back(l);cut.push_back(r);
        for(auto q:lines) {
            ++m.pairs;
            double x=max(q.a,l),y=min(q.b,r);
            if(x>=y||k==q.slope)continue;
            double t=x+(q.at(x)-next.at(x))/(k-q.slope);
            if(t>x&&t<y&&abs(q.at(t))<=R)cut.push_back(t);
        }
        lines.push_back(next);
    }
    m.lines+=lines.size()-2;
    auto cmp=[&](auto a,auto b){++m.sorts;return a<b;};
    sort(cut.begin(),cut.end(),cmp);
    vector<pair<double,int>> active;
    vector<Trap> out;
    // Continue a trapezoid across unrelated events if its sides did not change.
    vector<pair<int,int>> last(lines.size(),{-1,-1});
    for(size_t j=1;j<cut.size();j++){
        double a=cut[j-1],b=cut[j],x=(a+b)*.5;
        if(x<=a||x>=b) continue;
        ++m.slabs;
        active.clear();
        int count=0;
        for(int i=0;i<int(lines.size());i++) {
            ++m.visits;
            auto l=lines[i];
            if(x<l.a||x>=l.b) continue;
            double y=l.at(x);
            if(y<-R) count+=l.jump;
            else if(y<=R)active.emplace_back(y,i);
        }
        sort(active.begin(),active.end(),cmp);
        for(size_t k=1;k<active.size();k++) {
            auto [lo,i]=active[k-1];
            auto [hi,h]=active[k];
            count+=lines[i].jump;
            if((parity?count%2:count)||hi<=lo)continue;
            auto& [prev,id]=last[i];
            if(prev==h&&out[id].b==a) {
                auto& r=out[id]; r.b=b;r.lb=lines[i].at(b);r.hb=lines[h].at(b);
            } else {
                id=int(out.size());prev=h;
                out.push_back({a,b,lines[i].at(a),lines[i].at(b),lines[h].at(a),lines[h].at(b)});
            }
        }
    }
    m.cells+=out.size();
    m.scratch=max(m.scratch,long(lines.capacity()*sizeof(Line)+cut.capacity()*sizeof(double)+
        active.capacity()*sizeof(active[0])+last.capacity()*sizeof(last[0])+out.capacity()*sizeof(Trap)));
    return out;
}
