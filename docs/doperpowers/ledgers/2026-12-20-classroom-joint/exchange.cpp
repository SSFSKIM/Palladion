// Scratch transfer discriminator. Consume only the ordered export,
// not the scene package or any visibility result.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "link.h"
#include "stock.h"

#include "film.h"

int main(int argc,char** argv)try{
    using namespace pqfilm;
    room::check(argc==2,"supply a new scratch filename");
    std::vector<Site> sites;
    for(auto [x,y]:room::film::addresses()){
        Site site{x,y,{}};
        for(auto& d:site.steps)d.kind=Kind::Uniform;
        sites.push_back(std::move(site));
    }
    auto& first=sites[1].steps[0];
    first.kind=Kind::Line;
    first.scale=.5;
    first.x=-1;first.b=.25;first.opacity=.5;
    first.raw={0,0,0,0x3900,0x3800,0x3800,0x3a00,0x3800};
    first.owner=73;
    first.cells={{.25,{{0,0},{.25,0},{.25,1},{0,1}}},
                 {.5,{{.25,0},{1,0},{1,1},{.25,1}}}};
    // The same histogram and unweighted partition, but opposite ink.
    auto bad=first;
    bad.x=1;bad.b=-.75;
    bool caught=false;
    try{room::film::Audit a;a.visit(bad);}
    catch(const std::runtime_error&){caught=true;}
    room::check(caught,"accepted reversed transmission");
    auto& hidden=sites[4].steps[15];
    hidden.kind=Kind::Zero;hidden.scale=0; // packed clear conflict
    sites[8].steps[10].kind=Kind::Uncertain;
    sites[15].steps[5].certified=true; // legacy rounded-clear
    sites.back().steps[0].raw[3]=0x3800; // never certified
    pqfilm::write(argv[1],535,sites);
    room::film::Pair pair(argv[1]);
    auto d=pair.read(0,0,0);
    room::check(pair.first==535&&pair.sites.size()==5&&pair.step(0,0,0).owner==73&&
                d.cut&&d.line.at({.5,0})<0&&d.opacity==.5&&d.screen.b[2]==.75&&
                pair.step(1,1,7).kind==Kind::Zero&&pair.step(2,1,2).kind==Kind::Uncertain&&
                pair.step(3,0,5).certified&&!pair.read(3,0,5).cut&&
                pair.read(4,0,0).screen.a==.5,"selection or replay");
    std::cout<<"PASS film exchange\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL film exchange: "<<e.what()<<'\n';
    return 1;
}
