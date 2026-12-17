#pragma once
// Signed area from the origin to (u,v) inside the unit disk.
double primitive(double u,double v) {
    double x=min(1.,abs(u)),y=min(1.,abs(v));
    if(x*x+y*y<=1) return copysign(x*y,u*v);
    double b=sqrt(max(0.,1-y*y));
    return copysign(.5*(y*b+x*sqrt(max(0.,1-x*x))+asin(x)-asin(b)),u*v);
}
Areas area(const Ring& g,int x,int y) {
    auto ellipse=[&](double l,double r,double inset) {
        double a=g.rx-inset,b=g.ry-inset;
        auto f=[&](double u,double v){return primitive((u-g.x)/a,(v-g.y)/b);};
        return a*b*(f(r,y+1)-f(l,y+1)-f(r,y)+f(l,y));
    };
    auto ink=[&](double l,double r) {
        return ellipse(l,r,0)-ellipse(l,r,g.w);
    };
    double m=clamp(ink(x,x+1),0.,1.);
    if(m<1e-11) return {0,.5};
    if(m>1-1e-11) return {1,0};
    double start=g.phase+floor(x-g.phase),f=.5;
    for(double u:{start,start+1}) {
        double l=max(double(x),u),r=min(x+1.,u+.5);
        if(r>l) f-=ink(l,r);
    }
    require(f>=-1e-9 && f<=1-m+1e-9,"bad clear area");
    return {m,clamp(f,0.,1-m)};
}
// Independent horizontal slices, integrating CLEAR spans directly.
// At most two bright bands overlap a pixel. A periodic cumulative
// length measures them without the ellipse primitive or subtracting ink.
Areas dense(const Ring& g,int x,int y,int n) {
    double total=0,bright=0;
    auto integral=[&](double u){
        double a=u-g.phase;
        return .5*floor(a)+min(.5,a-floor(a));
    };
    auto emit=[&](double lo,double hi){
        double l=max(lo,double(x)),r=min(hi,x+1.);
        if(l<r) {total+=r-l;bright+=integral(r)-integral(l);}
    };
    for(int i=0;i<n;i++) {
        double v=y+(i+.5)/n-g.y;
        auto w=[&](double t) {
            double s=v/(g.ry-t);
            return (g.rx-t)*sqrt(max(0.,1-s*s));
        };
        double a=w(0),b=w(g.w);
        emit(x,g.x-a);
        emit(g.x-b,g.x+b);
        emit(g.x+a,x+1.);
    }
    return {1-total/n,bright/n};
}
double exposedBright(Areas a) {return a.ink<1?a.brightClear/(1-a.ink):.5;}
