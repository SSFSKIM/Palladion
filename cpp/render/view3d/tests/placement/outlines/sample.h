#pragma once
#include "outline.h"
#include "../cones/slabs.h"
struct Sites {
    Film beauty;
    unsigned any=0,all=~0u;
    int low=100000,high=0;
    bool mixed() const {return (any!=all || low!=high);}
};
struct Counter { I rays=0,tests=0,lights=0; };
struct Pixel {
    vector<Face> faces;
    Stack stack;
    Sites sample(const Camera& cam,int x,int y,const vector<Piece>& pieces,Counter& work,Slabs* slabs=nullptr) {
        Sites result;
        if(slabs) slabs->build(cam,x,y,faces);
        for(auto [p,w]:pieces) {
            V ray=cam.ray(x+p.x,y+p.y);
            V eye=normalize(ray)*(-1);
            ++work.rays;
            if(slabs) work.tests+=slabs->query(faces,ray,p.x,p.y,stack);
            else {
                work.tests+=faces.size();
                stackAt(faces,ray,false,stack);
            }
            double through=1;
            unsigned seen=0;
            int layers=0;
            for(auto& h:stack) {
                ++work.lights;
                ++layers;
                seen|=1u<<h.draw;
                auto m=faces[h.at].draw->m;
                auto light=shade(m,h.normal,eye);
                result.beauty.add({light.total(),1},w*through*m.opacity);
                through*=1-m.opacity;
                if(!through) break;
            }
            result.any|=seen;
            result.all&=seen;
            result.low=min(result.low,layers);
            result.high=max(result.high,layers);
        }
        return result;
    }
};
const vector<Piece> lanes={{{.375,.125},.25},{{.875,.375},.25},{{.125,.625},.25},{{.625,.875},.25}};
