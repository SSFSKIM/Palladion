#include "swept.h"
namespace sweep {
const Shot shots[]={
    {"crawl",.10,.13,.065,{.23,.49},{.57,.21},-1,.44},
    {"wall",.13,.065,.052,{.37,3.61},{.58,-.28},-.33,.72},
    {"flash",.125,.105,.045,{-2,.33},{2.39,.57},-.58,1.94},
    {"reverse",.062,.084,.078,{7.85,1.81},{-.66,.08},6.4,-.43},
    {"smooth",.0002,.00015,.41,{.15,.27},{.56,.25},-.25,.4},
    {"bent",.10,.13,.065,{.23,.49},{.57,.21},-1,.44,.08},
    {"held",.104,.14,.051,{7.56,3.99},{-1.34,-.63},7.6,-1.39},
};
struct Errors {
    double sq=0,mx=0,d2=0,dm=0;
    double prev[H][W]{};
    int count=0,pairs=0;
    void add(int f,int x,int y,double v) {
        require(std::isfinite(v),"non-finite pixel");
        count++;sq+=v*v;mx=std::max(mx,std::abs(v));
        if (f) {
            double d=v-prev[y][x];
            ++pairs;d2+=d*d;dm=std::max(dm,std::abs(d));
        }
        prev[y][x]=v;
    }
    void show(const char* name) const {
        std::cout<<name<<" "<<std::sqrt(sq/count)<<" "<<mx<<" "<<std::sqrt(d2/pairs)<<" "<<dm<<std::endl;
    }
};
void check() {
    Grid g(shots[0],32);
    Plan p(g);
    require(p.accepted,"affine unit-normal grid rejected");
    int f=2,x=1,y=0;
    auto q=integrate(g,f,x,y,64,true);
    Cost c;
    auto a=p.evaluate(f,x,y,1,c,true);
    std::cout<<"witness "<<q.film().code()<<" estimate="<<a.code()<<" u8="<<baseline(g,f,x,y).code()<<std::endl;
    require(q.film().code()>5,"nontrivial witness");
    require(std::abs(a.code()-q.film().code())<.5,"moving peak");
    Grid bent(shots[5],32);
    require(!Plan(bent).accepted,"non-affine surface admitted");
    Grid smooth(shots[4],32);
    Plan cheap(smooth);
    Cost tally;
    cheap.evaluate(0,2,1,1,tally,true);
    require(tally.cold==1 && tally.faces==0,"smooth control went through edge flux");
    // A whole exposure of a static lobe must not depend on subdivision.
    Shot still=shots[0];
    still.delta={};
    still.travel=0;
    Grid flat(still,32);
    Plan fixed(flat);
    auto once=fixed.evaluate(0,0,0,1,c,false);
    auto four=fixed.evaluate(0,0,0,4,c,false);
    require(std::abs(once.energy-four.energy)<1e-9,"double exposure at temporal seam");
    // A side curtain can have three distinct vertices when the visible
    // interval opens from zero. Transport must not prefer a time arrow.
    Shot open={"open",.1,.1,.07,{.85,.4},{.1,.48},1.1,-1.0};
    Shot shut=open;
    shut.from=open.centre(.5);shut.delta=open.delta*(-1);
    shut.edge=open.wall(.5);shut.travel=-open.travel;
    Grid u(open,32),v(shut,32);
    auto forward=Plan(u).evaluate(0,0,0,1,c,false);
    auto reverse=Plan(v).evaluate(0,0,0,1,c,false);
    std::cout<<"time reversed "<<forward.energy<<" "<<reverse.energy<<std::endl;
    require(std::abs(forward.energy-reverse.energy)<1e-10,"opening curtain went missing");
    for (int d:{4,8,16,32,64}) {
        Grid m(shots[2],d);Plan plan(m);
        std::cout<<"subdivision "<<d<<" scans="<<plan.scans<<" residual="<<plan.residual
                 <<" admitted="<<plan.accepted<<std::endl;
    }
}
void run(Shot s) {
    Grid grid(s,32);
    Plan plan(grid);
    std::cout<<s.name<<" scans="<<plan.scans<<" residual="<<plan.residual<<" accepted="<<plan.accepted<<std::endl;
    Cost w[3]{};
    Errors e[5];
    double maxArea=0, boundRatio=0, coldPeak=0;
    int missing=0, admitted=0, hits=0;
    for (int f=0;f<frames;f++) for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
        // The high-frequency rejection is an identity check against
        // U8 everywhere and a separate converged witness below.
        bool diagnostic=plan.accepted || (x==1 && y==0 && f==2);
        auto q=diagnostic?integrate(grid,f,x,y,96,true,true):Truth{};
        auto r=diagnostic?integrate(grid,f,x,y,64,true):Truth{};
        double ref=q.film().code();
        auto base=baseline(grid,f,x,y);
        if (diagnostic) {
            e[0].add(f,x,y,r.film().code()-ref);
            e[1].add(f,x,y,base.code()-ref);
            if (!plan.accepted) std::cout<<"refused witness ref="<<ref<<" coarse="<<r.film().code()
                                       <<" U8="<<base.code()<<"\n";
        }
        for (int k=0;k<8;k++) for (double a:{.125,.375,.625,.875})
            hits+=x+a>=s.wall(f+k/16.);
        auto [floor,ceiling]=plan.bound(f,x,y);
        if (plan.accepted) {
            require(q.spec<=ceiling*q.area+1e-10 && q.spec+1e-10>=floor*q.area,"missed envelope");
            if (q.area>0) boundRatio=std::max(boundRatio,q.spec/(ceiling*q.area));
        }
        if (q.area>0) ++admitted;
        for (int k=0;k<3;k++) {
            Film a=plan.evaluate(f,x,y,k==2?4:1,w[k],k!=0);
            if (plan.accepted) maxArea=std::max(maxArea,std::abs(a.area-q.area));
            else require(a.area==base.area && a.energy==base.energy,"incoherent fallback");
            double err=a.code()-ref;
            if (k==1 && plan.accepted && ceiling-floor<=eps) coldPeak=std::max(coldPeak,std::abs(err));
            if (diagnostic) e[k+2].add(f,x,y,err);
        }
        if (ref>5 && base.code()<.2*ref) ++missing;
    }
    require(e[0].mx<.01,"reference convergence");
    if (!plan.accepted) {std::cout<<"whole patch fallback, exact U8 hits="<<hits<<"\n";return;}
    require(maxArea<.00001,"visibility disagreement");
    std::cout<<"positive="<<admitted<<" U8hits="<<hits<<" U8dim="<<missing<<" areaDelta="<<maxArea
             <<" peakRatio="<<boundRatio<<" coldPeak="<<coldPeak<<"\n";
    const char* labels[]={"coarse","U8","all","selected","four"};
    for (int i=0;i<5;i++) e[i].show(labels[i]);
    for (int i=0;i<3;i++) {
        auto c=w[i];
        std::cout<<labels[i+2]<<" boxes="<<c.boxes<<" cold="<<c.cold<<" hot="<<c.hot<<" blend="<<c.blend
            <<" pieces="<<c.area<<" light="<<c.light<<" faces="<<c.faces<<" edges="<<c.edges<<" atan="<<c.angle<<" invalid="<<c.invalid<<std::endl;
        require(!c.invalid,"invalid swept mass");
    }
}
}
#include "fallback.h"
int main(int argc,char** argv) {
    try {
        if (argc!=2) return 2;
        std::cout<<std::setprecision(8);
        if (std::string(argv[1])=="check") sweep::check();
        else if (std::string(argv[1])=="time") sweep::testKernel();
        else if (std::string(argv[1])=="fallback") sweep::fallback(false);
        else if (std::string(argv[1])=="collapse") sweep::fallback(true);
        else if (std::string(argv[1])=="wall") sweep::run(sweep::shots[1]);
        else if (std::string(argv[1])=="compare") for (auto s:sweep::shots) sweep::run(s);
        else return 2;
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
