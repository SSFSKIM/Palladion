// Standalone W-3d CPU discriminator; no renderer or runtime linkage.
#include "sphere_base.inc"
#include "raster.h"

namespace rim {
using curved::Pixel;
using Set=std::set<Pixel>;
struct Row {
    bool active=false;
    curved::Track track{};
    V fixed{},candidate{},clip8{},truth{};
    double four=0,area8=0,goal=0;
};
using Rows=std::map<Pixel,Row>;
} // namespace rim

#include "checks.h"
#include "population.h"
#include "score.h"
#include "gate.h"
#include "light.h"

namespace rim {
void evaluate(const World& world,array<Frame,3>& frames,int index){
    auto& frame=frames[index];
    int f=index+30;
    Set extra;
    for(int k=max(0,index-1);k<=min(2,index+1);++k)
        for(auto p:frames[k].domain)if(!frame.sampled.count(p))extra.insert(p);

    // Extra sites can establish a reference or remain unscored, never
    // retroactively modify who was selected or retry a refused candidate.
    auto audit=guard(world,f,extra,true);
    for(auto p:audit)insist(extra.count(p),"audit site outside request");
    frame.clear=frame.active;
    frame.clear.insert(audit.begin(),audit.end());
    for(auto p:frame.clear){
        auto& r=frame.rows[p];
        r.active=frame.active.count(p);
        if(r.active)r.track=frame.tracks.at(p);
    }
    shadeRows(world,f,frame.rows);
    double worst=0;
    for(const auto& [p,r]:frame.rows){
        auto m=frame.get(p);
        worst=max({worst,abs(m.lane-r.four),abs(m.area-r.area8),abs(m.goal-r.goal)});
        insist(r.active||peak(r.fixed-r.candidate)==0,"changed a fixed-only site");
    }
    insist(worst<1e-8&&frame.rows.size()==frame.clear.size(),"mesh/contour census differs");
    cout<<"check f="<<f<<" auditRequests="<<extra.size()<<" auditPass="<<audit.size()
        <<" evaluated="<<frame.rows.size()<<" maxLaneAreaDelta="<<worst<<'\n';
}

void study(const World& world,const Shape& mesh){
    array<Frame,3> frames;
    for(int i=0;i<3;++i){
        auto& frame=frames[i];
        int f=30+i;
        array<PoseCuts,8> poses;
        build(mesh,f,poses,frame);
        frame.active=guard(world,f,frame.sampled,false);
        for(auto p:frame.active)insist(frame.sampled.count(p),"accepted undiscovered site");
        checkTracks(f,frame.tracks,frame.active);
        census(mesh,f,poses,frame);
    }
    Report report;
    Jumps pooled;
    for(int i=0;i<3;++i){
        evaluate(world,frames,i);
        report.add(frames[i],i+30);
        if(!i)continue;
        Jumps local;
        local.add(frames[i-1],frames[i],i+30);
        pooled.add(frames[i-1],frames[i],i+30);
        local.print(i+30);
        if(local.all.after.high>0){
            Pixel p=local.all.after.site;
            cout<<"worstJump toFrame="<<i+30<<'\n';
            endpoint(i+29,p,frames[i-1].rows.at(p));
            endpoint(i+30,p,frames[i].rows.at(p));
        }
    }
    report.print();
    pooled.print(0);
    for(const auto* m:{&report.correction.after,&report.correction.afterSpatial})
        if(m->high>0)endpoint(m->f,m->site,frames.at(m->f-30).rows.at(m->site));
    if(report.correction.loss>0){
        auto& s=report.correction;
        cout<<"largestLoss\n";
        endpoint(s.f,s.site,frames.at(s.f-30).rows.at(s.site));
    }
}
} // namespace rim

int main()try{
    cout<<setprecision(10);
    curved::controls();
    const World world;
    const curved::Shape mesh;
    rim::study(world,mesh);
    cout<<"PASS rim controls; inspect declines, matched jumps and reference sensitivity\n";
}catch(const exception& e){
    cerr<<"FAIL rim census: "<<e.what()<<'\n';
    return 1;
}
