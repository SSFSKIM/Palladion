#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace std;

// Numerical subset of frozen expr.fbs. Not a schema reader.
enum Op {Const,Time,RuntimeInput,Param,Add,Sub,Mul,Abs,Min,Max,Sin};
struct Node { Op op; int a,b; double value; };
struct Graph {
    vector<Node> nodes;
    int push(Op op,int a=0,int b=0,double v=0) {
        for(size_t i=0;i<nodes.size();++i) {
            auto n=nodes[i];
            if(op==n.op && a==n.a && b==n.b && bit_cast<uint64_t>(v)==bit_cast<uint64_t>(n.value))
                return int(i);
        }
        nodes.push_back({op,a,b,v});return int(nodes.size())-1;
    }
    int c(double v) {return push(Const,0,0,v);}
    int tent(int x,int centre,double radius) {
        int distance=push(Abs,push(Sub,x,centre));
        int ramp=push(Sub,c(1),push(Mul,distance,c(1/radius)));
        return push(Max,c(0),ramp);
    }
};
constexpr int64_t hz=705600000, ticks=hz/30;
struct Frame {
    int index;
    double input=0;
    double time(double u,bool local=false)const {
        return (ticks*(local?0:index)+u*ticks)/hz;
    }
};
double direct(const Graph& g,Frame f,double u,vector<double>& v) {
    v.resize(g.nodes.size());
    for(size_t i=0;i<v.size();++i) {
        auto [op,a,b,k]=g.nodes[i];
        switch(op) {
            case Time:v[i]=f.time(u);break;
            case Param:v[i]=f.time(u,true);break;
            case RuntimeInput:v[i]=f.input;break;
            case Const:v[i]=k;break;
            case Add:v[i]=v[a]+v[b];break;
            case Sub:v[i]=v[a]-v[b];break;
            case Mul:v[i]=v[a]*v[b];break;
            case Max:v[i]=max(v[a],v[b]);break;
            case Min:v[i]=min(v[a],v[b]);break;
            case Abs:v[i]=abs(v[a]);break;
            case Sin:v[i]=sin(v[a]);break;
        }
    }
    return v.back();
}
Graph square() {
    Graph g;
    int t=g.push(Time),u=g.push(Mul,t,g.c(30.*256));
    int x=g.tent(u,g.c(256+72),3);
    x=g.push(Add,x,g.tent(u,g.c(512+76),3));
    g.push(Add,x,g.tent(u,g.c(768+64),3));
    return g;
}
struct Line {double start,end,a,b;double value(double t)const{return a*t+b;}};
using Spans=vector<Line>;
struct Result {
    Spans spans;
    int work=0,resident=0;
    const char* refused=nullptr;
};
struct Range {double lo,hi;};
// Independent natural interval extension over evaluated leaves.
// Even a time-dependent graph can be flat after clamping. A wide
// interval means unknown, never proof of a crossing.
Range bound(const Graph& g,Frame f) {
    vector<Range> values(g.nodes.size());
    for(size_t i=0;i<g.nodes.size();++i) {
        auto [op,a,b,k]=g.nodes[i];
        auto x=values[a],y=values[b];
        Range& p=values[i];
        switch(op) {
            case Time:case Param:p={f.time(0,op==Param),f.time(1,op==Param)};break;
            case Const:p={k,k};break;
            case RuntimeInput:p={f.input,f.input};break;
            case Add:p={x.lo+y.lo,x.hi+y.hi};break;
            case Sub:p={x.lo-y.hi,x.hi-y.lo};break;
            case Min:p={min(x.lo,y.lo),min(x.hi,y.hi)};break;
            case Max:p={max(x.lo,y.lo),max(x.hi,y.hi)};break;
            case Mul:{
                auto [l,h]=minmax({x.lo*y.lo,x.lo*y.hi,x.hi*y.lo,x.hi*y.hi});
                p={l,h};break;
            }
            case Abs:p={max({0.,x.lo,-x.hi}),max(-x.lo,x.hi)};break;
            case Sin:p={-1,1};break;
        }
        if(!isfinite(p.lo) || !isfinite(p.hi)) return {-INFINITY,INFINITY};
    }
    return values.back();
}
// Ideal affine itineraries, deliberately bounded. This is a quality
// probe, not a bitwise equality predicate for expression evaluation.
Result describe(const Graph& g,Frame f) {
    Result r;
    vector<Spans> v(g.nodes.size());
    auto refuse=[&](const char* why){r.refused=why;return r;};
    for(size_t i=0;i<v.size();++i) {
        auto [op,a,b,k]=g.nodes[i];
        auto& dst=v[i];
        if(op==Sin) return refuse("unsupported");
        if(op==Time || op==Param) dst.push_back({0,1,1./30,f.time(0,op==Param)});
        else if(op==Const || op==RuntimeInput) dst.push_back({0,1,0,op==Const?k:f.input});
        else {
            size_t j=0,m=0;
            auto& x=v[a];auto& y=v[op==Abs?a:b];
            while(j<x.size() && m<y.size()) {
                ++r.work;
                auto l=x[j],h=y[m];
                double u=max(l.start,h.start),w=min(l.end,h.end);
                if(op==Abs) {h.a=-l.a;h.b=-l.b;}
                if(op==Mul && l.a && h.a) return refuse("nonaffine");
                auto emit=[&](double lo,double hi) {
                    if(hi<=lo) return;
                    Line z{lo,hi,0,0};
                    if(op==Add || op==Sub) {
                        int sign=op==Add?1:-1;
                        z.a=l.a+sign*h.a;z.b=l.b+sign*h.b;
                    } else if(op==Mul) {
                        z.a=l.a*h.b+l.b*h.a;z.b=l.b*h.b;
                    } else {
                        double mid=(lo+hi)*.5;
                        auto side=(l.value(mid)<h.value(mid))==(op==Min)?l:h;
                        z.a=side.a;z.b=side.b;
                    }
                    if(!dst.empty() && dst.back().a==z.a && dst.back().b==z.b) dst.back().end=hi;
                    else dst.push_back(z);
                };
                double root=u;
                if((op==Abs || op==Min || op==Max) && l.a!=h.a) root=(h.b-l.b)/(l.a-h.a);
                if(root>u && root<w) {emit(u,root);emit(root,w);}
                else emit(u,w);
                if(dst.size()>64 || r.resident+dst.size()>1024) return refuse("capacity");
                if(l.end<=h.end) ++j;
                if(h.end<=l.end) ++m;
            }
        }
        r.resident+=int(dst.size());
        if(r.resident>1024) return refuse("capacity");
        for(auto z:dst) if(!isfinite(z.a) || !isfinite(z.b) || max(abs(z.a),abs(z.b))>1e9)
            return refuse("magnitude");
    }
    r.spans=std::move(v.back());
    return r;
}
