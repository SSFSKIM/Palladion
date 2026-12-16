#pragma once
#include "scene.h"
namespace ribbon {
// Oracle slices at fixed surface u. In y, the feasible exposure time
// is between upper/lower envelopes of lines. Split at ALL intersections,
// including changes of sign of their difference. Midpoints are exact
// for those linear lengths, leaving only the outer u quadrature.
double timeArea(Motion m,double pixel,double u) {
    struct Line {double b,k; double operator()(double y) const {return b+k*y;}};
    Line lines[5]={{0,0},{1,0}};
    bool lower[5]={true,false};
    int n=2;
    double lo=0,hi=1;
    auto positive=[&](double a,double b,double c) { // a+b*y+c*t>=0
        if (c!=0) {
            lines[n]={-a/c,-b/c}; lower[n++]=c>0;
        } else if (b>0) lo=std::max(lo,-a/b);
        else if (b<0) hi=std::min(hi,-a/b);
        else if (a<0) hi=-1;
    };
    double x=m.base+m.width*u;
    positive(x-pixel,m.shear,m.speed);
    positive(pixel+1-x,-m.shear,-m.speed);
    positive(x-m.cut,m.shear-m.tilt,m.speed-m.travel);
    if (hi<=lo) return 0;
    double ends[12]={lo,hi};
    int k=2;
    for (int i=0;i<n;i++) for (int j=0;j<i;j++) {
        if (lines[i].k==lines[j].k) continue;
        double y=(lines[j].b-lines[i].b)/(lines[i].k-lines[j].k);
        if (lo<y && y<hi) ends[k++]=y;
    }
    std::sort(ends,ends+k);
    double area=0;
    for (int i=1;i<k;i++) {
        double y=.5*(ends[i-1]+ends[i]), t0=0,t1=1;
        for (int j=2;j<n;j++) {
            if (lower[j]) t0=std::max(t0,lines[j](y));
            else t1=std::min(t1,lines[j](y));
        }
        area+=std::max(0.,t1-t0)*(ends[i]-ends[i-1]);
    }
    return area;
}
int resolution(const Mesh& mesh) {return mesh.s.waves>=9 ? 131072 : 32768;}
Film dense(const Mesh& mesh,Motion m,double x,int count) {
    Film f;
    for (int i=0;i<count;i++) {
        double u=(i+.5)/count, w=m.width*timeArea(m,x,u)/count;
        f.area+=w;
        if (w>0) f.energy+=w*mesh.light(u);
    }
    return f;
}
Film lanes(const Mesh& mesh,Motion m,double pixel,Work& w,double offset) {
    Film f;
    double xs[]={.375,.875,.125,.625},ys[]={.125,.375,.625,.875};
    for (int step=0;step<8;++step) for (int i=0;i<4;++i) {
        double x=pixel+xs[i],y=ys[i],t=(step+offset)/8;
        double u=(x-m.base-m.shear*y-m.speed*t)/m.width;
        w.pointTests++;
        if (u<0 || u>=1 || x<m.cut+m.tilt*y+m.travel*t) continue;
        w.pointHits++;
        f.area+=1./32;
        f.energy+=mesh.light(u)/32;
    }
    return f;
}
} // namespace ribbon
