#pragma once
namespace room::temporal {
namespace md=room::motion_detail;
using std::array;
using std::vector;
using std::cout;
enum Clock { R15,Mid,Gauss,Count };
inline constexpr const char* names[]{"R15","Mid8","GL8"};
struct Node {int ticks;double weight;double t()const{return double(ticks)/timing::length;}};
using Rule=array<Node,8>;
using Rules=array<Rule,Count>;

// E288125d0 paid R15area; Mid8 clipped-only controls e89882c5e and 8b610dcdb.
inline void verify(int f,long calls,long n,const md::Errors& r,const md::Errors& mid){
    struct Pin {int f;long calls,n;double sse,peak,midSSE,midPeak;};
    constexpr Pin prior[]{
        {58,18471,28,13.0528260234606,1.16834669089755,9.7270623296919,.939562105725912},
        {59,20354,276,114.537461824299,2.08577670471944,90.9516856353587,2.39322622496225},
        {65,28447,771,22.2843911330905,1.06799990560168,9.07811731698902,.716958713317098},
        {77,32003,817,20.9057947630522,1.09226871945947,14.0218892315129,.846098890018823},
        {89,35261,960,18.4663422405846,1.16308619966708,7.52824470565553,.621608189348677}
    };
    for(auto p:prior)if(p.f==f){
        check(p.calls==calls&&p.n==n&&std::abs(p.sse-r.effect.sse)<1e-5&&
              std::abs(p.peak-r.effect.hi)<1e-5&&std::abs(p.midSSE-mid.effect.sse)<1e-5&&
              std::abs(p.midPeak-mid.effect.hi)<1e-5,"prior colour clock drift");
        return;
    }
    throw std::invalid_argument("unrecognized time pair");
}
inline void controls(const Rules& clocks){
    for(int k=0;k<Count;++k){
        double sum=0,last=0,step=0,integral=0,gap=0,p7=0,p8=0;
        array<double,16> powers{};
        // Unit step at uniformly varying phase: integrate (F(t)-t)^2
        // on each plateau and check both sides of every atom.
        auto plateau=[&](double u){
            auto cube=[](double x){return x*x*x;};
            integral+=(cube(u-sum)-cube(last-sum))/3;
            step=std::max({step,std::abs(sum-u),std::abs(sum-last)});
            gap=std::max(gap,u-last);last=u;
        };
        for(int j=0;j<8;++j){
            Node sample=clocks[k][j];
            double t=sample.t(),w=sample.weight;
            check(w>0&&t>=0&&t<1&&(!j||t>last),"clock domain");
            plateau(t);
            sum+=w;
            double m=w;
            for(auto& power:powers){power+=m;m*=t;}
            p7+=w*(1+std::cos(15*lighting::pi*t))*.5;
            p8+=w*(1+std::cos(16*lighting::pi*t))*.5;
        }
        plateau(1);
        double maxPoly=0;
        for(int d=0;d<=15;++d)maxPoly=std::max(maxPoly,std::abs(powers[d]-1./(d+1)));
        check(std::abs(sum-1)<1e-14,"clock normalization");
        if(k==Gauss)check(maxPoly<5e-8,"tick-rounded polynomial control");
        if(k==Mid)check(std::abs(step-1./16)<1e-14&&std::abs(integral-1./768)<1e-14&&
                        std::abs(p8)<1e-14&&std::abs(p7-.5)<1e-14,"midpoint alias control");
        if(k==R15)check(std::abs(step-1./15)<1e-14&&std::abs(p7-1)<1e-14&&
                        std::abs(p8-.5)<1e-14,"anchored alias control");
        cout<<"timeControl "<<names[k]<<" stepPeak="<<step<<" stepSSE="<<integral
            <<" blindGap="<<gap<<" linear="<<powers[1]<<" maxPowerError="<<maxPoly
            <<" cosine7.5="<<p7<<" cosine8="<<p8<<'\n';
    }
}
} // namespace room::temporal
