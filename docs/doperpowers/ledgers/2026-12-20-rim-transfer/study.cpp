// Deterministic pair slices of the existing W-3d rim census. No
// discovery from reference time nodes, no parallel worker pool.
#include "rim_base.inc"
namespace mixed {using curved::Pixel;}
#include "../2026-12-20-mixed-rim/checks.h"
#include "../2026-12-20-mixed-rim/light.h"
#include "fast_partition.h"
#include "../2026-12-20-mixed-rim/reference.h"

namespace transfer {
using curved::Pixel;
using P=curved::XY;
using Ring=vector<P>;
using Set=set<Pixel>;
struct Moment {double a=0,x=0,y=0;};
}
#include "gate.h"
#include "light.h"
#include "moments.h"
#include "ordered.h"
#include "rows.h"
#include "scores.h"

namespace transfer {
struct Frame {
    rim::Frame base;
    array<rim::PoseCuts,8> poses;
    Rows rows;
};
struct Job {
    const World& world;
    curved::Shape mesh;
    array<Frame,2> frames;
    Set sites;
    explicit Job(const World& w):world(w){}

    void select(int start,int count){
        // Lock all sparse sets before generating ANY dense geometry.
        for(int i=0;i<2;++i){
            auto& x=frames[i];
            rim::build(mesh,31+i,x.poses,x.base);
            insist(x.base.sampled.size()==(i?183:194),"sampled population changed");
        }
        Set all;
        for(int i=0;i<2;++i){
            auto& x=frames[i];
            rim::census(mesh,31+i,x.poses,x.base);
            insist(x.base.domain.size()==(i?191:200),"reference population changed");
            all.insert(x.base.domain.begin(),x.base.domain.end());
        }
        insist(all.size()==360,"old matched denominator changed");
        auto it=all.begin();
        advance(it,start);
        for(int k=0;k<count;++k)sites.insert(*it++);
        auto [x,y]=*sites.begin();
        auto [u,v]=*sites.rbegin();
        cout<<"slice start="<<start<<" count="<<count<<" first="<<x<<","<<y<<" last="<<u<<","<<v<<'\n';
    }
    void label(int i){
        // The previous exclusion is used only for matched labels.
        // This job includes fixed-only sites on both sides too.
        int f=31+i;
        auto& x=frames[i];
        rim::screen::Cone cone(world,f);
        array<int,5> counts{};
        for(auto p:sites){
            Record& r=x.rows[p];
            rim::screen::Bill w;
            r.oldSafe=cone.clear(p,w);
            if(!x.base.sampled.count(p))r.group=x.base.domain.count(p)?Group::Miss:Group::Neighbor;
            else if(r.oldSafe)r.group=Group::Clear;
            else{
                insist(w.refused.size()==1&&!w.domain,"unexpected old refusal");
                int id=w.refused.begin()->first;
                insist(id==6||id==7,"unexpected old blocker");
                r.group=id==6?Group::Wave:Group::Torus;
            }
            ++counts[int(r.group)];
        }
        cout<<"labels f="<<f<<" neighbor="<<counts[0]<<" miss="<<counts[1]<<" clear="<<counts[2]
            <<" waveStop="<<counts[3]<<" torusStop="<<counts[4]<<'\n';
    }
    void freeze(int i){
        auto& x=frames[i];
        int f=31+i;
        GateBill gate;
        ClipBill clips;
        LightBill bill;
        for(int j=0;j<8;++j){
            Camera c(world,320,f+j/15.);
            curved::Eye eye(f,2.*j/15,1);
            P center=eye.project(eye.centre);
            for(auto& [p,r]:x.rows){
                Mask& m=r.masks[j];
                if(r.active())m=makeMask(x.base.tracks.at(p),j,p,center,x.poses[j],wet(c,p,gate),clips);
                r.samples[j]=shadePose(c,p,m.sphere,m.wet,m.joint,r.active(),bill);
                r.choose(j,(j?2.:1.)/15);
            }
        }
        cout<<"frozen f="<<f<<'\n';
        gate.print();clips.print();bill.print();
        for(const auto& [p,r]:x.rows)if(r.partial||r.fallbacks){
            cout<<"special f="<<f<<" p="<<p.first<<","<<p.second<<" partial="<<r.partial
                <<" joint="<<r.jointCuts<<" fallbacks="<<r.fallbacks<<" phase=";
            for(const auto& m:r.masks)cout<<m.phase();
            cout<<'\n';
        }
    }
    void compare(int i){
        int f=31+i;
        auto& x=frames[i];
        Audit audit;
        for(int n:{8,192})for(int j=0;j<n;++j){
            bool sparse=n==8;
            double w=sparse?(j?2.:1.)/15:1./192;
            Camera c(world,320,f+(sparse?j/15.:.5*(j+.5)/192));
            for(auto& [p,r]:x.rows){
                const auto* check=sparse?&r.samples[j]:nullptr;
                auto q=reference(c,p,audit.work,check,audit.lane);
                audit.add(r,q,j,sparse,w);
            }
        }
        for(auto& [p,r]:x.rows)audit.verify(f,p,r,x.base.get(p));
        cout<<"reference f="<<f<<'\n';
        audit.print();
    }
    void report()const{
        Report result;
        for(auto p:sites){
            const auto& a=frames[0].rows.at(p);
            const auto& b=frames[1].rows.at(p);
            result.pixel(31,p,a);result.pixel(32,p,b);result.pair(p,a,b);
        }
        result.print();
        Set examples;
        for(const char* label:{"new","partial","cuts","lostPairs","pairs"}){
            auto it=result.groups.find(label);
            if(it==result.groups.end())continue;
            const auto& s=it->second;
            for(auto* m:{&s.total[Split],&s.space[Split],&s.loss,&s.vsUniform})
                if(m->high>0)examples.insert(m->at);
        }
        for(auto p:examples)for(int i=0;i<2;++i)detail(31+i,p,frames[i].rows.at(p));
    }
};
} // namespace transfer

int main(int argc,char** argv)try{
    cout<<setprecision(15);
    curved::insist(argc==3,"specify START COUNT");
    auto parse=[](string arg){
        size_t n=0;
        int k=stoi(arg,&n);
        curved::insist(n==arg.size()&&k>=0&&k<=360,"invalid slice index");
        return k;
    };
    int start=parse(argv[1]),count=parse(argv[2]);
    curved::insist(count>0&&start+count<=360,"empty or out-of-range slice");
    curved::controls();transfer::controls();
    mixed::controls(mixed::oracle::fixtures);
    const World world;
    transfer::Job job(world);
    job.select(start,count);
    for(int i=0;i<2;++i){job.label(i);job.freeze(i);}
    cout.flush();
    for(int i=0;i<2;++i)job.compare(i);
    job.report();
    cout<<"PASS transfer start="<<start<<" count="<<count<<'\n';
}catch(const exception& e){
    cerr<<"FAIL transfer: "<<e.what()<<'\n';
    return 1;
}
