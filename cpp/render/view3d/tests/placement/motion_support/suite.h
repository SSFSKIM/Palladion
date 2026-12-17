#pragma once
#include "graph.h"
double coverage(double x,int pixel) {
    double l=(pixel-64.)/9,r=l+1./9;
    return 9*max(0.,min(r,x+1)-max(l,x-1));
}
double integrate(const Line& s,int pixel) {
    auto f=[&](double t){return coverage(s.value(t),pixel);};
    vector<double> times{s.start,s.end};
    if(s.a) for(double edge:{-1.,1.}) for(int p:{pixel,pixel+1}) {
        double t=((p-64.)/9-s.b-edge)/s.a;
        if(t>s.start && t<s.end) times.push_back(t);
    }
    sort(times.begin(),times.end());
    double a=0;
    for(size_t i=1;i<times.size();++i) {
        double l=times[i-1],r=times[i];
        a+=(r-l)*.5*(f(l)+f(r));
    }
    return a;
}
void measure(const char* name,const Graph& g,Frame f,bool reject=false) {
    auto r=describe(g,f);
    auto box=bound(g,f);
    cout<<name<<" f="<<f.index<<" nodes="<<g.nodes.size()<<" input="<<f.input
        <<" bounds="<<box.lo<<","<<box.hi<<" pairs="<<r.work<<" scratchB="<<r.resident*sizeof(Line);
    if(bool(r.refused)!=reject) throw runtime_error("wrong admission");
    if(reject) {
        cout<<" refused="<<r.refused<<endl;
        if(!r.spans.empty()) throw runtime_error("partial support leaked");
        return;
    }
    vector<double> v;
    double lo=INFINITY,hi=-INFINITY,pointError=0,partitionError=0;
    for(auto z:r.spans) {
        lo=min({lo,z.value(z.start),z.value(z.end)});
        hi=max({hi,z.value(z.start),z.value(z.end)});
    }
    auto sample=[&](double t) {
        double value=direct(g,f,t,v);
        if(value<box.lo || value>box.hi) throw runtime_error("interval escaped");
        auto pos=lower_bound(r.spans.begin(),r.spans.end(),t,[](Line z,double u){return z.end<u;});
        if(pos==r.spans.end() || t<pos->start) throw runtime_error("missing itinerary");
        pointError=max(pointError,abs(pos->value(t)-value));
        return value;
    };
    for(auto z:r.spans) {sample(z.start);sample(z.end);}
    array<double,32> exact{},ref{},left{},event{};
    constexpr int dense=65536;
    for(int j=0;j<dense;++j) {
        double x=sample((j+.5)/dense);
        for(int p=0;p<32;++p) ref[p]+=coverage(x,p+56)/dense;
    }
    int evaluations=0;
    for(auto z:r.spans) {
        int n=z.a?4:1;
        evaluations+=n;
        for(int p=0;p<32;++p) exact[p]+=integrate(z,p+56);
        for(int i=0;i<n;++i) {
            double t=z.start+(i+.5)*(z.end-z.start)/n;
            double x=sample(round(t*ticks)/ticks);
            for(int p=0;p<32;++p) event[p]+=coverage(x,p+56)*(z.end-z.start)/n;
        }
    }
    bool equal=true;
    for(int j=0;j<8;++j) {
        double x=sample(double(ticks*j/8)/ticks);
        equal&=x==sample(0);
        for(int p=0;p<32;++p) left[p]+=coverage(x,p+56)/8;
    }
    double old=0,scheduled=0;
    for(int p=0;p<32;++p) {
        partitionError=max(partitionError,abs(exact[p]-ref[p]));
        old=max(old,abs(left[p]-exact[p]));
        scheduled=max(scheduled,abs(event[p]-exact[p]));
    }
    cout<<" spans="<<r.spans.size()<<" range="<<lo<<","<<hi<<" equal8="<<equal
        <<" directDelta="<<pointError<<" referenceDelta="<<partitionError
        <<" alpha77="<<exact[21]<<" left77="<<left[21]<<" peak8="<<old
        <<" eventCalls="<<evaluations<<" peakEvent="<<scheduled<<endl;
    if(pointError>1e-8 || partitionError>1e-5) throw runtime_error("failed direct control");
}
Graph composed(bool shared) {
    Graph g;
    int u=g.push(Param),time=g.push(Mul,u,g.c(7680));
    int origin=g.push(RuntimeInput);
    int pulse=g.tent(time,origin,3);
    int shifted=g.tent(time,g.push(Add,origin,g.c(2.5)),5);
    int actor=g.push(Add,pulse,shifted);
    int camera=shared?actor:g.push(Min,g.c(.65),g.push(Mul,pulse,g.c(.55)));
    g.push(Sub,actor,camera);
    return g;
}
Graph fold(int count) {
    Graph g;
    int t=g.push(Param),x=g.push(Mul,t,g.c(30));
    for(int i=0;i<count;i++) {
        int twice=g.push(Add,x,x);
        x=g.push(Abs,g.push(Sub,twice,g.c(1)));
    }
    return g;
}
void suite() {
    auto g=square();
    for(int f:{0,1,2,3}) measure("square",g,{f});
    auto overlap=composed(false);
    for(double k:{76.,64.,258.5}) measure("overlap",overlap,{17,k});
    measure("cancel",composed(true),{17,76});
    measure("fold",fold(6),{0});
    measure("fold",fold(7),{0},true);
    auto curved=fold(0);
    int t=curved.nodes.size()-1;
    curved.push(Mul,t,t);
    measure("product",curved,{0},true);
    auto spin=fold(0);spin.push(Sin,t);
    measure("turn",spin,{0},true);
    auto far=fold(0);far.push(Add,t,far.c(1e16));
    measure("far",far,{0},true);
}