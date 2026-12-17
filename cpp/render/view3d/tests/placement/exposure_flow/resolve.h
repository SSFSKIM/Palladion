#pragma once
double distanceOf(Ink a,Ink b) {
    return max({diff(a.o,b.o),abs(a.a-b.a),diff(a.b,b.b)});
}
struct Prefix {Light value{};double mass=0;};
// Link conductance c=min(v,w)*((1-d)/d)^2. Eliminate left to
// right with beta = c/(mass+c), never forming infinite conductance.
double link(Ink a,Ink b,double mass) {
    double d=distanceOf(a,b);
    double h=min(1-a.a,1-b.a)*(1-d)*(1-d);
    return h?h/(h+mass*d*d):0;
}
Result flow(const Film& s,double* balance=nullptr) {
    Result r;
    array<Prefix,8> p{};
    for(int i=0;i<8;i++) {
        double v=1-s[i].ink.a;
        if(!v) continue;
        double left=i?p[i-1].mass*link(s[i-1].ink,s[i].ink,p[i-1].mass):0;
        p[i].mass=v+left;
        plusEq(p[i].value,s[i].light,v/p[i].mass);
        if(left) plusEq(p[i].value,p[i-1].value,left/p[i].mass);
    }
    Light next{},residual{};
    RGB colour{};
    for(int i=7;i>=0;i--) {
        Ink h=s[i].ink;
        double b=i==7?0:link(h,s[i+1].ink,p[i].mass);
        Light x{};
        plusEq(x,p[i].value,1-b);
        plusEq(x,next,b);
        plusEq(residual,x,1-h.a);
        plusEq(residual,s[i].light,h.a-1);
        // Equal adjacent visible overlays imply beta=1. They have
        // identical solved triples, so one view and blend suffice.
        if(i==7 || !(h==s[i+1].ink))
            colour=over(h,h.a==1?RGB{}:view(x,1,r.w),r.w);
        plusEq(r.out,colour,.125);
        next=x;
    }
    if(balance) *balance=max(*balance,diff(residual,Light{}));
    return r;
}
// Same-size streaming foil. Pre-read the resident overlay records;
// mix two COMPLETE answers by the largest adjacent change squared.
// Weighted pool excludes fully hidden light. Never mix encoded bytes.
Result compact(const Film& s) {
    Result r;
    double d=0;
    for(int i=1;i<8;i++) d=max(d,distanceOf(s[i-1].ink,s[i].ink));
    if(d==0) return stock(s);
    if(d==1) return stock(s,true);
    r=stock(s,true);
    Light sum{};
    double mass=0;
    for(auto p:s) {
        double v=1-p.ink.a;
        plusEq(sum,p.light,v);
        mass+=v;
    }
    RGB b=view(sum,mass,r.w),out{};
    for(auto p:s) plusEq(out,over(p.ink,b,r.w),.125);
    for(int k=0;k<3;k++) r.out[k]=d*d*r.out[k]+(1-d*d)*out[k];
    return r;
}
