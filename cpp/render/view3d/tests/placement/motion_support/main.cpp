#include "graph.h"
#include "suite.h"
#include "budget.h"
void check() {
    auto g=square();
    for(int i:{0,2,1,3}) {
        auto a=describe(g,{i});
        double mass=0;
        for(auto l:a.spans) mass+=(l.end-l.start)*l.value((l.start+l.end)/2);
        cout<<"frame="<<i<<" intervals="<<a.spans.size()<<" mean="<<mass<<endl;
        if(abs(mass-(i?3./256:0))>1e-10) throw runtime_error("lost shutter support");
    }
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    cout<<setprecision(9);
    try {
        string cmd=argv[1];
        if(cmd=="check") check();
        else if(cmd=="suite") suite();
        else if(cmd=="budget") budget();
        else return 2;
    }catch(const exception& e){cerr<<e.what()<<endl;return 1;}
}
