#pragma once
// Geometric fixtures. None query the rig, shader or dense reference.
namespace tempo {
inline void controls() {
    using barlight::check;
    auto edge=[](Point a,Point b,Point c,Point d,bool tail=false,bool fine=true) {
        Work cost;
        double value=0;
        auto take=[&](int x,int y,double flux) {
            if (!x && !y) value+=flux;
        };
        ribbon(a,b,c,d,tail,fine,cost,take);
        return value;
    };
    // x = -1 + 1.25 t. Integrated area 1/40, endpoint average 1/8.
    // A straight trapezoid of the endpoint AREAS would put 5x too much here.
    Point a{-1,0},b{-1,1},c{.25,0},d{.25,1};
    check(std::abs(edge(a,b,c,d)+.1)<1e-12,"lost clipped crossing");
    check(std::abs(edge(b,a,d,c)-.1)<1e-12,"orientation");
    check(std::abs(edge(a,b,c,d,true)-.025)<1e-12,"held tail correction");
    check(std::abs(edge(c,d,c,d))<1e-12,"stationary flux");
    // Tilt x=.2+.6*t*y. A single swept diagonal creates a false .05;
    // refine only along the edge, never at new scene times.
    double coarse=edge({.2,0},{.2,1},{.2,0},{.8,1},false,false);
    double fine=edge({.2,0},{.2,1},{.2,0},{.8,1});
    check(std::abs(std::abs(coarse)-.05)<1e-12 && std::abs(fine)<.0014,"twisted ribbon");
    // Compare the full trajectory x=.25+.5*tent(15u-1) on the first
    // gap to its indistinguishable constant record. The exact answer
    // integrates a triangle of width 2/15 and height .5 over that gap.
    auto pulse=[](double u){return .25+.5*std::max(0.,1-std::abs(15*u-1));};
    double estimate=0;
    for (int j=0;j<8;++j) {
        double x=pulse(2.*j/15);
        check(x==.25,"pulse visible at R15 node");
        estimate+=barlight::weight(j)*x;
        if (j) {
            double z=pulse(2.*(j-1)/15);
            estimate+=2./15*edge({z,0},{z,1},{x,0},{x,1});
        }
    }
    double hidden=.25+(pulse(1./15)-.25)/15-estimate;
    check(std::abs(hidden-1./30)<1e-12,"hidden kink");
    std::cout<<"controls flux=-0.1 tail=0.025 twist="<<coarse<<"/"<<fine
             <<" invisible="<<hidden<<"\n";
}
} // namespace tempo
