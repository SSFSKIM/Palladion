// Single TU including the prior population definitions but not its main.
#include "transfer_base.inc"
namespace residual {
using transfer::Pixel;
using transfer::Mask;
using transfer::Sample;
using transfer::Energy;
using transfer::Order;
}
#include "residual.h"
#include "flag.h"
#include "verify.h"
#include "measure.h"
#include "report.h"

namespace residual {
struct StrategyCost {
    transfer::GateBill gate;
    transfer::ClipBill clips;
    transfer::LightBill prior,kept;
    Bill ungated,selected;
    FlagBill selector;
    void print()const{
        gate.print();clips.print();selector.print();
        cout<<"strategy centroid\n";
        prior.print();
        cout<<"strategy allQuadrants\n";
        ungated.print();
        cout<<"strategy selectedQuadrants\n";
        selected.print();
        cout<<"strategy unselectedCentroid\n";
        kept.print();
        using transfer::lighting::Work;
        Work combined=selected.kept;
        combined+=selected.background;combined+=selected.retry;
        for(const auto* group:{&kept.uniform,&kept.partial}){
            combined+=group->attempt;combined+=group->retry;
        }
        combined.print("adaptiveStandalone");
        insist(ungated.poses==selector.queries&&
               selected.poses==selector.edge+selector.order&&
               selected.poses+kept.uniform.poses+kept.partial.poses==ungated.poses,
               "route and work disagree");
    }
};

struct Study {
    transfer::Job job;
    array<Extras,2> extras;
    StrategyCost cost;
    Report report;
    explicit Study(const World& w):job(w){}
    void freeze(int i){
        int f=31+i;
        auto& frame=job.frames[i];
        for(int j=0;j<8;++j){
            Camera c(job.world,320,f+j/15.);
            curved::Eye eye(f,2.*j/15,1);
            auto center=eye.project(eye.centre);
            for(auto& [p,r]:frame.rows){
                Extra& x=extras[i][p];
                auto& m=r.masks[j];
                auto& prior=r.samples[j];
                vector<transfer::Ring> strips;
                if(r.active()){
                    strips=transfer::wet(c,p,cost.gate);
                    m=transfer::makeMask(frame.base.tracks.at(p),j,p,center,frame.poses[j],strips,cost.clips);
                    // Route before either estimator. Classifier has no
                    // quadrant data, hit records or reference input.
                    x.use[j]=flag(c,p,m,x.wt[j],prior,cost.selector);
                }
                transfer::LightBill base;
                prior=transfer::shadePose(c,p,m.sphere,m.wet,m.joint,r.active(),base);
                cost.prior+=base;
                if(r.active()){
                    Bill work;
                    x.wt[j]=weights(p,m,center,frame.poses[j],strips,work);
                    x.quad[j]=correct(c,p,m,x.wt[j],prior,work);
                    cost.ungated+=work;
                    if(x.use[j])cost.selected+=work;
                    else cost.kept+=base;
                }
                r.choose(j,(j?2.:1.)/15);
                x.retain(r,j);
            }
        }
    }

    void evaluate(int i){
        int f=31+i;
        auto& frame=job.frames[i];
        transfer::Audit audit;
        for(int n:{8,192})for(int j=0;j<n;++j){
            bool sparse=n==8;
            double w=sparse?(j?2.:1.)/15:1./192;
            Camera c(job.world,320,f+(sparse?j/15.:.5*(j+.5)/192));
            for(auto& [p,r]:frame.rows){
                auto q=transfer::reference(c,p,audit.work,sparse?&r.samples[j]:nullptr,audit.lane);
                audit.add(r,q,j,sparse,w);
                if(sparse&&r.active())report.audit.inspect(c,f,p,r,extras[i].at(p),j,q);
            }
        }
        for(auto& [p,r]:frame.rows){
            audit.verify(f,p,r,frame.base.get(p));
            pins(f,p,r);
            report.pixel(f,p,r,extras[i].at(p));
        }
        cout<<"reference f="<<f<<'\n';
        audit.print();
    }

    void run(int start,int count){
        job.select(start,count);
        for(int i=0;i<2;++i){job.label(i);freeze(i);}
        cost.print();
        cout.flush();
        for(int i=0;i<2;++i)evaluate(i);
        for(auto p:job.sites)report.pair(p,job.frames[0].rows.at(p),job.frames[1].rows.at(p),
                                         extras[0].at(p),extras[1].at(p));
        insist(report.groups.at("pairs").n==count,"lost matched pair");
        report.show(job,extras);
    }
};
} // namespace residual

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
    curved::insist(count>0&&start+count<=360,"slice out of range");
    curved::controls();transfer::controls();mixed::controls(mixed::oracle::fixtures);
    residual::controls();
    const World world;
    residual::Study study(world);
    study.run(start,count);
    cout<<"PASS residual start="<<start<<" count="<<count<<'\n';
}catch(const exception& e){
    cerr<<"FAIL residual: "<<e.what()<<'\n';
    return 1;
}
