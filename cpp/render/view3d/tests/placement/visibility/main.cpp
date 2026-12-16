#include "report.h"
namespace vis {
Tri full(Plane depth={0,0,.5},bool solid=false) {
    return triangle({-2,-2},{6,-2},{-2,6},depth,solid);
}
Scene island(bool blocker) {
    Tri tiny=triangle({.04,.04},{.28,.04},{.04,.28},{0,0,.75},blocker);
    return blocker?Scene{full(),tiny}:Scene{tiny};
}
Scene crossing(double x) {
    return {full(),full({-.02,0,.5+.02*x},true)};
}
Scene wedge() {
    return {full(),full({.02,.02,.496},true)};
}
void check() {
    auto verify=[](const char* name,const Scene& s,double truth) {
        Mass m=target(s);
        std::cout<<name<<" area="<<m.area<<" exact="<<truth<<std::endl;
        require(std::abs(m.area-truth)<1e-10,"wrong visible area");
        auto dense=reference(s,1024);
        require(dense.distance(m)<.001,"first moments disagree with direct rays");
    };
    verify("interior",{full()},1);
    verify("subpixel",island(false),.0288);
    verify("unseen blocker",island(true),.9712);
    verify("corner",wedge(),.02);
    verify("crossA",crossing(.1875),.8125);
    verify("crossB",crossing(.3125),.6875);
    verify("tie",{full(),full({0,0,.5},true)},0);
    verify("touch",{triangle({1,0},{2,0},{1,1})},0);
    std::cout<<"checks passed\n";
}
} // namespace vis
#include "growth.h"
int main(int argc,char** argv) {
    try {
        if (argc!=2) return 2;
        std::string task=argv[1];
        std::cout<<std::setprecision(10);
        if (task=="check") vis::check();
        else if (task=="frame") vis::frame();
        else if (task=="growth") vis::growth();
        else return 2;
    } catch (const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
