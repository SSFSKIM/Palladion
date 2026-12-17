#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>
#include "pattern.cpp"
using namespace std;
using I=int64_t;
constexpr double pi=numbers::pi;
using palladion::render::tier0::standard_pattern;
void require(bool ok,const char* msg) {if(!ok) throw runtime_error(msg);}
struct Ring {
    double x,y,rx,ry,w,phase;
    bool hit(double u,double v) const {
        auto inside=[&](double t) {
            double a=(u-x)/(rx-t),b=(v-y)/(ry-t);
            return a*a+b*b<1;
        };
        return inside(0) && !inside(w);
    }
    bool lit(double u) const {
        double t=u-phase;
        return t-floor(t)<.5;
    }
};
struct Areas {double ink,brightClear;};
struct Step {
    int n,b; // S1 hit count and ordered point bits
    double estimate;
    bool fallback() const {return b==15 && n<64;}
};
Step sample4(const Ring& g,int x,int y) {
    auto& p=standard_pattern();
    uint64_t mask=0;
    for(int i=0;i<64;i++) if(g.hit(x+p.x[i],y+p.y[i])) mask|=uint64_t(1)<<i;
    int b=0,l=0;
    for(int j=0;j<4;j++) {
        int k=p.bits[j];
        if(mask>>k & 1) b|=1<<j;
        if(g.lit(x+p.x[k])) l|=1<<j;
    }
    require(popcount(unsigned(l))==2,"underlay average not exact");
    int m=4-popcount(unsigned(b));
    return {popcount(mask),b,m?double(popcount(unsigned(l&~b)))/m:.5};
}
#include "area.h"

double enc(double x) {return x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055;}
double dec(double x) {return x<=.04045?x/12.92:pow((x+.055)/1.055,2.4);}
double closeRun(double a,double fraction) {
    double l=(1-fraction)/64+3*fraction;
    double t=clamp(l*(1+l/16)/(1+l),0.,1.);
    return dec(a+(1-a)*enc(t));
}
void check() {
    Ring g{.5,.5,.75,.75,.5,.25};
    for(int j=0;j<2;j++) {
        auto m=sample4(g,0,0);
        auto r=area(g,0,0);
        double lit=r.brightClear/(1-r.ink);
        cout<<"counter n="<<m.n<<" b="<<m.b<<" q="<<m.estimate<<" a="<<r.ink
            <<" trueBright="<<lit<<" sampledCode="<<255*enc(closeRun(m.n/64.,m.estimate))
            <<" referenceCode="<<255*enc(closeRun(r.ink,lit))<<endl;
        require(m.fallback() && m.estimate==.5,"no four-point hole");
        require(abs(r.ink-(1-pi/16))<1e-11 && abs(lit-(1-j))<1e-11,"missed exposed counter");
        g.phase+=.5;
    }
}
#include "track.h"
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") {run(true);run(false);}
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
