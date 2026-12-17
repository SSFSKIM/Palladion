#include "model.h"
#include "resolve.h"

Film seam(double delta,double high) {
    Film s;
    for(int j=0;j<8;j++) {
        auto h=uniformInk(.5625,0);
        h.o[0]=.03125+(j<4?0:delta);
        s[j]={h,scene(j<4?0:high)};
    }
    return s;
}
void check() {
    auto a=seam(0,12),b=seam(0x1p-15,12);
    double joined=code(stock(a).out[1]),split=code(stock(b).out[1]);
    double old=code(flow(a).out[1]),edited=code(flow(b).out[1]);
    cout<<"green joined="<<joined<<" split="<<split<<" before="<<old<<" after="<<edited<<endl;
    require(joined-split>20,"weak seam");
    require(abs(old-joined)<1e-10 && abs(edited-old)<.001,"red edit split green");
    for(auto& p:a) p.ink={};
    require(diff(flow(a).out,stock(a).out)<1e-12 && stock(a,true).out[0]==.5,"no overlay changed");
    for(int j=0;j<8;j++) {
        a[j].ink=uniformInk(.5,1);
        a[j].ink.b=j<4?array<double,4>{0,1,0,1}:array<double,4>{1,0,1,0};
    }
    require(diff(flow(a).out,stock(a).out)<1e-12,"disjoint supports pooled");
}
#include "suite.h"
#include "local.h"
#include "retained.h"
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else if(argc==2 && string(argv[1])=="local") {localCheck();compareLocal();}
    else if(argc==2 && string(argv[1])=="storage") retained::check();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
