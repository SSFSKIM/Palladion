#pragma once
#include "scene.h"
namespace vis::workload {
#include "geometry.inc"

Scene load(int width,int height) {
    Scene s;
    constexpr double time=17./60;
    const V3 eye=camera_eye(time),front=normalize(kTarget-eye);
    const V3 right=normalize(cross(front,{0,0,1})),up=cross(right,front);
    const double focal=.5*height/std::tan(.5*float(40*kPi/180));
    int draws=0, clipped=0, faces=0;
    auto add=[&](const Mesh& mesh,bool trans,array<float,4>,array<float,3>,float,
                 Motion kind=Motion::Static,V3 anchor={}) {
        ++draws;
        M4 m=motion(kind,anchor,time);
        vector<V3> verts;
        for (size_t i=0;i<mesh.positions.size();i+=3) {
            auto v=[&](int j) {return float(mesh.positions[i+j]);};
            auto row=[&](int r) {return m.at(r,0)*v(0)+m.at(r,1)*v(1)+m.at(r,2)*v(2)+m.at(r,3);};
            V3 a=V3{row(0),row(1),row(2)}-eye;
            verts.push_back({dot(a,right),dot(a,up),dot(a,front)});
        }
        auto screen=[&](V3 p)->Vertex {
            require(p.z>.099 && p.z<100,"outside depth range");
            return {{.5*width+p.x*focal/p.z,.5*height-p.y*focal/p.z},1/p.z};
        };
        for (size_t i=0;i<mesh.indices.size();i+=3) {
            ++faces;
            V3 last=verts[mesh.indices[i+2]], polygon[4];
            int n=0;
            for (int j=0;j<3;j++) {
                V3 b=verts[mesh.indices[i+j]];
                if ((last.z<.1)!=(b.z<.1))
                    polygon[n++]=last+(b-last)*((.1-last.z)/(b.z-last.z));
                if (b.z>=.1) polygon[n++]=b;
                last=b;
            }
            if (n!=3) ++clipped;
            for (int k=2;k<n;k++) {
                auto a=screen(polygon[0]),b=screen(polygon[k-1]),c=screen(polygon[k]);
                auto det=(b.p-a.p).cross(c.p-a.p);
                if (std::abs(det)<1e-13 || (!trans && det>0)) continue;
                if (det<0) std::swap(b,c);
                s.push_back({{a,b,c},!trans,draws});
            }
        }
    };
    #include "draws.inc"
    require(draws==13 && faces==993444,"workload mismatch");
    std::cout<<"w3d f17 "<<width<<"x"<<height<<" submitted="<<faces<<" nearCountChange="<<clipped
             <<" projected="<<s.size()<<"\n";
    return s;
}
} // namespace vis::workload
