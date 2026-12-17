#include "../joint_moments/geometry.h"
#include "../joint_moments/repair.h"
#include <numeric>
struct Face {
    array<Pt,3> xy;
    double a,b,c;
    double z(Pt p) const {return a*p.x+b*p.y+c;}
    double side(int k,Pt p) const {return cross(xy[(k+1)%3]-xy[k],p-xy[k]);}
};
struct Tile {
    vector<Face> faces;
    vector<Edge> ink;
    double opacity=.5;
};
struct Count {
    I find=0,reject=0,visits=0,planes=0,verts=0,overlaps=0,emits=0;
    int peak=0,maxV=0;
    Cost cut,vectorWork;
};
using IDs=vector<int>;
IDs all(const Tile& t) {
    IDs a(t.faces.size());
    iota(a.begin(),a.end(),0);
    return a;
}
Face sheet(double a,double b,double z) {
    return {{{{-1,-1},{20,-1},{-1,20}}},a,b,z};
}
Tile buried(int n,bool split,double gap=0) {
    Tile t;
    for(int i=0;i<n;i++) {
        double l=(i%8)-.625,u=(i/8%8)-.625;
        t.faces.push_back({{{{l,u},{l+3,u},{l,u+3}}},.125,-.125,double(i%17)});
    }
    if(split) {
        t.faces.push_back({{{{0,0},{8-gap,0},{0,8-gap}}},.25,-.125,40});
        t.faces.push_back({{{{8,8},{gap,8},{8,gap}}},.25,-.125,40});
    } else t.faces.push_back(sheet(.25,-.125,40));
    return t;
}
#include "gate.h"
void check() {
    Count w;
    auto a=buried(64,true);
    auto ids=gate(a,w);
    cout<<"joint shield survivors="<<ids.size()<<endl;
    require(ids==IDs({64,65}),"hidden fan still present");
    auto b=buried(64,true,1./64);
    auto keep=gate(b,w);
    require(keep.size()>2,"lost slit");
}
#include "suite.h"
int main(int argc,char** argv) try {
    cout<<setprecision(9);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
