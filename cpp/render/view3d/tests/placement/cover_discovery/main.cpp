#include "../cones/cones.h"
#include <map>
using Key=array<double,3>;
struct Solid {int id;V c;double r;};
struct Cold {
    I verts=0,planes=0,edges=0,peak=0;
};
#include "solid.h"
#include "test.h"

void check(const World& w) {
    Cold b;
    const auto& d=w.draws.at(4);
    auto valid=discover(d,b);
    Draw hole=d;
    hole.faces.pop_back();
    auto invalid=discover(hole,b);
    cout<<"sphere r="<<valid.r<<" missingFace r="<<invalid.r<<endl;
    if(valid.r<.29 || valid.r>=.3 || invalid.r!=0) throw runtime_error("not a guaranteed interior");
    Draw flip=d;
    swap(flip.faces[0][1],flip.faces[0][2]);
    if(discover(flip,b).r || discover(w.draws.at(8),b).r)
        throw runtime_error("orientation or opacity");
    cout<<"check passed\n";
}
int main(int argc,char** argv) try {
    World w;
    if(argc==2 && string(argv[1])=="check") check(w);
    else if(argc==2 && string(argv[1])=="suite") suite(w);
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
