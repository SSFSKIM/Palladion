#include "cones.h"
#include "trace.h"
#include "confirm.h"
#include "incidence.h"
#include "reuse.h"
#include "queue.h"
#include "audit.h"

void check(const Index& index) {
    I checked=0;
    for(int frame:{17,51}) {
        int w=320;
        double rough=.10;
        auto plan=index.collect(w,frame,rough);
        for(double phase:{0.,.159,.5,.914,1.}) {
            Camera cam(index.world,w,frame+.5*phase);
            for(auto& pose:cam.poses) {
                auto& d=*pose.d;
                for(int i=0;i<int(d.faces.size());++i) {
                    Face face(pose,d.faces[i],i);
                    if(!face.front && d.m.opacity==1) continue;
                    auto probe=[&](V p,V nt) {
                        double z=dot(p,cam.forward);
                        if(z<.1 || z>100) return;
                        int x=int(floor(.5*w+cam.focal*dot(p,cam.right)/z));
                        int y=int(floor(.5*cam.height-cam.focal*dot(p,cam.up)/z));
                        if(x<0 || y<0 || x>=w || y>=cam.height) return;
                        V n=normalize(nt)*(face.front?1:-1);
                        if(!core(n,normalize(p)*(-1),rough)) return;
                        if(!(plan.map[y*w+x] & (1u<<d.id))) {
                            cerr<<"lost core frame="<<frame<<" phase="<<phase<<" draw="<<d.id<<" xy="<<x<<","<<y<<endl;
                            throw runtime_error("angular or projection miss");
                        }
                        ++checked;
                    };
                    probe(face.a,face.n0);
                    probe((face.a+face.b+face.c)/3,face.n0+face.n1+face.n2);
                }
            }
        }
    }
    cout<<"verified core witnesses="<<checked<<endl;
    assert(checked>10);
    Budget cost;
    auto peakPixel=directed(index.world,134,61,17,.1,1u<<7,16,.5,false,cost);
    cout<<"f17 pilot "<<peak(peakPixel.shine)<<" vs dense 0.76982473"<<endl;
    if(abs(peak(peakPixel.shine)-.76982473)>.1) throw runtime_error("missed torus glint");
}
void compare(const Index& index) {
    Index compact(index.world,64);
    if(compact.storage>=index.storage/10) throw runtime_error("no compact directory");
    for(int f:{17,51}) for(double r:{.10,.065}) {
        Plan a=index.collect(320,f,r), b=compact.collect(320,f,r);
        I more=0;
        for(size_t i=0;i<a.map.size();i++) {
            if(a.map[i]&~b.map[i]) throw runtime_error("discarded full-tree candidate");
            more+=a.map[i]!=b.map[i];
        }
        cout<<"compact f="<<f<<" r="<<r<<" extra="<<more<<" ";
        b.report("tree");
    }
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    cout<<setprecision(8);
    World world;
    string cmd=argv[1];
    Index index(world,(cmd=="incidence" || cmd=="reuse" || cmd=="queue" || cmd=="audit")?64:6);
    try {
        if(cmd=="check") check(index);
        else if(cmd=="compact") compare(index);
        else if(cmd=="confirm") confirm(index);
        else if(cmd=="audit") {
            for(int f:{17,51,31,83}) audit(index,f,f==17?.1:f==51?.065:.08);
        }
        else if(cmd=="queue") {
            for(int n:{4,8}) for(int f:{17,51,31,83}) compareQueue(index,f,f==17?.1:f==51?.065:.08,n);
        }
        else if(cmd=="reuse") {
            reuse(index,true);
            reuse(index,false);
        }
        else if(cmd=="incidence") {
            for(int f:{17,51,31,83}) incidence(index,f,f==17?.1:f==51?.065:.08);
        }
        else if(cmd=="score") {
            score(index,17,.10);
            score(index,51,.065);
        }
        else if(cmd=="count") {
            for (int w:{320,1920}) for(double rough:{0.,.10,.065}) for(int f:{17,51}) {
                cout<<"frame="<<f<<" rough="<<rough<<" ";
                index.collect(w,f,rough).report("all");
            }
        }
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
