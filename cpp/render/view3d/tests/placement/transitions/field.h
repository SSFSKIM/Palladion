#pragma once
#include "../outlines/sample.h"
#include "../projection/plane.h"
#include <random>
#include "../projection/search.h"

constexpr int width=56,height=24,frames=96;
struct Sweep {double start,end,weight;};
using Exposure=vector<Sweep>;
struct Strip {
    double y0,y1,l0,l1,r0,r1;
    V light;
    double left(double y) const {return l0+(l1-l0)*((y-y0)/(y1-y0));}
    double right(double y) const {return r0+(r1-r0)*((y-y0)/(y1-y0));}
};
struct Plate {
    vector<Strip> strokes;
    vector<pair<double,double>> clear;
    double mass(const Strip& a,int x,int y,Sweep s)const {
        double t=max(double(y),a.y0),b=min(y+1.,a.y1);
        if(b<=t) return 0;
        double total=0;
        for(auto [l,r]:clear) {
            l=max(l,double(x));r=min(r,x+1.);
            if(r<=l) continue;
            // In the clipped prism x,y,time all range over [0,1].
            auto side=[&](double u,double v) {
                return Plane(r-l,u-v,s.start-s.end).cdf(u+s.start-l);
            };
            double m=side(a.right(t),a.right(b))-side(a.left(t),a.left(b));
            if(m< -1e-7 || m>1+1e-7) throw runtime_error("bad projected mass");
            total+=(r-l)*(b-t)*clamp(m,0.,1.);
        }
        return total;
    }
    V integrated(int x,int y,const Exposure& path)const {
        V v{};
        for(auto s:path) for(auto& a:strokes)
            v=v+a.light*(s.weight*mass(a,x,y,s));
        return v;
    }
    // Independent x lengths on y/time midpoints.
    V direct(int x,int y,const Exposure& path,int n)const {
        V v{};
        for(auto s:path) for(auto& a:strokes) {
            double t=max(double(y),a.y0),b=min(y+1.,a.y1);
            if(b<=t) continue;
            for(int j=0;j<n;++j) {
                double yy=t+(j+.5)*(b-t)/n;
                for(int k=0;k<n;++k) {
                    double q=s.start+(s.end-s.start)*(k+.5)/n;
                    for(auto [l,r]:clear) {
                        double h=max({double(x),l,q+a.left(yy)}),g=min({x+1.,r,q+a.right(yy)});
                        if(g>h) v=v+a.light*((g-h)*(b-t)*s.weight/(n*n));
                    }
                }
            }
        }
        return v;
    }
    bool visible(double x)const {
        for(auto [l,r]:clear) if(x>=l && x<r) return true;
        return false;
    }
    V hit(double x,double y,double centre) const {
        if(!visible(x)) return {};
        for(auto& a:strokes) if(y>=a.y0 && y<a.y1 && x-centre>=a.left(y) && x-centre<a.right(y))
            return a.light;
        return {};
    }
    V dwell(double x,double y,const Exposure& path)const {
        V value{};
        if(!visible(x)) return value;
        for(auto s:path) {
            auto [l,r]=minmax(s.start,s.end);
            if(l==r) value=value+hit(x,y,l)*s.weight;
            else for(auto& a:strokes) if(y>=a.y0 && y<a.y1) {
                double span=min(r,x-a.left(y))-max(l,x-a.right(y));
                if(span>0) value=value+a.light*(s.weight*span/(r-l));
            }
        }
        return value;
    }
};
Plate graphic(bool held) {
    // Disjoint strips of a cut-out arrow with bright accents. Static
    // bars nearer the camera block the missing x ranges.
    V teal{.04,.58,.92},gold{4.,1.32,.11},white{8,7,6};
    Plate p{{
        {3.25,8.25,.5,.5,.5,6.75,teal},
        {8.25,9.14,-7.4,-7.4,6.75,7.86,gold},
        {9.14,14.86,-7.4,-7.4,-6.93,-6.93,teal},
        {9.14,14.86,-5.59,-5.59,-5.47,-5.47,white},
        {9.14,14.86,-4.35,-4.35,-4.08,-4.08,gold},
        {9.14,14.86,-2.75,-2.75,-1.95,-1.95,teal},
        {10.05,13.95,-1.95,-1.95,-1.8,-1.8,white},
        {9.14,14.86,-1.8,-1.8,7.86,7.86,teal},
        {14.86,15.75,-7.4,-7.4,7.86,6.75,gold},
        {15.75,20.75,.5,.5,6.75,.5,teal}
    },{{0,18.375},{19.75,32.25},{33.875,56}}};
    if(held) {
        for(auto& a:p.strokes) {
            a.y0+=.219;a.y1+=.219;
            a.l0+=.12*a.y0;a.l1+=.12*a.y1;
            a.r0+=.12*a.y0;a.r1+=.12*a.y1;
        }
        p.clear={{0,16.13},{18.02,31.87},{34.16,56}};
    }
    return p;
}
V display(V v) {return Film{v+V{.018,.012,.026},1}.code();}
