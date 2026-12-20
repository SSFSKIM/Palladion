#pragma once
#include "controls.h"

namespace room::temporal {
inline Rules rules(){
    Rules r{};
    for(int j=0;j<8;++j){
        auto a=timing::node(timing::Anchored,j),m=timing::node(timing::Mid,j);
        r[R15][j]={a.ticks,double(a.numerator)/a.denominator};
        r[Mid][j]={m.ticks,double(m.numerator)/m.denominator};
    }
    // Positive roots of P8 and their weights on [-1,1].
    constexpr double x[]{.9602898564975363,.7966664774136267,.5255324099163290,.1834346424956498};
    constexpr double w[]{.1012285362903763,.2223810344533745,.3137066458778873,.3626837833783620};
    for(int j=0;j<4;++j){
        int ticks=int(std::lround((1-x[j])*.5*timing::length));
        r[Gauss][j]={ticks,w[j]*.5};
        r[Gauss][7-j]={timing::length-ticks,w[j]*.5};
    }
    return r;
}

// Continuous phase, exact instantaneous aperture. The reference CDF
// convolves space and time. No BVH, material or screen samples.
inline void wallSweep(const Rules& clocks){
    using space::wall_detail::Wall;
    for(int m:{-1,1,-2,2}){
        array<double,Count> sum{};
        array<int,Count> wins{},losses{};
        space::wall_detail::Witness loss;
        int n=0;
        for(int a=0;a<=8;++a)for(int b=-8;b<=8;++b){
            if((!a&&b<=0)||std::gcd(a,b)!=1)continue;
            ++n;
            Wall w(a,b,m),still(a,b,0);
            auto shift=[&](double t){return w.t*(m>0?1-t:t);};
            std::set<double> knots;
            for(double x:{0.,w.x})for(double y:{0.,w.y}){
                knots.insert(x+y);knots.insert(x+y+w.t);
                for(auto& rule:clocks)for(auto node:rule)knots.insert(x+y+shift(node.t()));
            }
            array<double,Count> sse{};
            double last=0;
            for(double h:knots){
                if(h<=last)continue;
                // Squared piecewise cubic, exact on every subinterval
                // in real arithmetic. Peak probes are not extrema.
                constexpr double z[]{.3399810435848563,.8611363115940526};
                constexpr double g[]{.6521451548625461,.3478548451374539};
                double half=(h-last)*.5;
                for(int i=0;i<2;++i)for(double sign:{-1.,1.}){
                    double q=last+half*(1+sign*z[i]);
                    array<double,Count> error{};
                    for(int k=0;k<Count;++k){
                        double v=-w.cdf(q);
                        for(auto node:clocks[k])v+=node.weight*still.cdf(q-shift(node.t()));
                        error[k]=v;sse[k]+=v*v*g[i]*half/w.end;
                    }
                    loss.add(std::abs(error[Mid])-std::abs(error[R15]),w,q,'~',error[R15],error[Mid]);
                }
                last=h;
            }
            for(int k=0;k<Count;++k){
                sum[k]+=sse[k];wins[k]+=sse[k]<sse[R15]-1e-14;losses[k]+=sse[k]>sse[R15]+1e-14;
            }
        }
        double prior=std::abs(m)==1?6.26590127549923e-05:.000151024610621319;
        check(n==88&&std::abs(sum[R15]-prior)<1e-12,"previous wall time error changed");
        cout<<"timeWall speed="<<m*.5<<" n="<<n;
        for(int k=0;k<Count;++k)cout<<" "<<names[k]<<"="<<sum[k]<<"/"<<wins[k]<<","<<losses[k];
        loss.print("midLossProbe");cout<<'\n';
    }
}
} // namespace room::temporal
