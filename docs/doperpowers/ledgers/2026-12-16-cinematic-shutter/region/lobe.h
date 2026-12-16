#pragma once
#include "render.h"

// First-order response of this particular shader at (n,v) on the unit
// spheres. Preserve L·N and Fresnel's first-order variation, then approximate
// the specular factor with two dot products. Never reuse opacity, order or ID.
struct Anchor {
    V n,v,gn,gv;
    double spec=0,F=0;
    V gf;
    bool valid=false;
    void set(V normal,V view,V sun,double nl) {
        n=normal; v=view;
        double length=sqrt(dot(v+sun,v+sun));
        V h=(v+sun)/length;
        double nh=dot(n,h),nv=max(1e-4,dot(n,v));
        double one=1-dot(v,h);
        F=.04+.96*pow(one,5);
        // V·H=|V+L|/2 for unit vectors.
        gf=h*(-2.4*pow(one,4));
        constexpr double a2=.0625, b=1-a2;
        double d=1-b*nh*nh;
        double D=a2/(numbers::pi*d*d);
        double r=sqrt(b*nl*nl+a2),s=sqrt(b*nv*nv+a2);
        double den=nl*s+nv*r;
        double FD=.5*F*D;
        spec=FD*nl/den;
        double dnl=FD*nv*a2/(r*den*den);
        double dnv=nv>1e-4 ? -spec*(nl*b*nv/s+r)/den : 0.;
        double dnh=spec*4*b*nh/d;
        gn=sun*dnl+v*dnv+h*dnh;
        gv=n*dnv+(n-h*nh)*(dnh/length)+gf*(spec/F);
        valid=true;
    }
};

enum class Policy { direct, hold, tangent, fine };
struct Response {
    Policy policy;
    Anchor side[2];
    V eval(int id,V input,V v,Counts& w,bool back) {
        w.lookups++;
        static const V sun=unit({-7,-9,10});
        V n=unit(input);
        if(!primitiveSide){
            back=dot(n,v)<0;
            if(back) n=n*(-1);
        } else if(dot(n,v)<.0161){
            // The Taylor span must not straddle the clamp on N·V.
            return shade(id,n,v,w);
        }
        V c=mat[id].base, sky=c*.96+V{.04,.04,.04};
        double nl=dot(n,sun);
        if(nl<=0) {
            w.shades++;
            return sky/1.2;
        }
        Anchor& a=side[back];
        double bound=policy==Policy::fine?.003:.016;
        if(!a.valid || dot(n-a.n,n-a.n)>bound*bound || dot(v-a.v,v-a.v)>bound*bound) {
            w.shades++;w.lit++;w.builds++;
            a.set(n,v,sun,nl);
        } else w.proxies++;
        double spec=a.spec,F=a.F;
        if(policy==Policy::hold){
            nl=dot(a.n,sun);
        } else {
            spec=max(0.,spec+dot(a.gn,n-a.n)+dot(a.gv,v-a.v));
            F=clamp(F+dot(a.gf,v-a.v),0.,1.);
        }
        return (sky+(c*((1-F)*nl/numbers::pi)+V{spec,spec,spec})*1.5)/1.2;
    }
};
