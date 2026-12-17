#pragma once
#include "cells.h"

// Integrate *finite* segments by vertical trapezoids. Break at every
// vertex and intersection so the order of active edges is fixed inside
// an open slab. Extra breaks outside the pixel's y range are harmless.
vector<Piece> ribbons(int x,int y,const vector<Line>& lines,I* spills) {
    auto retry=[&] {
        if(spills) ++*spills;
        vector<Piece> grid;
        for(int j=0;j<4;++j) for(int i=0;i<4;++i)
            grid.push_back({{(i+.5)/4,(j+.5)/4},1./16});
        return grid;
    };
    if(lines.size()>32) return retry();
    vector<double> events={0,1};
    vector<Line> edges={{{0,0},{1,0}},{{0,1},{1,1}}};
    auto add=[&](double t){if(t>0 && t<1) events.push_back(t);};
    Point origin{double(x),double(y)};
    for(auto [p,q]:lines) {
        p=p-origin;q=q-origin;
        if(q.x<p.x) swap(p,q);
        add(p.x);add(q.x);
        if(q.x-p.x<1e-12) continue;
        for(auto [a,b]:edges) {
            double den=det(q-p,b-a);
            if(!den) continue;
            double t=det(a-p,b-a)/den,u=det(a-p,q-p)/den;
            if(t>0 && t<1 && u>0 && u<1) add(p.x+t*(q.x-p.x));
        }
        edges.push_back({p,q});
    }
    sort(events.begin(),events.end());
    vector<Piece> pieces;
    double mass=0;
    for(size_t j=1;j<events.size();++j) {
        double l=events[j-1],r=events[j],d=r-l,m=(l+r)*.5;
        if(d<=1e-12) continue;
        vector<pair<double,double>> ends;
        for(auto [a,b]:edges) if(a.x<m && b.x>m) {
            auto at=[&](double t){return clamp(a.y+(b.y-a.y)*((t-a.x)/(b.x-a.x)),0.,1.);};
            ends.emplace_back(at(l),at(r));
        }
        sort(ends.begin(),ends.end(),[](auto a,auto b){return a.first+a.second<b.first+b.second;});
        for(size_t i=1;i<ends.size();++i) {
            auto [bl,br]=ends[i-1];
            auto [tl,tr]=ends[i];
            double hl=tl-bl,hr=tr-br,area=.5*d*(hl+hr);
            if(area<=1e-13) continue;
            if(pieces.size()==96 || min(hl,hr)<-1e-6) return retry();
            // Two triangle centroids, weighted by left/right height.
            double u=l+d*(hl+2*hr)/(3*(hl+hr));
            double v=((bl+tl+br)*hl+(br+tr+tl)*hr)/(3*(hl+hr));
            pieces.push_back({{u,v},area});
            mass+=area;
        }
    }
    if(abs(mass-1)>1e-8) throw runtime_error("ribbon mass drift");
    return pieces;
}
