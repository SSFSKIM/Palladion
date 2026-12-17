#include "../cones/cones.h"
namespace plate {
constexpr int n=64;
struct Band {
    int start,width,v,z,dz;
    double alpha,ink;
    bool covers(int x,int t) const {
        return (x-t*v-start+n*4)%n<width;
    }
};
using Shot=vector<Band>;
using Row=array<double,n>;
struct Sample {
    double value;
    int v;
};
Sample direct(const Shot& s,int x,int t) {
    vector<pair<int,int>> hits;
    for(int i=0;i<int(s.size());i++) if(s[i].covers(x,t))
        hits.emplace_back(s[i].z+t*s[i].dz,i);
    sort(hits.begin(),hits.end());
    double y=0;
    for(auto [z,i]:hits) y=s[i].ink*s[i].alpha+y*(1-s[i].alpha);
    return {y,hits.empty()?0:s[hits.back().second].v};
}
struct WorkLog {I records=0,moves=0,blends=0,peak=0;};
#include "gather.h"
Shot stripes(int v) {
    Shot s{{0,n,0,100,0,.25,.5}};
    for(int i=0;i<4;i++) s.push_back({i*16,8,v,10,0,1,1});
    return s;
}
Shot reveal(double ink) {
    return {{0,16,2,100,0,1,0},{0,16,1,90,0,1,0},{0,16,0,10,0,1,ink}};
}
void demand(bool ok,const char* msg) {if(!ok) throw runtime_error(msg);}
void pairTest(const Shot& a,const Shot& b,int x,int hidden) {
    for(int j=0;j<n;j++) {
        auto p=direct(a,j,0),q=direct(b,j,0);
        demand(p.value==q.value && p.v==q.v,"not identical opening");
    }
    double gap=0,err=0;
    WorkLog w;
    auto r=gather(a,hidden,true,w);
    for(int j=0;j<8;j++) {
        gap+=(direct(a,x,j).value-direct(b,x,j).value)/8;
        for(int k=0;k<n;k++) err=max(err,abs(r[j][k]-direct(a,k,j).value));
    }
    cout<<"x="<<x<<" exposureGap="<<gap<<" peakPose="<<err<<" records="<<w.records<<endl;
    demand(gap>.5,"indistinguishable control");
    demand(!err,"lost layer motion");
}
void check() {
    pairTest(stripes(1),stripes(-1),8,0);
    pairTest(reveal(1),reveal(0),0,2);
}
void compare(string label,const Shot& s) {
    for(int mode:{-1,0,1,2,3}) {
        WorkLog w;
        auto pic=mode==-1?warp(s):gather(s,mode==3?2:mode,mode!=3,w);
        double step=0,peak=0,ss=0;
        for(int x=0;x<n;x++) {
            double delta=0;
            for(int j=0;j<8;j++) {
                double d=pic[j][x]-direct(s,x,j).value;
                step=max(step,abs(d));
                delta+=d/8;
            }
            peak=max(peak,abs(delta));
            ss+=delta*delta;
        }
        cout<<label<<" mode="<<mode<<" pose="<<step<<" exposure="<<peak
            <<" rms="<<sqrt(ss/n)<<" records="<<w.records<<" max="<<w.peak
            <<" moves="<<w.moves<<" blends="<<w.blends<<endl;
        if(label=="rigid" || mode==2) demand(!step,"rigid, full stack or order wrong");
        if(mode==3 && label=="cross") demand(step>0,"depth order control");
        if(mode==1 && label=="reveal") demand(step>0,"missing hidden depth control");
    }
}
void suite() {
    compare("rigid",{{0,32,1,40,0,.5,1},{10,40,1,20,0,1,.25},{0,n,1,0,0,1,0}});
    compare("transmit",stripes(1));
    compare("reveal",reveal(1));
    compare("cross",{{0,40,1,40,-4,.5,1},{12,40,-1,12,4,.75,0},{0,n,0,0,0,1,.25}});
}
}
#include "mesh.h"
#include "repair.h"
int main(int argc,char** argv) try {
    if(argc==2 && string(argv[1])=="check") plate::check();
    else if(argc==2 && string(argv[1])=="suite") {plate::suite();mesh();}
    else if(argc==2 && string(argv[1])=="repair") repair();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
