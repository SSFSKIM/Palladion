#pragma once
#include "field.h"
// A pixel of a still screen label. Integrate actual exposed area
// after removing the ink, not the product of the two coverages.
double inkIntegral(const Shot& s,int x,int y,const Ink& ink,double a,double b) {
    double alpha=ink.area*s.opacity;
    if(alpha>=1-1e-12) return 1;
    double m=s.mass(unit,x,y,a,b);
    for(auto r:ink.pieces) m-=s.opacity*s.mass(r,x,y,a,b);
    double f=clamp(m/(1-alpha),0.,1.);
    return closeRun(s.wall*(1-f)+Shot::dark*f,alpha);
}
// Limit of equal-overlay runs for a translating screen label: split
// at pixel entry/exit events. On intervals with a stationary local
// mask, take one view; otherwise integrate after the instantaneous view.
double reference(const Shot& s,int x,int y,int frame,int n=48) {
    if(!s.move) return inkIntegral(s,x,y,s.ink(x,y,frame),frame,frame+.5);
    vector<double> times={double(frame),frame+.5};
    for(auto r:s.label) {
        if(s.bars) break; // periodic wrap, no stationary mask
        if(r.b+1.107<=y || r.t+1.107>=y+1) continue;
        for(double v:{r.l,r.r}) for(int j:{x,x+1}) {
            double t=(j-3.245-v)/s.move;
            if(t>frame && t<frame+.5) times.push_back(t);
        }
    }
    sort(times.begin(),times.end());
    double sum=0;
    for(size_t i=1;i<times.size();i++) {
        double a=times[i-1],b=times[i];
        if(b-a<1e-10) continue;
        auto ink=s.ink(x,y,.5*(a+b));
        bool stationary=true;
        for(auto r:ink.pieces) if(r.l!=0 || r.r!=1) stationary=false;
        if(stationary) sum+=2*(b-a)*inkIntegral(s,x,y,ink,a,b);
        else for(int j=0;j<n;++j) {
            double t=a+(b-a)*(j+.5)/n;
            sum+=2*(b-a)/n*inkIntegral(s,x,y,s.ink(x,y,t),t,t);
        }
    }
    return sum;
}
// Independent midpoint control over y and t, integrating the blocked x
// intervals by lengths. No projected CDF or angular samples.
void validate() {
    for(double slope:{0.,-.417,1.25}) {
        Shot s{"test",1.87,slope,1.327,8,1,0};
        double peakError=0;
        for(int j=0;j<13;++j) {
            Rect r{.012+.03*j,.111,.956,.927};
            double exact=s.mass(r,3,2,j,j+.5),m=0;
            int n=256;
            for(int a=0;a<n;++a) for(int b=0;b<n;++b) {
                double time=j+.5*(a+.5)/n,y=2+r.t+(r.b-r.t)*(b+.5)/n;
                double v=s.speed*time+s.phase-slope*y-3;
                int k=int(floor((r.l-v)/s.period));
                for(int l:{k,k+1}) m+=max(0.,min(r.r,v+l*s.period+s.width)-max(r.l,v+l*s.period));
            }
            peakError=max(peakError,abs(exact-(r.b-r.t)*m/(n*n)));
        }
        cout<<"slope="<<slope<<" midpointDelta="<<peakError<<endl;
        if(peakError>1e-5) throw runtime_error("bad swept support");
    }
}
