#include "geometry.h"
#include "repair.h"

void check() {
    // The projected surface is nearer only within a slit containing
    // no standard 4x location. Ink partially transmits on its left half.
    auto panel=box(.46875,0,.0625);
    for(auto q:standard_pattern().positions)
        require(q.x<.46875 || q.x>=.53125,"not an unsampled slit");
    Cost c;
    auto e=contour(box(0,0,.5));
    for(double opacity:{.5,1.}) {
        auto j=repair(panel,e,{0,0},opacity,c);
        auto truth=M{1,.484375,.5}*((1-opacity)/32)+M{1,.515625,.5}*(1./32);
        cout<<"slit opacity="<<opacity<<" visible="<<j.visible.a<<" expected="<<truth.a<<endl;
        require(norm(j.visible-truth)<1e-12,"joint area or first moment lost");
    }
}
#include "study.h"
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
