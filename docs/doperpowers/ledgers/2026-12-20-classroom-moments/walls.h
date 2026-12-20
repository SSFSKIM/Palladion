#pragma once
// After geometry.h and the unchanged classroom-space/{pattern,validation}.h.
// Uniform over the same phases and primitive directions as defb31d83.
namespace room::moments {
inline void wallControls(){
    using space::wall_detail::Wall;
    using space::wall_detail::Witness;
    Geometry audit;
    double worst=0;
    for(int m:{0,-1,1,-2,2}){
        int n=0,better=0,worse=0;
        double fixedSum=0,mixedSum=0,timeSum=0;
        Witness loss,peak;
        for(int a=0;a<=8;++a)for(int b=-8;b<=8;++b){
            if((!a&&b<=0)||std::gcd(a,b)!=1)continue;
            ++n;
            Wall w(a,b,m),still(a,b,0);
            auto shift=[&](int j){return w.point({0.,b<0?1.:0.},j);};
            // Break at all sample events, continuous-exposure knots
            // and the four projected pixel corners at EACH discrete pose.
            std::set<double> knots;
            for(double x:{0.,w.x})for(double y:{0.,w.y}){
                knots.insert(x+y);knots.insert(x+y+w.t);
                for(int j=0;j<8;++j)knots.insert(x+y+shift(j));
            }
            for(int j=0;j<8;++j)for(auto p:motion_detail::lanes)knots.insert(w.point(p,j));
            double fixed=0,mixed=0,time=0,prev=0;
            for(double q:knots){
                if(q<=prev)continue;
                double half=(q-prev)*.5;
                constexpr double z[]{.3399810435848563,.8611363115940526};
                constexpr double g[]{.6521451548625461,.3478548451374539};
                for(int i=0;i<2;++i)for(double dir:{-1.,1.}){
                    double h=prev+half*(1+dir*z[i]);
                    double base=0,estimate=0,area=0;
                    for(int j=0;j<8;++j){
                        double c=h-shift(j),mass=still.cdf(c);
                        int count=0;
                        for(auto p:motion_detail::lanes)count+=w.point(p,j)<=h;
                        double weight=(j?2.:1.)/15;
                        base+=weight*count*.25;
                        area+=weight*mass;
                        if(!j){estimate+=weight*count*.25;continue;}
                        cone::Face f;
                        cone::Form cover{-w.x,b<0?w.y:-w.y,c-(b<0?w.y:0.)};
                        cone::Sum polygon;
                        if(cone::aperture(f,cover,audit))polygon.add(f.start);
                        worst=std::max(worst,std::abs(polygon.area-mass));
                        estimate+=weight*polygon.area;
                    }
                    double ref=w.cdf(h);
                    base-=ref;estimate-=ref;area-=ref;
                    double weight=half*g[i]/w.end;
                    fixed+=weight*base*base;
                    mixed+=weight*estimate*estimate;
                    time+=weight*area*area;
                    // Witnesses on quadrature nodes, not supremum claims.
                    loss.add(std::abs(estimate)-std::abs(base),w,h,'~',base,estimate);
                    peak.add(std::abs(estimate),w,h,'~',base,estimate);
                }
                prev=q;
            }
            if(!m)check(std::abs(mixed-fixed/225)<1e-13,"static opening residual");
            better+=mixed<fixed-1e-14;worse+=mixed>fixed+1e-14;
            fixedSum+=fixed;mixedSum+=mixed;timeSum+=time;
        }
        double prior=!m?.74783028133614:std::abs(m)==1?.0222435523406755:.0181431668663298;
        check(n==88&&std::abs(fixedSum-prior)<1e-11&&worst<1e-11,"moment wall replay");
        std::cout<<"momentWall speed="<<m*.5<<" orientations="<<n
                 <<" integral="<<fixedSum<<","<<mixedSum<<","<<timeSum
                 <<" betterWorse="<<better<<","<<worse<<" maxClipGap="<<worst;
        peak.print("peakProbe");loss.print("lossProbe");
        std::cout<<'\n';
    }
}
} // namespace room::moments
