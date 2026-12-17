#pragma once
#include "tree.h"
struct Signals {
    Measure error;
    Spectrum fft;
    I costly=0;
    void add(int f,double e,I calls) {
        error.add(f,true,e);
        fft.add(f,e);
        costly+=calls;
    }
    void report(const char* name,bool fixed=true) {
        error.report(name);
        if(fixed) fft.log(name);
        cout<<"spanViews="<<costly<<" perFrame="<<double(costly)/error.count<<endl;
    }
};
struct Modes {
    array<double,4> code;
    array<I,4> work{};
    explicit Modes(const Stream& s) {
        code[0]=active(s,work[0]);
        code[1]=active(s,work[1],true);
        code[2]=blend(s,work[2]);
        code[3]=255*enc(spanView(s,0,8,work[3]));
        if(abs(code[2]-sweepControl(s))>1e-8 || work[2]>15)
            throw runtime_error("wrong threshold integral");
    }
};
const char* names[]={"active","field","blend","one"};
// Paired sensitivity. The scene radiance is identical in the two
// renders, isolating the grouping response to the small overlay edit.
// 'pulse' holds the same dark then bright flash in every shutter.
void drift(const Layout& layout,bool standard,bool edge,bool pulse) {
    cout<<"sensitivity standard="<<standard<<" edge="<<edge<<" pulse="<<pulse<<endl;
    Shot s{"slats",2.18,-.75,2.7,12,1,0};
    Signals errors[4];
    I split=0,jumps=0;
    for(int i=0;i<32;i++) for(int f=0;f<frames;f++) {
        Stream base{},perturbed{};
        for(int j=0;j<8;++j) {
            double t=f+j/16.;
            bool change=sin(2*kPi*(7*t/60+i/32.+.011))>0;
            double l=pulse?(j<4?Shot::dark:s.wall):s.wall+
                (Shot::dark-s.wall)*s.mass(unit,i%8,i/8,t,t+1./16);
            auto make=[&](bool shift) {
                if(!edge) return State{.25+(shift?1./4096:0),.5,0x55555555u,5,l};
                double x=(standard?.375:25./64)+(shift?1:-1)/8192.;
                Ink ink;
                ink.pieces.push_back({0,0,x,1});
                uint64_t r=raster(ink,layout.samples[0]);
                double a=popcount(r)/64.;
                unsigned b=extract(r,layout,j);
                unsigned bits=standard?b*0x11111111u:cache(ink,layout).labels;
                return State{a,a,bits,b,l};
            };
            base[j]=make(false);perturbed[j]=make(change);
        }
        Modes a(base),b(perturbed);
        split+=b.work[1]>a.work[1];
        jumps+=abs(b.code[1]-a.code[1])>8;
        for(int k=0;k<4;++k) errors[k].add(f,b.code[k]-a.code[k],b.work[k]);
    }
    cout<<"newFieldCuts="<<split<<" fieldJumpsOver8="<<jumps<<endl;
    for(int k=0;k<4;++k) errors[k].report(names[k]);
}

void actual(const Layout& joint,const Shot& s) {
    cout<<"actual "<<s.name<<endl;
    Measure errors[4];
    I calls[4]={};
    for(int y=0;y<(s.bars?2:H);y++) for(int x=0;x<(s.bars?16:W);x++) for(int f=0;f<frames;++f) {
        double alpha=s.ink(x,y,f+.25).area;
        if(alpha<1e-8 || alpha>1-1e-8) {
            for(auto& e:errors) e.add(f,false,0);
            continue;
        }
        Stream v;
        auto q=fresh(joint,s,x,y,f);
        auto keys=fields(joint,s,x,y,f);
        for(int j=0;j<8;++j) {
            auto [n,b,d]=q[j];
            double a=n/64.;
            unsigned mask=b==15?15u:(~b&15u);
            double dark=double(popcount(mask&d))/popcount(mask);
            v[j]={a,a,keys[j],b,s.wall*(1-dark)+Shot::dark*dark};
        }
        Modes t(v);
        if(abs(resolve(s,q)-t.code[0])>1e-8 || abs(fieldCode(s,q,keys)-t.code[1])>1e-8)
            throw runtime_error("missed baseline");
        double ref=255*enc(reference(s,x,y,f));
        for(int k=0;k<4;++k) {
            errors[k].add(f,true,t.code[k]-ref);
            calls[k]+=t.work[k];
        }
    }
    for(int k=0;k<4;++k) {errors[k].report(names[k]);cout<<"spanViews="<<calls[k]<<endl;}
}
void trials() {
    Layout stock(original,false),joint(choose(),true);
    drift(stock,true,false,true);
    drift(stock,true,false,false);
    drift(stock,true,true,false);
    drift(joint,false,true,false);
    for(auto s:{Shot{"fast",2.18,-.75,2.7,12,1,0},bars,
                Shot{"linked",.15625,0,1.35,12,1,.15625},
                Shot{"cross",-.61,.417,1.35,12,1,.15625}})
        actual(joint,s);
}