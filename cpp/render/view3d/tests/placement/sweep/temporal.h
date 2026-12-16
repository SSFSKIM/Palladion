#pragma once
namespace sweep {
struct Weights {double left,right;};
Weights integrateTime(V a,V b) {
    double A=a.norm2(),C=b.norm2(),scale=std::sqrt(A*C);
    double c=a.dot(b)/scale,s=std::sqrt(a.cross(b).norm2())/scale;
    double p,q;
    if (c>0 && s<.001) {
        p=1./3+s*s/10;
        q=1./6+s*s/15;
    } else {
        double angle=std::atan2(s,c)/s;
        p=(angle-c)/(2*s*s);
        q=(1-c*angle)/(2*s*s);
    }
    return {p/(A*scale)+q/(A*C),p/(C*scale)+q/(A*C)};
}

// Interchange space and shutter. At fixed normal n, w=(k,1) is
// affine in time and g=w-(1-alpha) n(n.w). The GGX denominator
// contributes |g|^-4. Evaluate the smooth numerator at its weighted
// mean time; diffuse still uses the midpoint of the visible interval.
double timeLight(const Grid& grid,P p,double a,double b) {
    const auto& s=grid.s;
    V n=grid.normal(p);
    auto w=[&](double t){return asVec(s.slope(s.centre(t)));};
    auto g=[&](V v){return v+n*((s.alpha()-1)*v.dot(n));};
    auto [u,v]=integrateTime(g(w(a)),g(w(b)));
    double t=std::lerp(a,b,v/(u+v));
    V axis=w(t);
    Light peak(s.slope(s.centre(t))),mid(s.slope(s.centre((a+b)/2)));
    double sum=E*.01*(1-mid.fresnel)*std::max(0.,n.dot(mid.l))/pi;
    double nl=n.dot(peak.l);
    if (nl<=0 || n.dot(axis)<=0) return sum;
    double a2=s.alpha()*s.alpha(),nv=n.z;
    double smith=.5/(nl*std::sqrt(nv*nv*(1-a2)+a2)+nv*std::sqrt(nl*nl*(1-a2)+a2));
    return sum+E*nl*smith*peak.fresnel*a2*axis.norm2()*axis.norm2()*(u+v)/pi;
}

void testKernel() {
    for (auto pair:std::array<std::array<V,2>,4>{{{{{0,0,1},{0,0,1}}},{{{0,0,1},{0,0,4}}},
                                                 {{{-.3,0,.003},{.2,.002,.003}}},{{{1,1,1},{.1,.7,.5}}}}}) {
        auto [a,b]=pair;
        auto [u,v]=integrateTime(a,b);
        double l=0,r=0;
        for (int i=0;i<2048;i++) gauss(i/2048.,(i+1)/2048.,true,[&](double t,double w){
            double q=(a*(1-t)+b*t).norm2();
            l+=w*(1-t)/(q*q); r+=w*t/(q*q);
        });
        std::cout<<"kernel "<<u/l<<" "<<v/r<<std::endl;
        require(std::abs(u/l-1)<1e-8 && std::abs(v/r-1)<1e-8,"swept lobe moment");
    }
}
}
