#pragma once
#include "suite.h"
struct Pose {double t,weight;};
using Poses=vector<Pose>;
#include "pattern.cpp"
namespace t0=palladion::render::tier0;
struct Bill {int knots=0,pieces=0,probes=0;};
Poses fit(const Spans& spans,bool joint,bool separate=false,Bill* cost=nullptr) {
    // The square travels horizontally at nine pixels per unit. Every
    // pixel's coverage is continuous and affine between consecutive
    // edge/pixel alignments. One common basis serves the entire row.
    Poses p;
    double lo=INFINITY,hi=-INFINITY;
    for(auto z:spans) for(double t:{z.start,z.end}) {
        lo=min(lo,z.value(t));hi=max(hi,z.value(t));
    }
    if(hi-lo<1e-12) return {{.5,1}};
    vector<double> grid={lo};
    int scale=joint?18:9;
    for(int i=int(floor(lo*scale))+1;i<ceil(hi*scale);i++) {
        double v=double(i)/scale;
        if(v>lo+1e-12 && v<hi-1e-12) grid.push_back(v);
    }
    grid.push_back(hi);
    if(cost) cost->knots=grid.size();
    vector<double> m(grid.size());
    for(auto z:spans) {
        double x=z.value(z.start),y=z.value(z.end),d=z.end-z.start;
        if(y<x) swap(x,y);
        if(x==y && separate) {
            p.push_back({(z.start+z.end)*.5,d});
            continue;
        }
        for(size_t j=1;j<grid.size();j++) {
            if(cost) ++cost->pieces;
            double l=grid[j-1],r=grid[j];
            double a=max(l,x),b=min(r,y);
            if(x==y) {
                if(x<l || x>r) continue;
            } else if(b<=a) continue;
            double u=((a+b)*.5-l)/(r-l);
            double w=x==y?d:d*(b-a)/(y-x);
            m[j-1]+=w*(1-u);
            m[j]+=w*u;
            if(x==y) break;
        }
    }
    for(size_t j=0;j<grid.size();j+=2) {
        double weight=m[j],moment=m[j]*grid[j];
        if(j+1<grid.size()) {weight+=m[j+1];moment+=m[j+1]*grid[j+1];}
        if(!weight) continue;
        double q=moment/weight;
        // Recover an actual time on the first branch reaching q.
        bool found=false;
        for(auto z:spans) {
            if(cost) ++cost->probes;
            if(!z.a) continue;
            double t=(q-z.b)/z.a;
            if(t>=z.start-1e-12 && t<=z.end+1e-12) {
                p.push_back({clamp(t,z.start,z.end),weight});
                found=true;break;
            }
        }
        if(!found) throw runtime_error("no inverse");
    }
    double sum=0;
    for(auto point:p) sum+=point.weight;
    if(abs(sum-1)>1e-9) throw runtime_error("mass drift");
    return p;
}
double pointAlpha(double x,int pixel) {
    auto& s=t0::standard_pattern();
    int hits=0;
    for(double u:s.x) hits+=abs((pixel+u-64.)/9-x)<1;
    return hits/64.;
}
// Mean over one known affine branch for the time-changing light control.
void evaluatePlan(const Graph& g,Frame f,bool joint,bool separate,const char* title) {
    auto support=describe(g,f);
    Bill cost;
    auto p=fit(support.spans,joint,separate,&cost);
    array<double,6> peak{};
    vector<double> v;
    for(int pixel=53;pixel<86;pixel++) {
        double exact=0,offset=0;
        for(auto z:support.spans) {
            exact+=integrate(z,pixel);
            z.b+=.5/9;
            offset+=integrate(z,pixel);
        }
        array<double,6> a{};
        for(auto [t,w]:p) {
            double u=round(t*ticks)/ticks;
            double target=direct(g,f,t,v),realized=direct(g,f,u,v);
            a[0]+=w*coverage(target,pixel);
            a[1]+=w*coverage(realized,pixel);
            a[2]+=w*coverage(target+.5/9,pixel);
            a[3]+=w*pointAlpha(realized,pixel);
            a[4]+=w*pointAlpha(realized+.5/9,pixel);
            // A lamp pulses on the *return* only in the f2 witness.
            if(t>76./256) a[5]+=w*coverage(target,pixel);
        }
        double returning=0;
        for(auto z:support.spans) {
            z.start=max(z.start,76./256);
            if(z.end>z.start) returning+=integrate(z,pixel);
        }
        array<double,6> truth={exact,exact,offset,exact,offset,returning};
        for(int j=0;j<6;++j) peak[j]=max(peak[j],abs(a[j]-truth[j]));
    }
    cout<<title<<" joint="<<joint<<" separate="<<separate<<" knots="<<cost.knots
        <<" pairs="<<cost.pieces<<" inverse="<<cost.probes<<" poses="<<p.size()
        <<" ideal="<<peak[0]<<" snapped="<<peak[1]<<" offset="<<peak[2]
        <<" grid64="<<peak[3]<<" offset64="<<peak[4]<<" lamp="<<peak[5]<<endl;
    if(peak[0]>1e-9 || (joint && peak[2]>1e-9)) throw runtime_error("basis lost coverage");
}
void budget() {
    auto g=square();
    auto support=describe(g,{2});
    auto p=fit(support.spans,false);
    vector<double> v;
    double alpha=0;
    for(auto r:p) alpha+=r.weight*coverage(direct(g,{2},r.t,v),77);
    cout<<"poses="<<p.size()<<" pixel77="<<alpha<<endl;
    if(p.size()>8 || abs(alpha-3./256)>1e-10) throw runtime_error("missed at fixed budget");
    for(bool joint:{false,true}) {
        for(bool separate:{false,true}) evaluatePlan(g,{2},joint,separate,"square");
        evaluatePlan(composed(false),{17,76},joint,false,"overlap");
        evaluatePlan(fold(6),{0},joint,false,"fold");
    }
}
