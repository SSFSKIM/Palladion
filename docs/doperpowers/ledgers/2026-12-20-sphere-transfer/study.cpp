// Four W-3d mesh witnesses, 320x180. Only R15 and the original M192.
#include "../2026-12-17-shot-ggx/world.h"
#include "discovery.h"
#include "controls.h"
#include "sphere_light.h"

namespace curved {
using Pixel=std::pair<int,int>;
struct Track {
    std::array<double,8> area{};
    std::array<std::array<double,2>,8> centroid{};
    int cuts=0;
    double mean=0;
};

// Fixture-specific continuous guard. At each world z, the square
// projects into the hull of its corners; they rotate together through
// pi/240. Exclude competitors along the entire ray up to the floor.
bool clear(const Camera& eye,int frame,Pixel p) {
    if (eye.width!=320 || (frame!=31 && frame!=32)) return false;
    constexpr double omega=kPi/240;
    double support=frame==32 ? .89 : .96; // torus support in Y-1.75Z
    if (eye.eye.y-7.5*omega-1.75*3.2<=support) return false;
    for (int i=0;i<4;++i) {
        V v=eye.ray(p.first+(i&1),p.second+(i>>1));
        if (v.z>=-.1) return false;
        auto at=[&](double z){return eye.eye+v*((z-3.2)/v.z);};
        V floorPoint=at(0),low=at(.04),waveLow=at(.84),waveHigh=at(1.05);
        auto pad=[](V a){return std::hypot(a.x,a.y)*(kPi/240)+1e-7;};
        if (std::hypot(floorPoint.x,floorPoint.y)>=5.99 ||
            floorPoint.y-pad(floorPoint)<=support ||
            std::max(floorPoint.x+pad(floorPoint),low.x+pad(low))>=-.021 ||
            waveHigh.y-pad(waveHigh)<=3.001 ||
            std::max(std::abs(waveLow.x)+pad(waveLow),std::abs(waveHigh.x)+pad(waveHigh))>=.20)
            return false;
    }
    return true;
}

// A witness not cut at this particular pose is either full or empty.
// Classify it from this pose's directed edges, never a previous mask.
bool inside(const std::vector<std::pair<XY,XY>>& edges,XY p) {
    int winding=0;
    for (auto [a,b]:edges) {
        if ((a.y>p.y)==(b.y>p.y)) continue;
        if (a.x+(p.y-a.y)*(b.x-a.x)/(b.y-a.y)>p.x) winding+=b.y>a.y ? 1 : -1;
    }
    insist(winding==0 || winding==1,"bad contour multiplicity");
    return winding==1;
}

void run(const World& world,const Shape& mesh,int frame,std::vector<Pixel> sites) {
    GridNormals normals;
    std::map<Pixel,Track> tracks;
    std::set<std::pair<int,int>> prev;
    int signs=0,tests=0,edgeCount=0,pieces=0,cutSites=0,left=0,joined=0,windTests=0;
    for (int j=0;j<8;++j) {
        Eye eye(frame,2.*j/15,1);
        auto ids=discover(mesh,eye,normals,signs,tests);
        std::set<std::pair<int,int>> now(ids.begin(),ids.end());
        insist(ids.size()==now.size(),"duplicate edge");
        if (j) {
            for (auto e:prev) left+=!now.count(e);
            for (auto e:now) joined+=!prev.count(e);
        }
        edgeCount+=int(ids.size());
        Cells cells;
        std::vector<std::pair<XY,XY>> edges;
        for (auto [a,b]:ids) {
            XY p=eye.project(eye.centre+mesh.vertices.at(a));
            XY q=eye.project(eye.centre+mesh.vertices.at(b));
            cells.split(p,q);
            edges.emplace_back(p,q);
        }
        pieces+=cells.pieces;
        cutSites+=int(cells.data.size());
        for (auto p:sites) {
            auto& r=tracks[p];
            double mass=0,cx=.5,cy=.5;
            auto hit=cells.data.find(p);
            if (hit==cells.data.end()) {
                windTests+=int(edges.size());
                mass=inside(edges,{p.first+.5,p.second+.5}) ? 1 : 0;
            } else {
                const auto& c=hit->second;
                mass=c.area();
                insist(mass>1e-12 && mass<1-1e-12,"ill-conditioned cut");
                cx=c.mx()/mass;cy=c.my()/mass;
                insist(cx>0 && cy>0 && cx<1 && cy<1,"invalid conditional centroid");
                ++r.cuts;
            }
            r.area[j]=mass;
            r.centroid[j]={cx,cy};
            r.mean+=(j ? 2 : 1)*mass/15;
        }
        // Independent full-face topology check, not used for classification.
        auto poly=mesh.contour(eye);
        std::map<std::array<double,4>,int> audit;
        XY p=poly.back();
        for (XY q:poly) {++audit[{p.x,p.y,q.x,q.y}];p=q;}
        for (auto [a,b]:edges) insist(--audit[{a.x,a.y,b.x,b.y}]==0,"incorrect silhouette");
        insist(poly.size()==ids.size(),"missing silhouette edge");
        if (frame==32) flip(mesh,eye,j,now);
        prev=std::move(now);
    }
    insist(edgeCount==1312 && pieces==(frame==32 ? 2196 : 2200) &&
           cutSites==(frame==32 ? 884 : 888),"91ac35e04 support changed");
    std::cout<<"frame="<<frame<<" signs="<<signs<<" facing="<<tests<<" edges="<<edgeCount
             <<" pieces="<<pieces<<" sites="<<cutSites<<" left="<<left<<" joined="<<joined
             <<" uncutEdgeTests="<<windTests<<"\n";
    Camera opening(world,320,frame);
    for (auto [x,y]:sites) {
        const auto& r=tracks.at({x,y});
        bool eligible=clear(opening,frame,{x,y});
        insist(eligible==(frame==32),"lost isolation control");
        insist(r.cuts>0,"witness not discovered");
        if (x==181) insist(std::abs(r.mean-.6455469771)<1e-8,"lower rim mass");
        if (x==190) insist(std::abs(r.mean-.3161982547)<1e-8,"wave rim mass");
        std::cout<<"site="<<x<<","<<y<<" isolated="<<eligible<<" cuts="<<r.cuts
                 <<" R15="<<r.mean<<" fractions=";
        for (auto m:r.area) std::cout<<m<<",";
        std::cout<<"\n";
        ballLight::study(world,frame,x,y,eligible,r.area,r.centroid);
    }
}
} // namespace curved

int main() try {
    std::cout<<std::setprecision(10);
    curved::controls();
    const World world;
    const curved::Shape mesh;
    curved::run(world,mesh,31,{{190,122}});
    curved::run(world,mesh,32,{{173,138},{174,138},{181,148}});
    std::cout<<"PASS curved transfer controls; inspect RGB and declines\n";
} catch (const std::exception& e) {
    std::cerr<<"FAIL sphere: "<<e.what()<<"\n";
    return 1;
}
