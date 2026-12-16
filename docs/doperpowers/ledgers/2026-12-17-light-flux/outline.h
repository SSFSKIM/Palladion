#pragma once
#include "integral.h"

struct Segment { V a,b; };
using Boundary=vector<Segment>;
struct CountEdges {
    long vertical=0,visits=0,slots=0,crossings=0,compares=0,out=0,brdf=0;
    long peak=0;
};
// Remove the sweep's internal vertical seams. Top/bottom still may have
// collinear vertices. The resulting segments are oriented, not loop ordered.
Boundary contour(const vector<Trap>& cells,CountEdges& m) {
    Boundary out;
    vector<tuple<double,double,int>> events;
    for(auto r:cells) {
        out.push_back({{r.a,r.la,0},{r.b,r.lb,0}});
        out.push_back({{r.b,r.hb,0},{r.a,r.ha,0}});
        events.emplace_back(r.a,r.la,-1);events.emplace_back(r.a,r.ha,1);
        events.emplace_back(r.b,r.lb,1);events.emplace_back(r.b,r.hb,-1);
    }
    m.vertical+=events.size();
    sort(events.begin(),events.end(),[&](auto a,auto b){++m.compares;return a<b;});
    double prev=0;
    int w=0;
    for(auto [x,y,d]:events) {
        if(w&&y>prev) out.push_back({{x,w<0?y:prev,0},{x,w<0?prev:y,0}});
        w+=d;
        prev=y;
    }
    assert(!w);
    m.peak=events.capacity()*sizeof(events[0])+out.capacity()*sizeof(Segment);
    return out;
}
// Procedural screen description, reprojected at each receiver. In the light
// plane, normal coordinates are dimensionless periods. Prove the end caps
// are outside this light before treating the constraints as infinite bands.
struct Bars {
    V n,t;
    double pitch,base;
    static constexpr double width=.023/.148;
    Bars(int f,int family,V p) {
        double angle=family?1.51:.043,h=(1.65+.72*family)/H;
        n={cos(angle),sin(angle),0};t={-n.y,n.x,0};
        pitch=.148/h;
        V d=V{1.6,0,0}-p*(1-h);
        base=(dot(n,d)+.074*f/(frames-1.))/h;
        assert(abs(dot(t,d))+h*R*(abs(t.x)+abs(t.y))<3);
    }
    double coord(V a)const{return (dot(a,n)-base)/pitch;}
    bool blocked(V a)const{
        double u=coord(a),j=floor(u);
        return j>=-15&&j<=15&&u-j<width;
    }
    V world(double u,double y)const{return n*(base+u*pitch)+t*y;}
    Boundary clip(const Boundary& in,CountEdges& m)const{
        Boundary out;
        array<vector<double>,62> chords;
        for(auto [a,b]:in) {
            ++m.visits;
            double x=coord(a),y=coord(b);
            bool reverse=x>y;
            if(reverse){swap(x,y);swap(a,b);}
            V cursor=a;
            auto emit=[&](V q){
                if(length2(q-cursor)>0)out.push_back(reverse?Segment{q,cursor}:Segment{cursor,q});
            };
            if(x==y){if(!blocked(a))emit(b); continue;}
            // [x,y) assigns a crossing through a vertex exactly once when
            // its neighbours straddle the plane, twice or never at extrema.
            for(int j=max(-15,int(floor(x)));j<=min(15,int(floor(y)));++j) {
                ++m.slots;
                if(j+width<x||j>=y)continue;
                auto crossing=[&](int side,double u){
                    V p=a+(b-a)*((u-x)/(y-x));
                    if(x<=u&&u<y) {
                        chords[2*(j+15)+side].push_back(dot(p,t));++m.crossings;
                    }
                    return p;
                };
                if(x<=j)emit(crossing(0,j));
                cursor=j+width<=y?crossing(1,j+width):b;
            }
            emit(b);
        }
        long bytes=sizeof(chords);
        for(int i=0;i<62;i++) {
            auto& z=chords[i];
            bytes+=z.capacity()*sizeof(double);
            assert(z.size()%2==0);
            sort(z.begin(),z.end(),[&](double a,double b){++m.compares;return a<b;});
            double u=i/2-15+(i%2?width:0);
            for(size_t j=0;j<z.size();j+=2) {
                if(z[j]==z[j+1])continue;
                V a=world(u,z[j]),b=world(u,z[j+1]);
                out.push_back(i%2?Segment{b,a}:Segment{a,b});
            }
        }
        m.peak=max(m.peak,bytes+long((in.capacity()+out.capacity())*sizeof(Segment)));
        return out;
    }
};
struct Moment {
    V first;
    double mass=0;
    Moment(const Boundary& edges,V o,double width,V v) {
        o.z=v.z=0;
        V sum;
        for(auto [a,b]:edges) {
            V x=squash(a-o,v)/width+V{0,0,1},y=squash(b-o,v)/width+V{0,0,1};
            double l=sqrt(length2(cross(x,y))),d=dot(x,y);
            double f=l<1e-18?1/d:atan2(l,d)/l;
            mass+=.5*cross(a-o,b-o).z*f;
            sum=sum+V{b.y-a.y,a.x-b.x,0}*f;
        }
        // Integrate grad(1/Q) and undo the squared slope matrix.
        double c=1-length2(v);
        first=(sum+v*(dot(sum,v)*(1+c)/sq(c)))*(-.5*sq(width));
    }
};
struct Answer { V flux,centroid,linear; };
Answer integrate(const Boundary& edges,const Site& s,CountEdges& m) {
    m.out+=edges.size();
    if(edges.empty())return {};
    Approx a(s);
    ++m.brdf;
    Moment diffuse(edges,a.p,H,{}),glossy(edges,a.o,a.width,a.v);
    V f=a.diff*diffuse.mass+a.spec*glossy.mass;
    if(glossy.mass<1e-14)return {f,f,f};
    // The omitted smooth numerator need not be constant. Try evaluating it
    // at the global weighted centroid, or correcting with an affine fit.
    auto numerator=[&](V d) {
        ++m.brdf;
        V l=a.o+d-s.p,h=unit(unit(l)+s.view);
        double F=.04+.96*pow(1-dot(h,s.view),5);
        V diff=s.base*((1-F)/numbers::pi*12*sq(H/length2(l)));
        return (s.density(l)-diff)*sq(1+length2(squash(d,a.v))/sq(a.width));
    };
    V x{a.width,0,0},y{0,a.width,0};
    V correction=((numerator(x)-numerator(x*(-1)))*glossy.first.x+
                  (numerator(y)-numerator(y*(-1)))*glossy.first.y)/ (2*a.width);
    return {f,a.diff*diffuse.mass+numerator(glossy.first/glossy.mass)*glossy.mass,f+correction};
}
