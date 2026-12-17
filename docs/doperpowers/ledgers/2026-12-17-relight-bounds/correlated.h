#pragma once
// Keep signed dependence on the three independent scene rounding errors.
// Nonlinear remainder is a scalar radius, not re-correlated downstream.
struct Form {
    double c;
    V coefficients;
    double tail;
    double radius()const{return abs(coefficients.x)+abs(coefficients.y)+abs(coefficients.z)+tail;}
    Form through(double value,double slope,double rest)const{
        return {value,coefficients*slope,abs(slope)*tail+rest+1e-12};
    }
};
using Basis=array<Form,3>;
Basis mapBasis(const Matrix& m,const Basis& b){
    auto row=[&](V r)->Form{
        return {dot(r,{b[0].c,b[1].c,b[2].c}),
                b[0].coefficients*r.x+b[1].coefficients*r.y+b[2].coefficients*r.z,
                abs(r.x)*b[0].tail+abs(r.y)*b[1].tail+abs(r.z)*b[2].tail+1e-12};
    };
    return {row(m.a),row(m.b),row(m.c)};
}
struct Joint {
    const Display& film;
    long slopes=0;
    // Bound the derivative over all possible LUT segments. Use only
    // log2(c); integrate 1/x <= 1/(c-r) to locate surrounding knots.
    bool contrast(Form& f) {
        double c=f.c,r=f.radius(),lo=c-r,hi=c+r;
        if(lo<=1e-10)return false;
        constexpr double scale=4095/16.499999,k=scale/numbers::ln2;
        double u=(log2(c)+12.47393)*scale;
        double reach=k*r/lo+1e-8;
        if(reach>6)return false;
        auto& lut=film.view.lut;
        double v=clamp(u,0.,4095.);
        int i=min(int(v),4094);
        double y=lut[i]+(lut[i+1]-lut[i])*(v-i);
        if(u+reach<0||u-reach>4095){f=f.through(y,0,0);return true;}
        double dl=1e30,dh=-1e30;
        if(u-reach<=0||u+reach>=4095)dl=dh=0;
        for(int j=max(0,int(floor(u-reach)));j<=min(4094,int(floor(u+reach)));j++){
            double a=(lut[j+1]-lut[j])*k;
            dl=min({dl,a/lo,a/hi});dh=max({dh,a/lo,a/hi});++slopes;
        }
        f=f.through(y,(dl+dh)*.5,r*(dh-dl)*.5);
        return true;
    }
    bool enclose(Range box,Frozen env,Range& out) {
        V c=(box.lo+box.hi)*(.5/env.w),r=(box.hi-box.lo)*(.5/env.w);
        Basis x={Form{c.x,{r.x,0,0},1e-12},Form{c.y,{0,r.y,0},1e-12},Form{c.z,{0,0,r.z},1e-12}};
        x=mapBasis(film.view.inset,mapBasis(film.view.to2020,x));
        for(auto& f:x)if(!contrast(f))return false;
        x=mapBasis(film.outset,x);
        for(auto& f:x){
            double h=f.radius(),z=max(0.,f.c);
            if(z+h>2)return false;
            // max(0,x)^2.2 is C2, |f''| <= 2.64*2^.2 < 3.04 here.
            double y=pow(z,2.2);
            f=f.through(y,z>0?2.2*y/z:0,1.52*h*h);
        }
        x=mapBasis(film.back,x);
        auto edge=[&](int i,double sign){return clamp(x[i].c+sign*x[i].radius(),0.,1.);};
        auto at=[&](double sign){
            V v{edge(0,sign),edge(1,sign),edge(2,sign)};
            return encode(env.o+v*env.w)+scalar(sign*1e-7);
        };
        out={at(-1),at(1)};
        return true;
    }
};
// Work slots, not elapsed time. A group is 32 consecutive row pixels.
// Compact is a stable prefix compaction without depth sorting.
struct Warp {
    long slots=0,groups=0;
    int pending=0,largest=0;
    void flush(){
        if(pending){slots+=32*largest;groups+=largest>0;pending=largest=0;}
    }
    void push(int refs){
        largest=max(largest,refs);
        if(++pending==32)flush();
    }
};
struct Work {
    Warp full,masked,compact;
    long accepted=0,gaveUp=0,walks=0,factors=0;
    double width=0;
    void add(int refs,int hits,bool skip){
        full.push(refs);
        masked.push(skip?0:refs);
        if(skip){++accepted;walks+=refs;factors+=hits;}
        else if(refs)compact.push(refs);
    }
    void print(){
        full.flush();masked.flush();compact.flush();
        cout<<" joint "<<accepted<<" gaveUp "<<gaveUp<<" refs "<<walks<<" factors "<<factors
            <<" fullSlots "<<full.slots<<" masked "<<masked.slots<<" compact "<<compact.slots
            <<" activeGroups "<<full.groups<<"/"<<masked.groups<<"/"<<compact.groups;
    }
};
