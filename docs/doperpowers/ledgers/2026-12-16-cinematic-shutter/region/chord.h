#pragma once
#include "area.h"

// Alternative to allocating every cell of an arrangement. Choose the axis
// along which coverage varies; integrate two parallel chords through the pixel.
// Each chord is exact in its piecewise constant visibility, not in shading.
// This candidate uses projected triangles, not scan.h's ray arrangement.
template<class MakeHit>
Film chords(const vector<Projection>& triangles,Camera cam,int x,int y,Counts& w,
            MakeHit makeHit,bool vertical) {
    struct Segment { double a,b; int face; };
    vector<Lines> planes;
    for(auto& triangle:triangles){
        w.edges++;
        planes.emplace_back(triangle,x,y);
    }
    Film sum;
    for(double offset:{.211324865405187,.788675134594813}){
        V origin=vertical?V{offset,0,1}:V{0,offset,1};
        V dir=vertical?V{0,1,0}:V{1,0,0};
        vector<double> knots{0,1};
        vector<Segment> segments;
        for(int i=0;i<int(planes.size());i++){
            if(!planes[i].valid) continue;
            double lo=0,hi=1;
            for(V plane:planes[i].e){
                w.tests++;
                double start=dot(origin,plane),step=dot(dir,plane);
                if(step>0) lo=max(lo,-start/step);
                else if(step<0) hi=min(hi,-start/step);
                else if(start<0) hi=lo;
                if(lo>=hi) break;
            }
            if(hi<=lo) continue;
            if(lo>0){knots.push_back(lo);w.cuts++;}
            if(hi<1){knots.push_back(hi);w.cuts++;}
            for(auto& s:segments){
                w.pairs++;
                double l=max(lo,s.a),r=min(hi,s.b);
                if(l>=r) continue;
                V diff=planes[i].depth-planes[s.face].depth;
                double step=dot(dir,diff);
                if(step==0) continue;
                double u=-dot(origin,diff)/step;
                if(u>l && u<r){knots.push_back(u);w.cuts++;}
            }
            segments.push_back({lo,hi,i});
        }
        w.sorted(int(knots.size())-2);
        sort(knots.begin(),knots.end());
        Stack hits;
        for(size_t k=1;k<knots.size();k++){
            double l=knots[k-1],h=knots[k],m=.5*(l+h);
            if(h-l<1e-12) continue;
            V point=origin+dir*m;
            V view=cam.view(x+point.x,y+point.y);
            hits.clear();
            for(auto& s:segments){
                w.tests++;
                if(s.a<=m && s.b>m)
                    hits.push_back(makeHit(s.face,point,view,planes[s.face]));
            }
            sum.add(resolve(hits,w).film,.5*(h-l));
        }
    }
    return sum;
}
