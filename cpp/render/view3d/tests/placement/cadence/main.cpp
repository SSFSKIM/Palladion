#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <vector>
#include "../../../../../eval/src/time.cpp"
using namespace std;
using namespace palladion::eval;
using I=int64_t;
constexpr I hz=kFlicksPerSecond;
struct Window {I start,length;};
Window shutter(int rate,int f,int divisor) {
    FrameGrid g(rate,1);
    I a=g.frame_start(f),b=g.frame_start(f+1);
    return {a,(b-a)/divisor};
}
// One-pixel strip per four pixels. At 1s an optional cut replaces the
// entire shot by a negative of the same moving artwork.
struct Path {
    double speed,phase;
    bool cut;
    double left(double t) const {return phase+speed*t;}
    double spatial(int x,double t) const {
        double l=left(t);
        int i=int(floor((x-l)/4));
        double mass=0;
        for(int k:{i,i+1}) mass+=max(0.,min(x+1.,l+4*k+1)-max(double(x),l+4*k));
        return cut && t>=1 ? 1-mass:mass;
    }
};
double grid(Path p,int x,Window w,int n) {
    double sum=0;
    for(int j=0;j<n;j++) {
        I tick=w.start+j*w.length/n;
        sum+=p.spatial(x,double(tick)/hz);
    }
    return sum/n;
}
#include "integral.h"
void demand(bool ok,const char* reason) {
    if(!ok) throw runtime_error(reason);
}
void check() {
    Path p{120,0,false};
    Window w=shutter(30,0,1);
    auto a=exact(p,0,w),b=exact(p,0,shutter(30,0,2));
    cout<<"lock full="<<a<<" half="<<b<<" opening="<<grid(p,0,w,1)<<endl;
    demand(abs(a-.25)<1e-12 && abs(b-.25)<1e-12,"bad shutter mean");
    p.cut=true;
    demand(abs(exact(p,0,shutter(30,29,1))-.25)<1e-10 &&
           abs(exact(p,0,shutter(30,30,1))-.75)<1e-10,"cut leaked");
    cout<<"check passed\n";
}
void take(Path p,int rate,int divisor,int steps) {
    RMS gap,quad,delta,truthMove,hold,heldExact,heldGrid,closure,control,refine;
    double change=0,before=0,after=0,leak=0;
    for(int x=0;x<4;x++) {
        double prev=0,err=0;
        for(int f=0;f<2*rate;f++) {
            auto w=shutter(rate,f,divisor);
            double a=exact(p,x,w),b=grid(p,x,w,steps);
            double full=exact(p,x,shutter(rate,f,1));
            double coarse=dense(p,x,w,2048),fine=dense(p,x,w,4096);
            control.add(a-fine);
            refine.add(coarse-fine);
            gap.add(a-full);
            quad.add(b-a);
            if(f && !(p.cut && f==rate)) {
                truthMove.add(a-prev);
                delta.add((b-a)-err);
            }
            if(f==rate && abs(a-prev)>abs(change)) {
                change=a-prev;
                before=err;after=b-a;
            }
            if(f==rate && p.cut) {
                Window centred{w.start-w.length/2,w.length};
                Path continuous=p;
                continuous.cut=false;
                // Counterfactual: keep the new artwork on both sides.
                double same=1-exact(continuous,x,centred);
                leak=max(leak,abs(exact(p,x,centred)-same));
            }
            prev=a;err=b-a;
            double sum=0;
            for(int i=0;i<240/rate;i++) {
                auto q=shutter(240,f*(240/rate)+i,1);
                double v=exact(p,x,q);
                sum+=v;
                hold.add(full-v);
                heldExact.add(a-v);
                heldGrid.add(b-v);
            }
            closure.add(sum*rate/240-full);
        }
    }
    cout<<"rate="<<rate<<" divisor="<<divisor<<" steps="<<steps
        <<" hold="<<hold.rms()<<" gap="<<gap.rms()<<" quad="<<quad.rms()
        <<" exactDisplay="<<heldExact.rms()<<" gridDisplay="<<heldGrid.rms()
        <<" truthMove="<<truthMove.rms()<<" deltaError="<<delta.rms()
        <<" boundary="<<change<<" error="<<before<<":"<<after
        <<" centredLeak="<<leak<<" direct="<<control.peak<<" refine="<<refine.peak<<endl;
    demand(closure.peak<1e-10 && control.peak<1e-6 && refine.peak<2e-6,"reference mismatch");
    demand(abs(heldExact.rms()*heldExact.rms()-hold.rms()*hold.rms()-gap.rms()*gap.rms())<1e-10,
           "hold and shutter not separated");
}
void compare(Path p) {
    cout<<"speed="<<p.speed<<" phase="<<p.phase<<" cut="<<p.cut<<endl;
    RMS same,pair,split,angle,odd;
    for(int f=0;f<60;f++) for(int x=0;x<4;x++) {
        auto a=shutter(30,f,1),h=shutter(30,f,2);
        auto b=shutter(60,2*f,1),c=shutter(60,2*f+1,1);
        same.add(exact(p,x,h)-exact(p,x,b));
        odd.add(exact(p,x,h)-exact(p,x,c));
        angle.add(exact(p,x,a)-exact(p,x,b));
        pair.add(exact(p,x,a)-(exact(p,x,b)+exact(p,x,c))/2);
        split.add(grid(p,x,a,8)-(grid(p,x,b,4)+grid(p,x,c,4))/2);
    }
    cout<<"sameDurationPeak="<<same.peak<<" oddRMS="<<odd.rms()
        <<" fullAngleEvenRMS="<<angle.rms()<<" exactPairPeak="<<pair.peak
        <<" gridPairPeak="<<split.peak<<endl;
    demand(!same.peak && pair.peak<1e-10 && split.peak<1e-10,"cadence identity failed");
    for(int rate:{30,60}) {
        for(int divisor:{1,2}) take(p,rate,divisor,8);
        if(rate==60) take(p,60,1,4);
    }
}
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") {
        compare({120,0,false});
        compare({137,.375,false});
        compare({137,.375,true});
    } else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
