#pragma once
#include "area.h"

// Reconstruct screen-space poses from three evaluations. Each pixel chooses
// temporal panels using its corner crossings. Silhouette motion can still
// enter and exit between corners, so this is a quadrature, not a bound.
Projection at(const Motion& face,double t) {
    Projection result=face.p[0];
    for(int i=0;i<3;i++){
        auto& p=face.p;
        result.p[i]=interp(p[0].p[i],p[1].p[i],p[2].p[i],t);
        result.n[i]=interp(p[0].n[i],p[1].n[i],p[2].n[i],t);
    }
    return result;
}
Film integrateCell(const vector<Motion>& tile,Scene scene,double duration,int x,int y,
                   int rule,Counts& w) {
    vector<Motion> support;
    for(auto& face:tile) {
        w.edges++;
        if(face.box.overlaps(x,y,1)) support.push_back(face);
    }
    vector<double> times{0,1};
    for(int a=0;a<2;a++) for(int b=0;b<2;b++)
        events(support,x+a,y+b,{},w,true,&times);
    w.sorted(int(times.size())-2);
    sort(times.begin(),times.end());
    vector<Projection> triangles;
    Film sum;
    for(size_t i=1;i<times.size();i++){
        double dt=times[i]-times[i-1];
        if(dt<1e-10) continue;
        for(int node=0;node<rule;node++) {
            double t=times[i-1]+dt*(rule==1?.5:(node==0?.211324865405187:.788675134594813));
            triangles.clear();
            for(auto& face:support) {
                triangles.push_back(at(face,t));
                w.triangles++;
            }
            w.times++;
            Camera cam=Scene{scene.washer,scene.k+t*duration}.camera();
            auto hit=[&](int j,V q,V view,const Lines& planes){
                const auto &face=triangles[j];
                V normal{};
                for(int k=0;k<3;k++)
                    normal=normal+face.n[k]*(dot(q,planes.e[k])*face.p[k].z);
                V geom=cross(face.p[1]-face.p[0],face.p[2]-face.p[0]);
                if(primitiveSide && geom.z*face.sign>0) normal=normal*(-1);
                V colour=shade(face.id,normal,view,w);
                return Hit{1/dot(q,planes.depth),face.id,colour};
            };
            sum.add(partitioned(triangles,cam,x,y,w,hit),dt/rule);
        }
    }
    return sum;
}

Image sweptArea(const Crop& c,int f,int rule,Counts& w) {
    Image out{},pick{};
    direct(c,Frame(c,f,w),{four[0]},1,false,pick,w);
    for(size_t i=0;i<out.size();++i) out[i].id=pick[i].id;
    vector<double> times={double(f)};
    if(c.washer && f<drop && f+1>drop) times.push_back(drop);
    times.push_back(f+1.);
    for(size_t k=1;k<times.size();k++) {
        double lo=times[k-1],hi=times[k],mid=(lo+hi)/2;
        Scene a{c.washer,lo},m{c.washer,mid},b{c.washer,hi};
        auto A=mesh(a,mid<drop),M=mesh(m,mid<drop),B=mesh(b,mid<drop);
        auto ca=a.camera(),cm=m.camera(),cb=b.camera();
        vector<Motion> faces;
        w.times+=3;
        w.triangles+=3*A.size();
        for(size_t i=0;i<A.size();i++){
            Motion face{{Projection(A[i],ca),Projection(M[i],cm),Projection(B[i],cb)},{}};
            face.bound();
            if(face.box.overlaps(c.x,c.y,side)) faces.push_back(face);
        }
        for(int i=0;i<side*side;i++){
            auto start=w.total();
            Film value=integrateCell(faces,a,hi-lo,c.x+i%side,c.y+i/side,rule,w);
            out[i].film.add(value,hi-lo);
            w.charge(i,start);
        }
    }
    return out;
}
