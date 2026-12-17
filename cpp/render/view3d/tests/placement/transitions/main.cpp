#include "field.h"
#include "study.h"
#include "sampling.h"
void check(){
    // A 1/8-width emitter traverses a pixel and returns within a
    // shutter. Only x<1/2 is exposed in front of a dark occluder.
    Strip line{0,1,0,0,.125,.125,{1,1,1}};
    Plate p{{line},{{0,.5}}};
    auto a=p.mass(line,0,0,{-.125,1,.5});
    auto b=p.mass(line,0,0,{1,-.125,.5});
    double exact=.125*.5/1.125;
    cout<<"shutter mass="<<a<<","<<b<<" exact="<<exact<<endl;
    if(abs(a-exact)+abs(b-exact)>1e-10) throw runtime_error("lost return sweep");
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    string mode=argv[1];
    cout<<setprecision(8);
    try {
        if(mode=="check") check();
        else if(mode=="upstream") upstream();
        else if(mode=="track" || mode=="held") study(mode=="held");
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
