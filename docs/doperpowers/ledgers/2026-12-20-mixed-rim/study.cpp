// W-3d f31, 320x180. Selection and light first, then an independent
// ordered full-mesh reference only on certified patch sites.
#include "sphere_base.inc"
namespace mixed {
using curved::Pixel;
using Set=std::set<Pixel>;
}
#include "checks.h"
#include "gate.h"
#include "light.h"
#include "partition.h"
#include "reference.h"

namespace mixed {
struct Row {
    curved::Track track{};
    array<Samples,8> samples{};
    Samples mean{};
    oracle::Integral clip8{},goal{};
};
using Rows=map<Pixel,Row>;
inline double weight(int j){return (j?2.:1.)/15;}

void capture(const World& world,Rows& rows){
    curved::Shape mesh;
    curved::GridNormals normals;
    int signs=0,tests=0,edgeCount=0,pieces=0,sites=0,wind=0;
    Bill cost;
    for(int j=0;j<8;++j){
        Camera c(world,320,31+j/15.);
        curved::Eye eye(31,2.*j/15,1);
        auto ids=curved::discover(mesh,eye,normals,signs,tests);
        curved::Cells cells;
        vector<pair<curved::XY,curved::XY>> lines;
        for(auto [a,b]:ids){
            auto p=eye.project(eye.centre+mesh.vertices.at(a));
            auto q=eye.project(eye.centre+mesh.vertices.at(b));
            cells.split(p,q);
            lines.emplace_back(p,q);
        }
        edgeCount+=int(ids.size());pieces+=cells.pieces;sites+=int(cells.data.size());
        for(auto& [p,r]:rows){
            auto& a=r.track.area[j];
            auto& centroid=r.track.centroid[j];
            auto it=cells.data.find(p);
            if(it==cells.data.end()){
                wind+=int(lines.size());
                a=curved::inside(lines,{p.first+.5,p.second+.5})?1:0;
                centroid={.5,.5};
            }else{
                const auto& cut=it->second;
                a=cut.area();
                insist(a>1e-9&&a<1-1e-9,"degenerate prior cut");
                ++r.track.cuts;
                centroid={cut.mx()/a,cut.my()/a};
            }
            r.track.mean+=weight(j)*a;
            auto& value=r.samples[j];
            value=sample(c,p,a,centroid,cost);
            r.mean.fixed=r.mean.fixed+value.fixed*weight(j);
            r.mean.candidate=r.mean.candidate+value.candidate*weight(j);
            r.mean.four+=value.four*weight(j);
        }
    }
    insist(edgeCount==1312&&pieces==2200&&sites==888&&rows.at(focus).track.cuts==8,
           "lost prior contour");
    cout<<"capture signs="<<signs<<" tests="<<tests<<" edges="<<edgeCount
        <<" pieces="<<pieces<<" sites="<<sites<<" uncutEdgeTests="<<wind<<'\n';
    cost.print();
}

void reference(const World& world,Rows& rows){
    oracle::Cost cost;
    double area=0,moment=0,lanes=0;
    for(int n:{8,192}){
        oracle::Orders orders;
        for(int j=0;j<n;++j){
            bool sparse=n==8;
            Camera c(world,320,31+(sparse?j/15.:.5*(j+.5)/192));
            double w=sparse?weight(j):1./192;
            for(auto& [p,r]:rows){
                auto q=oracle::integrate(c,p,cost,sparse?&r.samples[j]:nullptr,lanes,
                                         p==focus?&orders:nullptr,w);
                if(!sparse){r.goal.add(q,w);continue;}
                double a=r.track.area[j];
                auto center=r.track.centroid[j];
                area=max(area,abs(a-q.area));
                moment=max({moment,abs(a*center[0]-q.mx),abs(a*center[1]-q.my)});
                r.clip8.add(q,w);
            }
        }
        for(const auto& [ids,m]:orders){
            cout<<"focusOrder clock="<<n<<" frontToBack=";
            for(int id:ids)cout<<id<<",";
            cout<<" mass="<<m<<'\n';
        }
    }
    cost.print();
    cout<<"projectionCheck maxLaneRGB="<<lanes<<" maxArea="<<area<<" maxMoment="<<moment<<'\n';
    insist(lanes<1e-7&&area<1e-8&&moment<1e-8&&cost.removed<1e-6,"ordered reference disagreement");
    const auto& w=rows.at(focus);
    checkFocus(w.mean.four,w.track.mean,w.goal.area);
    insist(abs(w.goal.area+w.goal.torus-1)<1e-8,"missing exposed torus");
}

struct Score {
    long n=0,better=0,worse=0;
    double ss[5]{},hi[5]{},sensitivity8=0,sensitivity192=0;
    void add(const Row& r){
        using ballLight::display;
        V fixed=display(r.mean.fixed),paid=display(r.mean.candidate);
        V clip=display(r.clip8.high.total()),goal=display(r.goal.high.total());
        V errors[]{fixed-goal,paid-goal,fixed-clip,paid-clip,clip-goal};
        for(int i=0;i<5;++i){
            insist(isfinite(dot2(errors[i])),"invalid film");
            ss[i]+=dot2(errors[i]);hi[i]=max(hi[i],peak(errors[i]));
        }
        sensitivity8=max(sensitivity8,peak(clip-display(r.clip8.low.total())));
        sensitivity192=max(sensitivity192,peak(goal-display(r.goal.low.total())));
        ++n;
        double loss=peak(paid-goal)-peak(fixed-goal);
        better+=loss< -1e-6;worse+=loss>1e-6;
    }
    void print(const char* label)const{
        const char* names[]{"fixed","region","fixedSpace","regionSpace","timing"};
        cout<<label<<" n="<<n;
        if(n)for(int i=0;i<5;++i)cout<<" "<<names[i]<<"="<<sqrt(ss[i]/(3*n))<<"/"<<hi[i];
        cout<<" better="<<better<<" worse="<<worse<<" sensitivity8="<<sensitivity8
            <<" sensitivity192="<<sensitivity192<<'\n';
    }
};

void study(const World& world){
    Set patch;
    for(int x=189;x<=191;++x)for(int y=121;y<=123;++y)patch.emplace(x,y);
    Rows rows;
    for(auto p:certify(world,patch)){
        insist(patch.count(p),"unexpected admission");
        rows.try_emplace(p);
    }
    capture(world,rows);
    reference(world,rows);
    Score all,cuts,uncut;
    for(const auto& [p,r]:rows){
        all.add(r);(r.track.cuts?cuts:uncut).add(r);
        auto clip=r.clip8.high.total(),goal=r.goal.high.total();
        using ballLight::display;
        cout<<"pixel="<<p.first<<","<<p.second<<" cuts="<<r.track.cuts
            <<" fractions="<<r.mean.four<<","<<r.track.mean<<","<<r.goal.area
            <<" torus8="<<r.clip8.torus<<" torus192="<<r.goal.torus
            <<" fixed="<<peak(display(r.mean.fixed)-display(goal))
            <<" paid="<<peak(display(r.mean.candidate)-display(goal))
            <<" fixedSpace="<<peak(display(r.mean.fixed)-display(clip))
            <<" paidSpace="<<peak(display(r.mean.candidate)-display(clip))
            <<" timing="<<peak(display(clip)-display(goal))<<'\n';
        if(p==focus){
            for(const auto* a:{&r.clip8,&r.goal}){
                cout<<(a==&r.clip8?"clip8Scene":"M192Scene");
                ballLight::rgb("wave",a->high.wave);
                ballLight::rgb("throughBall",a->high.ball);
                ballLight::rgb("throughBackground",a->high.suffix);
                cout<<" lowHighFilm="<<peak(display(a->high.total())-display(a->low.total()))<<'\n';
            }
            ballLight::report("M192",goal,goal);
            ballLight::report("mixedFixed",r.mean.fixed,goal);
            ballLight::report("mixedRegion",r.mean.candidate,goal);
            ballLight::report("mixedClip8",clip,goal);
        }
    }
    all.print("patch");cuts.print("cutUnion");uncut.print("noCut");
}
} // namespace mixed

int main()try{
    cout<<setprecision(10);
    curved::controls();
    mixed::controls(mixed::oracle::fixtures);
    const World world;
    mixed::study(world);
    cout<<"PASS mixed controls; inspect signed errors and patch losses\n";
}catch(const exception& e){
    cerr<<"FAIL mixed: "<<e.what()<<'\n';
    return 1;
}
