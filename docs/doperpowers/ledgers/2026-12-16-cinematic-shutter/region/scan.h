#pragma once
#include "render.h"

// Independent spatial reference. No projection matrices or polygon clipping:
// derive *ray* acceptance constraints and reciprocal depths from Möller-Trumbore.
// The unnormalised ray (unit forward component) is affine in pixel offsets.
struct RayLine {
    double x,y,b;
    double at(double u,double v) const {return x*u+y*v+b;}
    RayLine operator-(RayLine r) const {return {x-r.x,y-r.y,b-r.b};}
    double low() const {return b+min(x,0.)+min(y,0.);}
    double high() const {return b+max(x,0.)+max(y,0.);}
};
void distinct(vector<double>& v) {
    sort(v.begin(),v.end());
    size_t n=1;
    for(size_t i=1;i<v.size();i++)
        if(v[i]-v[n-1]>1e-11) v[n++]=v[i];
    v.resize(n);
}
// Tensor Gauss on each open trapezoid in the line arrangement.
template<class F> void integrateRuns(vector<double>& splits,int order,F eval) {
    distinct(splits);
    for(size_t i=1;i<splits.size();i++){
        double a=splits[i-1],b=splits[i];
        double m=.5*(a+b),h=.5*(b-a);
        if(order==2) {
            eval(m-h/sqrt(3.),h);
            eval(m+h/sqrt(3.),h);
        } else {
            eval(m-sqrt(.6)*h,5*h/9);
            eval(m,8*h/9);
            eval(m+sqrt(.6)*h,5*h/9);
        }
    }
}
Film scanPixel(const Frame& frame,int x,int y,int order,Counts& w) {
    const auto& cam=frame.cam;
    V start=cam.back*(-1)+cam.right*((x-960.)/2700)+cam.up*((540.-y)/2700);
    vector<RayLine> lines,depths;
    vector<const Flat*> candidates;
    for(auto& f:frame.faces){
        if(f.depth==0 || !f.box.overlaps(x,y,1)) continue;
        auto line=[&](V g){
            return RayLine{dot(g,cam.right)/(2700*f.depth),-dot(g,cam.up)/(2700*f.depth),
                           dot(g,start)/f.depth};
        };
        // inv = det/depth, u and v are barycentric weights times inv.
        auto inv=line(cross(f.edge2,f.edge1));
        auto u=line(cross(f.edge2,f.origin)),v=line(f.q);
        auto r=inv-u-v;
        if(min({r.high(),u.high(),v.high()})<=0) continue;
        auto add=[&](RayLine l){if(l.low()<0 && l.high()>0) lines.push_back(l);};
        for(auto e:{r,u,v}) add(e);
        for(auto z:depths) add(inv-z);
        depths.push_back(inv);
        candidates.push_back(&f);
    }
    if(candidates.empty()) return {};
    // Break y at every change of order of x-intercepts, including the
    // vertical pixel boundaries. No classifier is taken from the estimator.
    vector<double> ys{0,1};
    for(size_t i=0;i<lines.size();i++){
        auto p=lines[i];
        if(p.y!=0) for(double x0:{0.,1.}){
            double y0=-(p.x*x0+p.b)/p.y;
            if(y0>0 && y0<1) ys.push_back(y0);
        }
        for(size_t j=0;j<i;j++){
            auto q=lines[j];
            double det=p.x*q.y-p.y*q.x;
            if(det==0) continue;
            double u=(p.y*q.b-p.b*q.y)/det;
            double v=(p.b*q.x-p.x*q.b)/det;
            if(u>0 && u<1 && v>0 && v<1) ys.push_back(v);
        }
    }
    Film sum;
    double total=0;
    Stack hits;
    integrateRuns(ys,order,[&](double v,double dy){
        vector<double> xs{0,1};
        for(auto edge:lines) if(edge.x!=0){
            double u=-(edge.b+edge.y*v)/edge.x;
            if(u>0 && u<1) xs.push_back(u);
        }
        integrateRuns(xs,order,[&](double u,double dx){
            V view=cam.view(x+u,y+v);
            hits.clear();
            for(auto f:candidates) {
                w.tests++;
                V b=f->weights(view*(-1));
                if(b.x>0 && b.y>=0 && b.z>=0 && b.y+b.z<=1)
                    hits.push_back({b.x,f->f.id,shade(f->f.id,f->normal(b),view,w)});
            }
            sum.add(resolve(hits,w).film,dx*dy);
            total+=dx*dy;
        });
    });
    if(abs(total-1)>1e-8) throw runtime_error("scan integral lost area");
    return sum;
}
Image scan(const Crop& c,int f,int steps,int order,Counts& w) {
    Image result{};
    // Integrate on the authored timeline, splitting only known topology.
    vector<double> t{double(f)};
    if(c.washer && f<drop && f+1>drop) t.push_back(drop);
    t.push_back(f+1.);
    for(size_t s=1;s<t.size();s++) for(int j=0;j<steps;j++){
        double dt=(t[s]-t[s-1])/steps;
        Frame frame(c,t[s-1]+dt*(j+.5),w);
        for(int i=0;i<side*side;i++){
            auto begin=w.total();
            result[i].film.add(scanPixel(frame,c.x+i%side,c.y+i/side,order,w),dt);
            w.charge(i,begin);
        }
    }
    return result;
}
