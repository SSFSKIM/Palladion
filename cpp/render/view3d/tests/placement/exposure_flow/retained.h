#pragma once
#include <bit>
#include <cstdint>
#include <cstring>

namespace retained {
using H=uint16_t;
using Quad=array<H,4>;
struct Raw {Quad pm,b;};
double half(H h) {
    int e=h>>10;
    return ldexp((h&1023)+(e?1024:0),max(1,e)-25);
}
Ink decode(Raw a) {
    Ink h{};
    h.a=half(a.pm[3]);
    for(int j=0;j<3;j++) h.o[j]=half(a.pm[j]);
    for(int j=0;j<4;j++) h.b[j]=half(a.b[j]);
    return h;
}
struct Cut {
    H a,b;
    double p() const {
        double u=min(1.,16*abs(half(a)-half(b)));
        return u*u*(3-2*u);
    }
};
Cut cut(Raw x,Raw y) {
    Cut out{};
    for(int k=0;k<4;k++) for(auto c:{Cut{x.pm[k],y.pm[k]},Cut{x.b[k],y.b[k]}})
        if(c.p()>out.p()) out=c;
    return out;
}
struct Data {array<float,7> sum{};Cut boundary{};};
struct Header {array<float,3> output{};uint32_t masks=0;};
static_assert(sizeof(Data)==32 && sizeof(Raw)==16 && sizeof(Header)==16);
struct Live {
    Header h;
    array<Raw,8> ink{};
    array<Data,8> block{};
    int first() const {return countr_zero(h.masks&255u);}
    int top() const {return int(bit_width(h.masks&255u))-1;}
    // At the dispatch boundary, there is no lookahead. Only this
    // pose's OWS and Y5 plus prior state may be read.
    void flush(int end,double right,bool last) {
        double lo=0;
        while(h.masks) {
            int l=top();
            auto& a=block[l];
            double left=l==first()?1:a.boundary.p(),hi=min(left,right);
            if(hi>lo) {
                double mass=0;
                for(int k=l;k<end;k++) mass+=1-half(ink[k].pm[3]);
                Light z;
                copy(a.sum.begin(),a.sum.end(),z.begin());
                Work tmp;
                auto b=view(z,mass,tmp);
                RGB part{};
                for(int k=l;k<end;k++) plusEq(part,over(decode(ink[k]),b,tmp),(hi-lo)/8);
                for(int k=0;k<3;k++) h.output[k]+=float(part[k]);
            }
            if(l==first() || right<left) break;
            lo=left;
            h.masks&=~(1u<<l);
            auto& prev=block[top()];
            for(int k=0;k<7;k++) prev.sum[k]+=a.sum[k];
        }
        if(right==1 || last) h.masks=0;
    }
    void step(int k,Raw x,Light z) {
        Cut c=k?cut(ink[k-1],x):Cut{0,0x3c00};
        if(k && c.p()) flush(k,c.p(),false);
        if(c.p()) {
            h.masks|=257u<<k;
            block[k]={};
            block[k].boundary=c;
        }
        ink[k]=x;
        double v=1-half(x.pm[3]);
        auto& a=block[top()];
        for(int j=0;j<7;j++) a.sum[j]+=float(v*z[j]);
        if(k==7) flush(8,1,true);
    }
};
using Bytes=vector<unsigned char>;
template<typename A> void append(Bytes& b,const A& v) {
    size_t n=b.size();
    b.resize(n+sizeof(A));
    memcpy(b.data()+n,&v,sizeof(A));
}
template<typename A> A read(const Bytes& b,size_t& at) {
    require(at+sizeof(A)<=b.size(),"truncated state");
    A v;
    memcpy(&v,b.data()+at,sizeof(A));
    at+=sizeof(A);
    return v;
}
Bytes encode(const Live& s,int end) {
    Bytes b;
    append(b,s.h);
    // Past point alphas have already selected q and the boundary
    // strength. Only the latest four are needed for the next edge.
    append(b,s.ink[end-1].b);
    for(int i=s.first();i<end;i++) {
        if(s.h.masks&(256u<<i)) append(b,s.ink[i].pm);
        if(s.h.masks&(1u<<i)) append(b,s.block[i]);
    }
    b.resize((b.size()+15)/16*16);
    return b;
}
Live reopen(const Bytes& b,int end) {
    size_t at=0;
    Live s;
    s.h=read<Header>(b,at);
    s.ink[end-1].b=read<Quad>(b,at);
    for(int i=s.first();i<end;i++) {
        s.ink[i].pm=(s.h.masks&(256u<<i))?read<Quad>(b,at):s.ink[i-1].pm;
        if(s.h.masks&(1u<<i)) s.block[i]=read<Data>(b,at);
    }
    require((at+15)/16*16==b.size(),"spill");
    return s;
}
void check() {
    mt19937 rng(1337);
    size_t peak=0;
    double gap=0;
    long long traffic=0;
    for(int trial=0;trial<4096;trial++) {
        Live full,restored;
        Film s;
        Raw x{{0x3000,0x2800,0,0x3800},{0,0x3c00,0,0x3c00}};
        for(int i=0;i<8;i++) {
            if(trial==0 && i) x.pm[0]+=H((8-i)*16);
            else if(trial>1 && i && rng()%5) {
                if(rng()%8==0) x.b[rng()%4]^=0x3c00;
                else if(rng()%2) x.b[rng()%4]=H(0x3700+rng()%200);
                else if(rng()%3==0) x.pm[3]=H(0x3800+rng()%128);
                else x.pm[rng()%3]=H(0x3000+rng()%384);
            }
            auto a=scene(ldexp(1.,int(rng()%22)-12),(rng()%33)/32.,.5);
            s[i]={decode(x),a};
            full.step(i,x,a);
            restored.step(i,x,a);
            if(i<7) {
                auto b=encode(restored,i+1);
                peak=max(peak,b.size());
                traffic+=2*b.size();
                if(trial<=1 && i==6) cout<<"trial="<<trial<<" live="<<b.size()<<endl;
                require(b.size()<=304 && (trial!=1 || b.size()==64),"excess retention");
                restored=reopen(b,i+1);
            }
            require(!memcmp(&full.h,&restored.h,sizeof(Header)),"changed stored answer");
        }
        auto a=sweep(s);
        for(int k=0;k<3;k++) gap=max(gap,abs(code(a[k])-code(full.h.output[k])));
    }
    cout<<"streams=4096 peak="<<peak<<" avgRW="<<traffic/4096.<<" floatGap="<<gap<<endl;
    require(peak==304 && gap<.005,"retention control");
}
}
