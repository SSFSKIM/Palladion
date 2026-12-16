#include "reference.h"
#include "query.h"
namespace ribbon {
struct Test { const char* name; Surface s; Motion m; };
const Test tests[]={
    {"foil",{}, {.50,.08,0,.205,-1.7,0,.257}},
    {"shift",{.065,-.3,.1},{.50,.08,0,.205,-1.7,0,.257}},
    {"shear",{.053,-.27,.23},{1.32,-1.5,.77,.25,-.31,-.25,.219}},
    {"flick",{.06,-.22,.18},{.23,-3.1,-.56,.49,-2.6,.23,.457}},
    {"plate",{.35,-.12,.18},{7,-1.3,.16,.077,-1.2,.25,.145}},
    {"return",{.071,-.24,.29,.12,3},{4.5,10,.3,-.19,5.1,-.44,-.045}},
    {"smooth",{.5,.02,.021},{6.2,1.7,-.2,.05,-1.3,0,.083}},
    {"comb",{.055,-.03,.03,.21,9},{4,1.1,.15,.1,1.8,.29,.125}},
    {"razor",{.055,-.03,.03,.21,9},{6,.22,0,.011,.5,0,.087}}
};

void check() {
    for (auto test:tests) {
        Mesh mesh(test.s);
        Atlas a(mesh,2048);
        require(a.knots.size()<=2049,"storage limit");
        if (test.s.rough==.5) require(a.knots.size()==2,"smooth control overrefined");
        for (int i=0;i<=32768;i++) {
            double u=i/32768., v=mesh.light(u);
            if (std::abs(a.value(u)-v)>a.relative*v+a.absolute+1e-10*(1+v))
                throw std::runtime_error(std::string("missed variation: ")+test.name);
        }
        std::cout<<"bounded "<<test.name<<" segments="<<a.knots.size()-1<<" tries="<<a.cost.attempts<<"\n";
    }
    Mesh flat({.18,.1,.1});
    Mesh shifted(tests[1].s);
    Atlas retry(shifted,128);
    require(retry.cost.attempts==2 && !retry.knots.empty(),"expected admitted relaxed surface");
    Atlas a(flat,128);
    Work work;
    auto x=expose(a,{1,0,0,1,-1,0,0},0,work);
    require(std::abs(x.area-.5)<1e-12 && std::abs(x.energy-.5*flat.light(0))<1e-12,"translation triangle");
    for (int k=0;k<2;++k) {
        Mesh mesh(tests[k].s);
        Atlas sharp(mesh,2048);
        Motion m{.5,0,0,0,-1,0,0};
        auto y=expose(sharp,m,0,work);
        m.cut=.25;
        auto z=expose(sharp,m,0,work);
        Film f{.5*(y.area+z.area),.5*(y.energy+z.energy)};
        std::cout<<"static foil "<<k<<" code="<<f.code()<<std::endl;
        require(std::abs(f.code()-(k?52.62582:24.19084))<.25,"missed physical foil");
    }
    std::cout<<"checks passed\n";
}
}
#include "motion.h"
#include "measure.h"
int main(int argc,char** argv) {
    try {
        if (argc!=2) return 2;
        std::cout<<std::setprecision(8);
        if (std::string(argv[1])=="check") ribbon::check();
        else if (std::string(argv[1])=="motion") ribbon::motion();
        else if (std::string(argv[1])=="pack") ribbon::packing();
        else return 2;
    } catch (const std::exception& e) { std::cerr<<e.what()<<std::endl;return 1; }
}
