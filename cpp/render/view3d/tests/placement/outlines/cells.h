#pragma once
#include "../cones/trace.h"
struct Point {
    double x,y;
    Point operator+(Point a)const{return {x+a.x,y+a.y};}
    Point operator-(Point a)const{return {x-a.x,y-a.y};}
    Point operator*(double a)const{return {x*a,y*a};}
};
double det(Point a,Point b){return a.x*b.y-b.x*a.y;}
struct Line { Point a,b; };
using Poly=vector<Point>;
struct Piece { Point centre; double weight; };
vector<Piece> partitionPixel(int x,int y,const vector<Line>& lines,I* spills=nullptr) {
    // Replace this entire pixel at this pose. Never keep a partly
    // processed set of polygons alongside the fallback.
    auto fallback=[&] {
        if(spills) ++*spills;
        vector<Piece> grid;
        for(int j=0;j<4;++j) for(int i=0;i<4;++i)
            grid.push_back({{(i+.5)/4,(j+.5)/4},1./16});
        return grid;
    };
    if(lines.size()>8) return fallback();
    vector<Poly> cells={{{0,0},{1,0},{1,1},{0,1}}};
    Point origin{double(x),double(y)};
    for(auto [a,b]:lines) {
        auto side=[&](Point p){return det(b-a,p-(a-origin));};
        size_t n=cells.size();
        for(size_t i=0;i<n;++i) {
            Poly pos,neg;
            bool above=false,below=false;
            auto v=cells[i].back();
            double f=side(v);
            for(auto p:cells[i]) {
                double g=side(p);
                above|=g>1e-14;
                below|=g< -1e-14;
                if((f<0 && g>0)||(f>0 && g<0)) {
                    auto q=v+(p-v)*(f/(f-g));
                    pos.push_back(q);neg.push_back(q);
                }
                if(g>=0) pos.push_back(p);
                if(g<=0) neg.push_back(p);
                v=p;f=g;
            }
            if(above && below && pos.size()>=3 && neg.size()>=3) {
                if(cells.size()==16) return fallback();
                cells[i]=std::move(pos);
                cells.push_back(std::move(neg));
            }
        }
    }
    vector<Piece> pieces;
    double total=0;
    for(auto& poly:cells) {
        Point moment{};
        double area=0;
        for(size_t i=2;i<poly.size();++i) {
            auto a=poly[0],b=poly[i-1],c=poly[i];
            double s=.5*det(b-a,c-a);
            moment=moment+(a+b+c)*(s/3);
            area+=s;
        }
        if(area<=1e-13) continue;
        pieces.push_back({moment*(1/area),area});
        total+=area;
    }
    if(abs(total-1)>1e-8) throw runtime_error("partition mass drift");
    return pieces;
}
