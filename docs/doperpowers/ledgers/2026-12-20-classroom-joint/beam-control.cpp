// Direct boundary transport controls, without a reference cell partition.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "link.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "film.h"

#include "interface.h"
#include "beam.h"
#include "integral.h"

int main(int argc,char** argv)try{
    using namespace room;
    using namespace pqbeam;
    check(argc==2,"pass new beam scratch path");
    std::vector<Site> sites;
    for(auto [x,y]:film::addresses()){
        auto& s=sites.emplace_back(Site{x,y,{}});
        for(int j=0;j<16;++j){
            auto& v=s.steps[j];
            v.owner=j==8?999:73;
            if(j==4){
                v.type=Type::Zero;
                v.raw[3]=0x3c00;
            }
        }
        // Equal stock histograms but different portions of an independent
        // white region: diagonal radial boundary omitted in both streams.
        for(int j:{0,1,3,8,15}){
            auto& v=s.steps[j];
            v.raw={0,0,0,0x3800,0,0x3c00,0,0x3c00};
            v.type=Type::Boundary;
            v.edges=j==1 ? std::vector<Edge>{{{1,1},{0,1},1}}
                         : std::vector<Edge>{{{1,0},{1,1},1}};
        }
    }
    // A negative coefficient cuts a hole in a full aperture.
    auto& hole=sites[0].steps[7];
    hole.type=Type::Boundary;
    hole.edges={{{1,0},{1,1},1},{{1,1},{0,1},1},{{1,0},{1,1},-.25}};
    const size_t n=sites.size();
    save(argv[1],200,sites);
    sites.clear();
    beam::Pair d(argv[1]);
    check(d.sites.size()==n&&d.first==200&&d.step(0,1,0).owner==999&&
          d.step(n-1,1,7).owner==73,"cold owner addressing");
    boundary::Integrator op;
    boundary::Pieces halves{{1,{{0,0},{1,0},{1,1}}},{-1,{{0,0},{1,1},{0,1}}}};
    auto white=[&](size_t i,int f,int j){
        auto m=op.solve(d.edges(i,f,j),halves);
        return m.weighted[1].mass/m.z;
    };
    check(d.read(0,0,0).screen==d.read(0,0,1).screen&&white(0,0,0)==1&&
          white(0,0,1)==0&&white(0,0,3)==1&&white(n-1,1,7)==1&&
          std::abs(white(0,0,7)-3./7)<1e-12,"signed or radial evidence lost");
    auto bytes=std::filesystem::file_size(argv[1]);
    size_t literal=16+4+n*(8+16*(16+4+1+4)+5*40)+3*40;
    std::cout<<"beamControl sites="<<n<<" bytes="<<bytes<<" literal="<<literal<<std::endl;
    check(bytes<literal,"no savings against literal transport");
    std::cout<<"PASS beam exchange\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL beam exchange: "<<e.what()<<'\n';
    return 1;
}
