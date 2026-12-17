#pragma once
// x,y,t all in [0,1]; t over a half-frame shutter.
struct Plane {
    double x,y,t;
    int n=0;
    double start=0,volume=1,width=0;
    array<double,8> knot{};
    Plane(double a,double b,double c):x(a),y(b),t(c){
        for(double r:{x,y,t}) if(abs(r)>1e-12) {
            start+=min(r,0.);
            width+=abs(r);
            for(int i=0;i<(1<<n);++i) knot[i+(1<<n)]=knot[i]+abs(r);
            volume*=abs(r)*(++n);
        }
        assert(n);
    }
    // Reflect negative axes. Subtract translated simplices by
    // inclusion-exclusion, using the nearer end for conditioning.
    double cdf(double s) const {
        s-=start;
        if(s<=0) return 0;
        if(s>=width) return 1;
        bool flip=s>width*.5;
        if(flip) s=width-s;
        double sum=0;
        for(unsigned i=0;i<(1u<<n);++i) {
            double v=max(0.,s-knot[i]);
            double m=n==1?v:n==2?v*v:v*v*v;
            sum+=popcount(i)%2?-m:m;
        }
        return flip?1-sum/volume:sum/volume;
    }
};
