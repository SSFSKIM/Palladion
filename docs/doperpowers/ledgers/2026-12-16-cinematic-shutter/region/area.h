#pragma once
#include "events.h"

// Reference-quality control for the spatial problem. Partition the pixel
// into convex regions with fixed membership *and* order before shading.
// This intentionally exposes the cost of the partition; no cap or timing.
using Polygon=vector<V>; // homogeneous (x,y,1), relative to pixel corner
struct Cut {
    Polygon positive,negative;
};
Cut split(const Polygon& p,V line,Counts& w) {
    Cut out;
    V a=p.back();
    double u=dot(a,line);
    for(V b:p) {
        double v=dot(b,line);
        w.tests++;
        if((u<0 && v>0) || (u>0 && v<0)) {
            V hit=a+(b-a)*(u/(u-v));
            out.positive.push_back(hit);
            out.negative.push_back(hit);
            w.cuts++;
        }
        if(v>=0) out.positive.push_back(b);
        if(v<=0) out.negative.push_back(b);
        a=b;u=v;
    }
    return out;
}
pair<V,double> centroid(const Polygon& p,Counts& w) {
    V c{};
    double area2=0;
    for(size_t i=2;i<p.size();i++){
        w.tests++;
        double weight=cross(p[i-1]-p[0],p[i]-p[0]).z;
        c=c+(p[0]+p[i-1]+p[i])*weight;
        area2+=weight;
    }
    if(area2<=1e-15) return {{},0.};
    return {c/(3*area2),.5*area2};
}
struct Region {
    Polygon p;
    vector<int> faces;
};
struct Lines {
    V e[3],depth;
    bool valid=false;
    Lines(const Projection& proj,int x,int y) {
        V q[3];
        for(int i=0;i<3;i++) q[i]={proj.p[i].x-x,proj.p[i].y-y,1};
        double det=dot(q[0],cross(q[1],q[2]));
        if(abs(det)<1e-13) return;
        for(int i=0;i<3;i++){
            e[i]=cross(q[(i+1)%3],q[(i+2)%3])/det;
            depth=depth+e[i]*proj.p[i].z;
        }
        valid=true;
    }
};
void partition(vector<Region>& cells,const vector<Lines>& planes,int id,Counts& w) {
    auto &f=planes[id];
    if(!f.valid) return;
    size_t before=cells.size();
    for(size_t i=0;i<before;i++){
        auto &p=cells[i].p;
        bool outside=false,complete=true;
        for(V line:f.e){
            bool plus=false;
            for(V v:p){
                w.tests++;
                double s=dot(line,v);
                plus|=s>0;
                complete&=s>=0;
            }
            if(!plus){outside=true;break;}
        }
        if(outside) continue;
        if(!complete){
            Polygon in=p;
            vector<Polygon> left;
            for(V line:f.e){
                Cut fragments=split(in,line,w);
                if(fragments.negative.size()>=3) left.push_back(move(fragments.negative));
                in=move(fragments.positive);
                if(in.size()<3) break;
            }
            if(in.size()<3) continue;
            cells[i].p=move(in);
            for(auto& poly:left){
                auto old=cells[i].faces;
                cells.push_back({move(poly),move(old)});
            }
        }
        cells[i].faces.push_back(id);
    }
}
// Two plane depths agree on a line in image space. Even with membership
// fixed, sorting only at the centroid would miss an order swap within a cell.
void depthPieces(const Region& cell,const vector<Lines>& planes,Counts& w,vector<Polygon>& pieces) {
    pieces.clear();
    pieces.push_back(cell.p);
    for(size_t i=0;i<cell.faces.size();i++) for(size_t j=0;j<i;j++) {
        w.pairs++;
        V line=planes[cell.faces[i]].depth-planes[cell.faces[j]].depth;
        size_t old=pieces.size();
        for(size_t k=0;k<old;k++) {
            bool pos=false,neg=false;
            for(V p:pieces[k]){
                w.tests++;
                double s=dot(line,p);
                pos|=s>1e-13;
                neg|=s< -1e-13;
            }
            if(!pos||!neg) continue;
            auto splitCell=split(pieces[k],line,w);
            pieces[k]=move(splitCell.positive);
            pieces.push_back(move(splitCell.negative));
        }
    }
}
template<class MakeHit>
Film partitioned(const vector<Projection>& triangles,Camera cam,int x,int y,Counts& w,MakeHit makeHit,
                 bool defer=false) {
    vector<Region> cells={{{{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, {}}};
    vector<Lines> planes;
    for(size_t i=0;i<triangles.size();i++){
        w.edges++;
        planes.emplace_back(triangles[i],x,y);
        Box box;
        for(auto p:triangles[i].p) box.add(p);
        if(box.overlaps(x,y,1)) partition(cells,planes,int(i),w);
    }
    Film sum;
    vector<Polygon> pieces;
    vector<Visible> moments(defer?triangles.size():0);
    Stack hits;
    double area=0;
    int count=0;
    for(auto& cell:cells){
        depthPieces(cell,planes,w,pieces);
        for(auto& poly:pieces){
            auto [q,weight]=centroid(poly,w);
            if(weight==0) continue;
            ++count;
            V view=cam.view(x+q.x,y+q.y);
            hits.clear();
            for(int i:cell.faces){
                w.tests++;
                if(defer) hits.push_back({1/dot(q,planes[i].depth),triangles[i].id,{},i});
                else hits.push_back(makeHit(i,q,view,planes[i]));
            }
            area+=weight;
            sum.add(resolve(hits,w,nullptr,weight,defer?moments.data():nullptr,q).film,weight);
        }
    }
    // Same triangle, pixel, light time and facing only. Collapse the
    // *visible* footprint after order and transmission, not raw coverage.
    for(size_t i=0;i<moments.size();++i) {
        w.tests++;
        if(moments[i].mass<=0) continue;
        auto q=moments[i].first/moments[i].mass;
        auto hit=makeHit(i,q,cam.view(x+q.x,y+q.y),planes[i]);
        sum.signal=sum.signal+hit.radiance*moments[i].mass;
    }
    if(abs(1-area)>1e-9) throw runtime_error("pixel partition not conservative");
    w.maxCells=max(w.maxCells,(long long)count);
    return sum;
}

Image integrateArea(const Crop& c,int f,int panels,Counts& w) {
    Image out{},pick{};
    direct(c,Frame(c,f,w),{four[0]},1,false,pick,w);
    for(size_t i=0;i<out.size();i++) out[i].id=pick[i].id;
    vector<double> times;
    for(int i=0;i<=panels;i++) times.push_back(f+double(i)/panels);
    if(c.washer && f<drop && f+1>drop) times.push_back(drop);
    sort(times.begin(),times.end());
    for(size_t t=1;t<times.size();t++) for(double z:{-.5773502691896258,.5773502691896258}){
        double half=(times[t]-times[t-1])*.5;
        Frame frame(c,times[t-1]+half*(1+z),w);
        vector<Projection> faces;
        for(auto& face:frame.faces){
            faces.emplace_back(face.f,frame.cam);
            w.triangles++; // additional projection
        }
        for(int i=0;i<side*side;i++){
            auto before=w.total();
            auto hit=[&](int j,V,V view,const Lines&){
                auto& face=frame.faces[j];
                V b=face.weights(view*(-1));
                return Hit{b.x,face.f.id,shade(face.f.id,face.normal(b),view,w)};
            };
            out[i].film.add(partitioned(faces,frame.cam,c.x+i%side,c.y+i/side,w,hit),half);
            w.charge(i,before);
        }
    }
    return out;
}
