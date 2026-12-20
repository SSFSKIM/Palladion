#pragma once
// Independent analytic controls. Include after room.h, motion.h, clock.h and pattern.h.
#include <numeric>

namespace room::space::wall_detail {
// A translated half-plane is a threshold on a sum of up to three
// independent uniform variables. Reflect negative axes. Multiply by 30
// to keep every node of the dyadic patterns and the R15 clock exact.
struct Wall {
    int a,b,m; // normal, twice velocity (projected pixel spans per exposure)
    double x,y,t,end;
    Wall(int i,int j,int speed):a(i),b(j),m(speed),x(30*a),y(30*std::abs(b)),
        t(15*std::abs(m)*(a+std::abs(b))),end(x+y+t){}
    double point(motion_detail::P p,int j)const{
        return x*p.x+y*(b<0?1-p.y:p.y)+std::abs(m)*(a+std::abs(b))*(m>0?15-2*j:2*j);
    }
    // Simplex volume minus portions outside each side of the box.
    double cdf(double q)const{
        if(q<=0)return 0;
        if(q>=end)return 1;
        if(q>end*.5)return 1-cdf(end-q);
        double h=x?x:y,k=x?y:0;
        if(!k){k=t;if(!k)return q/h;}
        auto sq=[](double r){return r>0?r*r:0.;};
        if(!x||!y||!t)return (sq(q)-sq(q-h)-sq(q-k))/(2*h*k);
        auto cube=[](double r){return r>0?r*r*r:0.;};
        auto slice=[&](double r){return cube(r)-cube(r-x)-cube(r-y)+cube(r-x-y);};
        return (slice(q)-slice(q-t))/(6*x*y*t);
    }
};

struct Witness {
    double value=-2,phase=0,fixed=0,candidate=0;
    int a=0,b=0;
    char side='?';
    void add(double v,const Wall& w,double q,char dir,double e0,double e1){
        if(v>value)*this={v,q/w.end,e0,e1,w.a,w.b,dir};
    }
    void print(const char* key)const{
        std::cout<<" "<<key<<"="<<value<<"@"<<a<<","<<b<<","<<phase<<side
                 <<":"<<fixed<<","<<candidate;
    }
};
struct Stripe {
    double mass=-1,lo=0,hi=0;
    int a=0,b=0;
    void add(const Wall& w,double l,double r){
        double v=w.cdf(r)-w.cdf(l);
        if(v>mass)*this={v,l/w.end,r/w.end,w.a,w.b};
    }
    void print(const char* key)const{
        std::cout<<" "<<key<<"="<<mass<<"@"<<a<<","<<b<<","<<lo<<","<<hi;
    }
};
struct Row {
    double sse[2]{},peak[2]{};
    Stripe gap[2];
};
struct Pool {
    int n=0,better=0,worse=0;
    double sse[2]{};
    Witness peak[2],loss;
    Stripe gap[2];

    Row measure(const Wall& w){
        std::map<double,std::array<int,2>> events;
        for(double x:{0.,w.x})for(double y:{0.,w.y})for(double t:{0.,w.t})
            events.try_emplace(x+y+t);
        for(int j=0;j<8;++j)for(int s=0;s<4;++s){
            events[w.point(motion_detail::lanes[s],j)][0]+=j?2:1;
            events[w.point(pattern[j][s],j)][1]+=j?2:1;
        }
        Row row;
        int weight[2]{};
        double last[2]{},prev=0;
        for(const auto& [q,delta]:events){
            // Exact in real arithmetic: (step - piecewise cubic)^2
            // has degree <=6 between sample events and CDF knots.
            constexpr double z[]{.3399810435848563,.8611363115940526};
            constexpr double g[]{.6521451548625461,.3478548451374539};
            double mid=.5*(prev+q),half=.5*(q-prev);
            for(int i=0;i<2;++i)for(double dir:{-1.,1.}){
                double ref=w.cdf(mid+dir*half*z[i]);
                for(int r=0;r<2;++r){
                    double e=weight[r]/60.-ref;
                    row.sse[r]+=e*e*g[i]*half/w.end;
                }
            }
            prev=q;
            // Between events F is monotone. So is |c-F|-|f-F|
            // for fixed c,f. Never split a group of equal positions.
            for(char side:{'-','+'}){
                double e[2]{};
                for(int r=0;r<2;++r){
                    if(side=='+'){
                        weight[r]+=delta[r];
                        if(delta[r]||q==w.end){
                            row.gap[r].add(w,last[r],q);
                            last[r]=q;
                        }
                    }
                    e[r]=weight[r]/60.-w.cdf(q);
                    row.peak[r]=std::max(row.peak[r],std::abs(e[r]));
                }
                for(int r=0;r<2;++r)peak[r].add(std::abs(e[r]),w,q,side,e[0],e[1]);
                loss.add(std::abs(e[1])-std::abs(e[0]),w,q,side,e[0],e[1]);
            }
        }
        for(int r=0;r<2;++r){
            check(weight[r]==60,"wall lost R15 mass");
            sse[r]+=row.sse[r];
            if(row.gap[r].mass>gap[r].mass)gap[r]=row.gap[r];
        }
        ++n;
        better+=row.sse[1]<row.sse[0]-1e-14;
        worse+=row.sse[1]>row.sse[0]+1e-14;
        return row;
    }
    void print(int m)const{
        std::cout<<"wall speed="<<m*.5<<" orientations="<<n
                 <<" integral="<<sse[0]<<","<<sse[1]<<" betterWorse="<<better<<","<<worse;
        peak[0].print("peakFixed");peak[1].print("peakNew");loss.print("loss");
        gap[0].print("blindFixed");gap[1].print("blindNew");
        std::cout<<'\n';
    }
};

inline void controls(){
    // Four fixed x lanes are the midpoints of equal strata. Along
    // 2x+y only TWO projected levels remain: 7/8 and 17/8. Changing
    // to x+2y separates all four. The signed 90-degree rotation does not.
    Pool p;
    auto vertical=p.measure({1,0,0}),diag=p.measure({2,1,0});
    auto trans=p.measure({1,2,0}),rot=p.measure({1,-2,0});
    auto close=[](double u,double v){check(std::abs(u-v)<1e-12,"wall analytic negative");};
    close(vertical.sse[0],1./192);close(vertical.peak[0],.125);
    close(vertical.gap[0].mass,.25);
    close(diag.peak[0],79./256);close(diag.gap[0].mass,79./128);
    close(trans.peak[0],.1875);close(rot.sse[0],diag.sse[0]);
    close(Wall(1,0,2).cdf(15),.125); // sum of two U[0,30]
    close(Wall(1,1,-1).cdf(15),1./48); // sum of three U[0,30]
    for(auto d:{std::pair{1,0},std::pair{0,1},std::pair{2,1},std::pair{1,2}}){
        auto r=p.measure({d.first,d.second,0});
        std::cout<<"wall static="<<d.first<<","<<d.second
                 <<" integral="<<r.sse[0]<<","<<r.sse[1]<<" peak="<<r.peak[0]<<","<<r.peak[1]
                 <<" blind="<<r.gap[0].mass<<","<<r.gap[1].mass<<'\n';
    }
}
} // namespace room::space::wall_detail

namespace room::space {
inline void validate(){
    std::set<std::pair<double,double>> locations;
    int off16=0,conflict=0;
    for(int j=0;j<8;++j){
        auto n=timing::node(timing::Anchored,j);
        check(n.ticks*15==2*j*timing::length&&n.numerator==(j?2:1)&&n.denominator==15,
              "wall requires fixed R15");
        std::set<int> cols,rows,cells;
        for(int s=0;s<4;++s){
            auto p=pattern[j][s],q=motion_detail::lanes[s];
            check(p.x>=0&&p.x<1&&p.y>=0&&p.y<1,"wall point outside pixel");
            if(!j)check(p.x==q.x&&p.y==q.y,"wall opening order");
            locations.emplace(p.x,p.y);
            off16+=16*p.x!=int(16*p.x)||16*p.y!=int(16*p.y);
            cols.insert(int(64*p.x));rows.insert(int(64*p.y));
            cells.insert(8*int(8*p.y)+int(8*p.x));
        }
        conflict+=cols.size()!=4||rows.size()!=4||cells.size()!=4;
    }
    std::cout<<"wall distinct="<<locations.size()<<" off16="<<off16
             <<" tier0ConflictPoses="<<conflict<<'\n';
    wall_detail::controls();
    for(int m:{0,-1,1,-2,2}){
        wall_detail::Pool pool;
        for(int a=0;a<=8;++a)for(int b=-8;b<=8;++b)
            if((a||b>0)&&std::gcd(a,b)==1)pool.measure({a,b,m});
        check(pool.n==88,"wall orientations");
        pool.print(m);
    }
}
} // namespace room::space
