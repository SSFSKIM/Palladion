#include "../outlines/sample.h"
#include <random>
#include "plane.h"
#include "search.h"
#include "scene.h"
void check() {
    for(double z:{.25,.5,.75}) {
        double a=Plane(1,0,0).cdf(z),b=Plane(1,1,0).cdf(z),c=Plane(1,1,1).cdf(z);
        cout<<"z="<<z<<" ramp="<<a<<" corner="<<b<<" simplex="<<c<<endl;
        if(abs(a-z)+abs(b-z*z/2)+abs(c-z*z*z/6)>1e-11)
            throw runtime_error("bad integrated support");
    }
    if(abs(Plane(1,-1,-1).cdf(-.5)-.5)>1e-12) throw runtime_error("signed normal");
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    cout<<setprecision(8);
    try {
        string cmd=argv[1];
        if(cmd=="check") check();
        else if(cmd=="search") search();
        else if(cmd=="scene") scene();
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
