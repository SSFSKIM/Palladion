#pragma once
#include "tree.h"
// Fixed 1/2 opacity, binary Screen membership held. Evaluate the
// response to temporal colour pairing, in display-linear units.
double raw(const Stream& s) {
    double value=0;
    for(auto r:s) value+=::apply(r,enc(closeRun(r.radiance,0)))/8;
    return value;
}
// The minimum encoded PM is present throughout the exposure. Give
// that component the full-shutter view; add the instantaneous
// display-linear difference for the remaining colour. Alpha and the
// point field must be constant. This changes the exposure semantics.
double alternative(const Stream& s,I* work=nullptr) {
    State common=s[0];
    double light=0;
    for(auto x:s) {
        if(x.a!=common.a || x.field!=common.field) throw runtime_error("changed support");
        common.pm=min(common.pm,x.pm);
        light+=x.radiance/8;
    }
    if(work) ++*work;
    double value=::apply(common,enc(closeRun(light,0)));
    for(auto x:s) if(x.pm!=common.pm) {
        if(work) ++*work;
        double b=enc(closeRun(x.radiance,0));
        value+=(::apply(x,b)-::apply(common,b))/8;
    }
    return value;
}
double code(double v){return 255*enc(v);}
void sweepColours() {
    mt19937 rng(903431);
    double violation=0,contrast=0,negative=0,largest=0,disagree=0,staticGap=0;
    I views=0,cases=0;
    for(int i=0;i<32768;++i) {
        double a=(16+(rng()%33))/64.; // 16 fixed hits plus 0..32 others
        Stream s;
        for(int j=0;j<8;++j) {
            double pm=a*(rng()%33)/32.;
            double light=ldexp(1.+(rng()%256)/256.,int(rng()%17)-12);
            s[j]={pm,a,0x55555555,5,light};
        }
        Stream t=s;
        for(int j=0;j<8;j++) t[j].pm=s[7-j].pm;
        double start=alternative(s,&views);
        ++cases;
        contrast=max(contrast,abs((start-alternative(t))-(raw(s)-raw(t))));
        double lo=0,hi=0;
        for(auto r:s) {lo+=::apply(r,0)/8;hi+=::apply(r,1)/8;}
        violation=max({violation,lo-start,start-hi});
        I calls=0;
        disagree=max(disagree,abs(code(start)-active(s,calls)));
        for(auto& r:t) r.pm=s.front().pm;
        staticGap=max(staticGap,abs(code(alternative(t))-active(t,calls)));
        int edit=int(min_element(s.begin(),s.end(),[](auto a,auto b){return a.pm<b.pm;})-s.begin());
        s[edit].pm=min(a,s[edit].pm+1./4096);
        double change=code(alternative(s))-code(start);
        negative=min(negative,change);largest=max(largest,change);
    }
    cout<<"streams="<<cases<<" views="<<views<<" rangeViolation="<<violation
        <<" staticGap="<<staticGap<<" phaseError="<<contrast<<" worstDecrease="<<negative
        <<" worstIncrease="<<largest<<" vsRuns="<<disagree<<endl;
    if(violation>1e-8 || staticGap>1e-8 || contrast>1e-8) throw runtime_error("lost invariant");
}
void colour() {
    Stream a;
    for(int i=0;i<8;++i) a[i]={i<4?0.:.5,.5,0x55555555,5,i<4?.015625:12.};
    auto b=a;
    for(auto& r:b) r.pm=.5-r.pm;
    double contrast=raw(a)-raw(b),delta=alternative(a)-alternative(b);
    cout<<"phase linear contrast="<<contrast<<" recovered="<<delta<<endl;
    if(abs(contrast-delta)>1e-10) throw runtime_error("phase washed out");
    for(int mode=0;mode<3;mode++) {
        Stream t=a;
        for(int j=0;j<8;j++) {
            if(mode==0) t[j].pm=.25+(j<4?0.:1./4096);
            else if(mode==2) t[j].pm=b[j].pm;
        }
        I calls=0,work=0;
        double single=code(spanView(t,0,8,calls)),runs=active(t,calls);
        cout<<"mode="<<mode<<" hard="<<runs<<" soft="<<blend(t,calls)
            <<" one="<<single<<" anchored="<<code(alternative(t,&work))<<" views="<<work<<endl;
    }
    // One ink colour outlier in the dark portion of a bright shutter.
    for(auto& r:a) r.pm=.5;
    double before=code(alternative(a));
    a[0].pm=0;
    I calls=0;
    cout<<"singleOutlier before="<<before<<" hard="<<active(a,calls)
        <<" one="<<code(spanView(a,0,8,calls))<<" anchored="<<code(alternative(a))<<endl;
    sweepColours();
}
