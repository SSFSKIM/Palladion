#pragma once
// Vertical edges are lines in time and the horizontal pupil coordinate.
// Integrate time first at fixed u, then the resulting piecewise quadratic
// against the exact marginal density of a uniform disk.
struct Edge {double x,t,u;};
struct Contact {double a,b;}; // t=a+b*u
using Poly=array<long double,3>;
Poly moments(long double x) {
    long double y=sqrt(max(0.L,1-x*x)),a=asin(x);
    return {(a+x*y)/numbers::pi_v<long double>,
            -2*y*y*y/(3*numbers::pi_v<long double>),
            (a-x*(1-2*x*x)*y)/(4*numbers::pi_v<long double>)};
}
double joint(View s,int x,Bill& bill) {
    vector<Edge> edges{{double(x),0,0},{x+1.,0,0}};
    for(auto z:{s.a,s.b}) for(double p:{z.x,z.x+z.width}) edges.push_back({p,z.v,z.lens});
    vector<double> cuts{-1,1};
    vector<Contact> times{{0,0},{1,0}};
    auto add=[&](double u) {
        if(-1<u && u<1) {cuts.push_back(u);++bill.roots;}
    };
    for(size_t i=0;i<edges.size();++i) for(size_t j=0;j<i;j++) {
        ++bill.pairs;
        auto a=edges[i],b=edges[j];
        double v=a.t-b.t,w=a.u-b.u,d=b.x-a.x;
        if(!v) {
            if(w) add(d/w);
            continue;
        }
        Contact c{d/v,-w/v};
        for(auto f:times) {
            ++bill.pairs;
            if(c.b==f.b) continue;
            double u=(f.a-c.a)/(c.b-f.b);
            double t=c.a+c.b*u;
            if(t>=-1e-10 && t<=1+1e-10) add(u);
        }
        times.push_back(c);
    }
    sort(cuts.begin(),cuts.end());
    auto slice=[&](double u)->long double {
        ++bill.slices;
        vector<double> t{0,1};
        for(auto c:times) {
            double v=c.a+c.b*u;
            if(v>0 && v<1) t.push_back(v);
        }
        sort(t.begin(),t.end());
        long double a=0;
        for(size_t k=1;k<t.size();k++) if(t[k]>t[k-1]) {
            ++bill.intervals;
            a+=(t[k]-t[k-1])*visible(s,x,(t[k]+t[k-1])*.5,u);
        }
        return a;
    };
    long double out=0;
    for(size_t i=1;i<cuts.size();i++) {
        long double l=cuts[i-1],r=cuts[i],m=(l+r)/2,h=(r-l)/2;
        if(h<1e-12L) continue;
        ++bill.arcs;
        auto a=moments(l),b=moments(r);
        long double f=slice(l),g=slice(m),q=slice(r);
        long double c2=((q+f)/2-g)/(h*h),c1=(q-f)/(2*h)-2*m*c2;
        out+=(g-m*(c1+m*c2))*(b[0]-a[0])+c1*(b[1]-a[1])+c2*(b[2]-a[2]);
    }
    return double(out);
}
