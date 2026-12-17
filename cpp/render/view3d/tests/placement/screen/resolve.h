#pragma once
#include "reference.h"
#include "layout.h"

// A single white, uniform-opacity label: the full encoded PM and
// alpha are both count * opacity / 64. The four alphas are binary
// membership times opacity. All of these are exactly half-representable.
struct Pack {
    unsigned count=0,labels=0;
    unsigned bits(int j) const {return (labels>>(4*j))&15;}
};
uint64_t raster(const Ink& k,const t0::SamplePattern& s) {
    uint64_t m=0;
    if(k.pieces.empty()) return m;
    for(int i=0;i<64;++i)
        if(k.inside(s.x[i],s.y[i])) m|=uint64_t(1)<<i;
    return m;
}
unsigned extract(uint64_t m,const Layout& layout,int j) {
    unsigned bits=0;
    for(int i=0;i<4;++i) bits|=((m>>layout.bit(j,i))&1)<<i;
    return bits;
}
Pack cache(const Ink& k,const Layout& layout) {
    uint64_t m=raster(k,layout.samples[0]);
    Pack p{unsigned(popcount(m)),0};
    for(int j=0;j<8;++j) p.labels|=extract(m,layout,j)<<(4*j);
    return p;
}
struct Job {
    unsigned n,b,d; // full hit count, four label bits, four dark slat bits
};
using Jobs=array<Job,8>;
Jobs fresh(const Layout& layout,const Shot& s,int x,int y,int f,double phase=0,const Pack* stored=nullptr) {
    Jobs jobs;
    for(int j=0;j<8;++j) {
        auto& r=jobs[j];
        double t=f+.5*(j+phase)/8;
        if(stored) {
            r.n=stored->count;
            r.b=stored->bits(j);
        } else {
            auto ink=s.ink(x,y,t);
            auto m=raster(ink,layout.samples[j]);
            r.n=popcount(m);
            r.b=extract(m,layout,j);
        }
        r.d=0;
        for(int i=0;i<4;i++) {
            Point p=layout.p.at(j,i);
            if(s.blocked(x+p.x,y+p.y,t)) r.d|=1u<<i;
        }
    }
    return jobs;
}
struct Bill {
    I runs=0,views=0,mixed=0,reads=0,zero=0;
};
enum Rule {Exact,Detached,Pool,Mass,Field32};
using Field=array<uint32_t,8>;
double resolve(const Shot& s,const Jobs& jobs,Rule rule=Exact,Bill* bill=nullptr,const Field* keys=nullptr) {
    double total=0;
    for(int first=0,last;first<8;first=last) {
        auto start=jobs[first];
        last=first+1;
        while(last<8 && jobs[last].n==start.n &&
              (rule==Field32?keys->at(last)==keys->at(first):rule==Pool || rule==Mass || jobs[last].b==start.b))
            ++last;
        double a=s.opacity*start.n/64.;
        if(bill) {++bill->runs;bill->views+=a!=1;}
        double sum=0,weight=0,plain=0;
        for(int j=first;j<last;j++) {
            auto r=jobs[j];
            double d=popcount(r.d),k=4-s.opacity*popcount(r.b),m=d-s.opacity*popcount(r.d&r.b);
            plain+=d*.25;
            if(bill) {
                bill->mixed+=(d>0 && d<4);
                bill->reads+=d>0 && d<4 && r.b>0 && r.b<15;
                bill->zero+=k==0 && a<1;
            }
            if(rule==Mass) {sum+=m;weight+=k;}
            else if(rule==Detached || !k) sum+=d*.25;
            else sum+=m/k;
        }
        double dark=rule==Mass?(weight?sum/weight:plain/(last-first)):sum/(last-first);
        total+=(last-first)*closeRun(s.wall*(1-dark)+Shot::dark*dark,a)/8;
    }
    return 255*enc(total);
}
// Same physical mask, but impose the numerical run boundaries on
// an exact area integral. Isolate the cost of run fragmentation alone.
double splitView(const Shot& s,const Jobs& jobs,int x,int y,int f) {
    assert(!s.move);
    double sum=0;
    for(int j=0,k;j<8;j=k) {
        k=j+1;
        while(k<8 && jobs[k].b==jobs[j].b && jobs[k].n==jobs[j].n) ++k;
        sum+=(k-j)*inkIntegral(s,x,y,s.ink(x,y,f),f+j/16.,f+k/16.)/8;
    }
    return 255*enc(sum);
}
void resolveCheck() {
    Shot s{"aligned",0,0,.5,16,1,0};
    Jobs q{};
    for(auto& j:q) j={32,3,12};
    double a=resolve(s,q);
    for(auto& j:q) j.b=12;
    double b=resolve(s,q);
    cout<<"white-on-bright="<<a<<" white-on-dark="<<b<<endl;
    if(abs(b-255)>1e-8 || a>150) throw runtime_error("lost correlation");
    for(int j=0;j<8;++j) q[j]={32,j%2?12u:3u,j<4?15u:0u};
    if(abs(resolve(s,q)-resolve(s,q,Pool))<10) throw runtime_error("missed run split");
}
