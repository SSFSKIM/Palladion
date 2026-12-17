#include "../outlines/sample.h"
#include <random>
#include "../projection/search.h"
#include "pattern.cpp"
namespace t0=palladion::render::tier0;
#include "layout.h"
#include "field.h"
#include "motion.h"
#include "classes.h"
#include "conditional.h"
#include "mesh.h"

int main(int argc,char** argv) {
    cout<<setprecision(8);
    if(argc!=2) return 2;
    try {
        string cmd=argv[1];
        if(cmd=="check") {
            witnesses();
            permutationCheck();
            validate();
            resolveCheck();
            auto p=choose();
            auto pts=locations(p);
            auto pat=t0::make_pattern(pts);
            for(int k=0;k<32;++k) {
                int i=pat.bits.at(k);
                if(pat.x[i]!=pts[k].x || pat.y[i]!=pts[k].y) throw runtime_error("not embedded");
            }
            cout<<"32 exact labels in one pattern"<<endl;
        }
        else if(cmd=="patterns") patterns();
        else if(cmd=="motion") series();
        else if(cmd=="cache") classes();
        else if(cmd=="mesh") meshTrial();
        else if(cmd=="conditional") ::conditional();
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
