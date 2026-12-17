#include "../cones/cones.h"
#include <map>
using Key=array<double,3>;
struct Solid {int id;V c;double r;};
struct Cold {
    I verts=0,planes=0,edges=0,peak=0;
};
#include "../cover_discovery/solid.h"
V vertex(const Pose& p,V x) {return p.origin+p.rot.map(x);}
struct Proof {
    double gap; // upper bound on distance to blocker centre for pinhole
    double q;   // fraction along segment from eye
    bool drop(double inner,double radius) const {return gap+(1-q)*radius<inner-1e-8;}
};
void check() {
    // Fixed target (0,0,10), blocker (0.295,0,5), radius 0.3.
    // The pupil point -0.02 shifts the segment left by 0.01 at halfway.
    V c{.295,0,5},p{0,0,10},o{-.02,0,0};
    double u=dot(c-o,p-o)/dot2(p-o);
    double separation=length(c-o-(p-o)*u);
    Proof b{.295,.5};
    cout<<"pinhole="<<b.drop(.3,0)<<" open="<<b.drop(.3,.025)
        <<" directGap="<<separation<<endl;
    if(!b.drop(.3,0) || separation<=.3 || b.drop(.3,.025))
        throw runtime_error("lens uncovers a rejected point");
    if(!Proof{.28,.5}.drop(.3,.025)) throw runtime_error("lost interior");
}
#include "witness.h"
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
