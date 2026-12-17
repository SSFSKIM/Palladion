#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
constexpr double pi=numbers::pi;
struct Strip {
    double x,width,v,lens;
    double at(double t,double u) const {return x+v*t+lens*u;}
    Strip pose(double t) const {return {x+v*t,width,0,lens};}
};
struct View {
    Strip a,b; // black opaque foreground, unit rear against black
    View pose(double t) const {return {a.pose(t),b.pose(t)};}
};
struct Bill {int64_t roots=0,pairs=0,arcs=0,slices=0,intervals=0;};
double visible(View s,int x,double t,double u) {
    double l=s.a.at(t,u),r=l+s.a.width;
    double m=s.b.at(t,u),n=m+s.b.width;
    double a=max(m,double(x)),b=min(n,double(x+1));
    return max(0.,b-a)-max(0.,min(b,r)-max(a,l));
}
#include "joint.h"

// Independent area control by midpoint time and polar substitution
// for the disk marginal: u=sin(theta), weight 2 cos^2(theta)/pi.
double dense(View s,int x,int n) {
    double sum=0;
    for(int i=0;i<n;i++) {
        double theta=pi*((i+.5)/n-.5),u=sin(theta),w=2*cos(theta)*cos(theta);
        for(int j=0;j<n;j++) {
            double t=(j+.5)/n;
            double l=s.a.x+u*s.a.lens+t*s.a.v,r=l+s.a.width;
            double m=s.b.x+u*s.b.lens+t*s.b.v,h=m+s.b.width;
            // Two uncovered regions rather than total minus intersection.
            sum+=w*(max(0.,min({h,x+1.,l})-max(m,double(x)))+
                    max(0.,min(h,x+1.)-max({r,double(x),m})));
        }
    }
    return sum/(double(n)*n);
}
void require(bool ok,const char* msg) {if(!ok) throw runtime_error(msg);}
double shift(double z,double radius=.004) {return 500*radius*(.5-1/z);}
void check() {
    View s{{0,1,0,shift(1)},{0,1,0,shift(2)}},absent=s;
    absent.b.width=0;
    Bill b;
    for(int x=-3;x<=3;x++) require(!visible(s,x,0,0) && !visible(absent,x,0,0),"not identical");
    double a=joint(s,0,b),z=joint(absent,0,b);
    cout<<"pinhole=0,0 open="<<a<<","<<z<<" analytic="<<4/(3*pi)<<endl;
    require(abs(a-4/(3*pi))<1e-11 && z==0,"hidden strip not recovered");
    View pin=s;
    pin.a.lens=shift(1,0);
    require(joint(pin,0,b)==0 && shift(2)==0 && shift(1)==-1,"aperture convention");
    require(visible(s,0,0,.5)==.5 && s.a.at(0,1)==-1,"shift sign");
    s.b.lens=shift(4./3);
    double same=joint(s,0,b);
    s.b.lens=shift(4);
    double opposite=joint(s,0,b);
    cout<<"identical marginal blurs: same="<<same<<" opposite="<<opposite<<endl;
    require(opposite-same>.1,"lost aperture correlation");
}
#include "track.h"
int main(int argc,char** argv) try {
    cout<<setprecision(10);
    if(argc==2 && string(argv[1])=="check") check();
    else if(argc==2 && string(argv[1])=="suite") suite();
    else return 2;
} catch(const exception& e) {
    cerr<<e.what()<<endl;
    return 1;
}
