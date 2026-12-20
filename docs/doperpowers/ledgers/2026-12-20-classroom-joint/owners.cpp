// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, no native path or timing.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-time/picks.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "link.h"
#include "sparse.h"
#include "rank.h"
#include "film.h"

namespace room {
namespace md=motion_detail;
// Neither vertex equality, matching winding nor shared material is
// a prerequisite for a source-plane tie. Distinct planes must not tie.
void tieControl(){
    Camera c(59.0625);
    moments::cone::Cone cone(c,{960,540});
    Triangle a{{-2,5.578491,-2},{2,5.578491,-2},{.1,5.578491,5},0};
    Triangle b{{3.938532,5.578491,2.758842},{3.938532,5.578491,2.973681},
               {-4.194854,5.578491,2.973681},1};
    auto depth=[&](Triangle t){return joint::sparse_detail::setup(cone,c.eye,t,0).z;};
    auto da=depth(a);
    auto same=[&](Triangle t){
        auto db=depth(t);
        return da.x==db.x&&da.y==db.y&&da.c==db.c;
    };
    check(same(b),"flat coordinate split by triangulation");
    std::swap(b.b,b.c);
    check(same(b),"flat coordinate split by winding");
    b.a.y-=1e-9;b.b.y-=1e-9;b.c.y-=1e-9;
    check(!same(b)&&depth(b).c>da.c,"unequal depths merged");
}
void probe(const World& w){
    md::Window win(film::addresses());
    md::Count bills;
    joint::Ranked ranked;
    std::map<std::pair<int,int>,size_t> pairs;
    size_t compared=0,different=0,unmapped=0,multiple=0;
    std::vector<md::Line> clear(win.sites.size(),{0,0,-1});
    for(int step=0;step<16;++step){
        Camera c(59+step/8+(step%8+.5)/8);
        auto result=ranked.solve(w,c,win.sites,clear);
        auto bins=win.project(w,c,bills);
        for(size_t i=0;i<bins.size();++i){
            auto cells=md::square();
            for(auto& s:bins[i])md::insert(cells,s,bills);
            std::map<int,double> delta;
            for(auto& v:cells)delta[v.face]+=md::area(v.polygon);
            for(auto& v:result[i].whole)delta[v.face]-=v.mass;
            double loss=0,pos=0,neg=0;
            size_t significant=0;
            int ref=-1,got=-1;
            for(auto [id,x]:delta){
                loss+=std::abs(x);
                if(std::abs(x)>1e-8)++significant;
                if(x>pos){ref=id;pos=x;}
                if(x<neg){got=id;neg=x;}
            }
            ++compared;
            if(loss<=1e-8)continue;
            ++different;multiple+=significant>2;
            if(ref<0||got<0){++unmapped;continue;}
            auto& count=pairs[{ref,got}];
            if(count++||pairs.size()>24)continue;
            auto p=win.sites[i];
            auto& a=w.triangles[ref];auto& b=w.triangles[got];
            V u=normalize(cross(a.b-a.a,a.c-a.a)),v=normalize(cross(b.b-b.a,b.c-b.a));
            int common=0;
            for(auto r:{a.a,a.b,a.c})for(auto g:{b.a,b.b,b.c})common+=peak(r-g)==0;
            double separation=0;
            for(auto g:{b.a,b.b,b.c})separation=std::max(separation,std::abs(dot(g-a.a,u)));
            std::cout<<"ownerDispute step="<<step<<" p="<<p.first<<","<<p.second
                     <<" ref="<<ref<<" got="<<got<<" loss="<<loss<<" common="<<common
                     <<" mesh="<<a.mesh<<","<<b.mesh<<" normals="<<dot(u,v)
                     <<" planeGap="<<separation<<" proof="<<ranked.uniform[i]<<'\n';
            auto dump=[&](V p){std::cout<<" "<<p.x<<","<<p.y<<","<<p.z;};
            if(pairs.size()<=4){
                std::cout<<"ownerGeometry";
                for(auto q:{a.a,a.b,a.c,b.a,b.b,b.c})dump(q);
                std::cout<<'\n';
            }
        }
    }
    std::cout<<"ownerAudit compared="<<compared<<" different="<<different
             <<" pairs="<<pairs.size()<<" sky="<<unmapped<<" multi="<<multiple<<std::endl;
    check(compared==259200&&!different,"whole owner mismatch");
    tieControl();
}
}
int main()try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(17);
    room::probe(room::World(std::cin));
}catch(const std::exception& e){std::cerr<<"FAIL owners: "<<e.what()<<'\n';return 1;}
