#pragma once
// Private CPU study of NovaZeeke's Japanese Classroom (CC BY 3.0).
namespace room::moments {
// Reuse the previous pair comparator's two row slots, not its estimator.
enum Arm { Stencil,Centroid,Arms };
inline constexpr const char* label[]{"R15","R15mom"};
// Private names for extra comparison fields in the candidate row.
constexpr int openBias=md::Open,withFallback=md::DenseLanes,refCenters=md::Low,
              highHidden=md::Even,wrongOwner=md::Odd;
struct Marks {
    bool hidden=false,fallback=false,rescued=false;
    unsigned fallbackBits=0,hiddenBits=0;
    int calls=0;
};

struct ArmBill {
    RayBill rays;
    LightBill light;
    IlluminationBill lighting;
    void print(int k,long sites)const{
        check(light.pixels==sites&&lighting.pixels==sites&&lighting.hits+lighting.sky==light.calls,
              "illumination bill drift");
        rays.print(label[k]);light.print(label[k]);lighting.print(label[k]);
    }
};
struct Bill {
    Planner planner;
    array<ArmBill,Arms> arm{};
    ResponseBill fixedReplay;
    CenterAudit audit;
    md::Work old,area;
    LightBill diagnostics;
    long identities=0,projectedDifferences=0,targetDifferences=0;
    long firstSeen=0,lost=0;
    double maxDelta=0;
    void print(long sites)const{
        check(old.geometry.poses==400&&old.geometry.laneChecks==sites*32&&!old.directDisagree&&
              area.geometry.poses==16&&!targetDifferences,"lost baseline controls");
        check(identities==sites*4&&arm[Stencil].light.calls==32*sites&&
              arm[Stencil].rays.rays==32*sites&&arm[Centroid].light.calls==planner.planned&&
              arm[Centroid].rays.rays==planner.planned-planner.owners&&
              audit.probes==planner.owners&&audit.accepted==7*sites-planner.refused-planner.overflow,
              "incorrect actual calls");
        cout<<"momentExposure sites="<<sites<<" openingMatches="<<identities
            <<" projectedDifferences="<<projectedDifferences<<" targetDifferences="<<targetDifferences
            <<" newTargetPose="<<firstSeen<<" lostTargetPose="<<lost
            <<" maxPoseMassChange="<<maxDelta<<'\n';
        planner.print();
        for(int k=0;k<Arms;++k)arm[k].print(k,sites);
        fixedReplay.print(label[Stencil]);audit.print();
        old.geometry.print();area.geometry.print();
        area.light[md::Area8].print("sharedR15Area");diagnostics.print("auditOnlyResolve");
    }
};

struct Endpoint {
    space::Exposure data;
    vector<Marks> marks;
    md::Errors sensitivity,phase;
    void evaluate(const World& w,const md::Window& win,const Frame& f,Bill& bill){
        const size_t n=win.sites.size();
        auto plans=bill.planner.discover(w,win,f.f);
        auto& fixed=data.rows[Stencil];auto& candidate=data.rows[Centroid];
        fixed=md::frame(w,win,f,bill.old);
        marks.resize(n);candidate.resize(n);
        for(size_t i=0;i<n;++i){
            auto& row=fixed[i];
            data.selected.push_back(row.observed());
            sensitivity.add(win.sites[i],row,nullptr,md::Low,md::Dense);
            phase.add(win.sites[i],row,nullptr,md::Even,md::Odd);
            candidate[i].first=row.first;candidate[i].last=row.last;
            candidate[i].val[md::Dense]=row[md::Dense];
            row.val[md::Eight]={};row.val[md::Area8]={};
        }
        array<vector<Illumination>,Arms> relight;
        for(auto& v:relight)v.resize(n);
        vector<Response> replay(n);
        for(int j=0;j<8;++j){
            const auto c=pose(f.f,j);
            const auto node=timing::node(timing::Anchored,j);
            const double weight=double(node.numerator)/node.denominator;
            auto bins=win.project(w,c,bill.area.geometry);
            for(size_t i=0;i<n;++i){
                const Pixel p=win.sites[i];
                auto& mark=marks[i];
                array<Hit,4> opening{};
                auto lanes=[&](int k){
                    auto& paid=bill.arm[k];
                    Light four;
                    for(int s=0;s<4;++s){
                        auto point=md::lanes[s];
                        V ray=md::rayAt(c,p,point);
                        auto h=nearest(w,c,ray,paid.rays);
                        if(!j){
                            if(k==Stencil)opening[s]=h;
                            else{
                                check(opening[s].face==h.face&&opening[s].depth==h.depth,
                                      "changed opening ray");
                                ++bill.identities;
                            }
                        }
                        if(md::target(w,h.face))md::support(f,p);
                        auto other=md::projected(bins[i],point);
                        bill.projectedDifferences+=h.face!=other.face;
                        bill.targetDifferences+=md::target(w,h.face)!=md::target(w,other.face);
                        four.add(radiance(w,c,h.face,ray,paid.light),.25);
                        relight[k][i].add(w,c,h.face,ray,.25*weight);
                        if(k==Stencil)replay[i].add(w,c,h.face,ray,.25*weight);
                        else ++mark.calls;
                    }
                    return four;
                };
                const Light base=lanes(Stencil);
                Light unused;
                const auto area=md::integrate(w,c,p,bins[i],false,unused,bill.area);
                if(area.target>md::eps)md::support(f,p);
                fixed[i].val[md::Area8].l.add(area,weight);
                fixed[i].val[md::Eight].l.add(base,weight);
                const auto& plan=plans[i];
                const bool use=plan.pick.use[j];
                Light sample,wrong,ref,refined;
                if(!use){
                    sample=lanes(Centroid);
                    if(j){mark.fallback=true;mark.fallbackBits|=1u<<j;}
                    ref=refined=wrong=sample;
                }else{
                    const auto& parts=plan.cells[j];
                    mark.rescued|=parts.size()>4;
                    double mass=0;
                    for(auto& part:parts){
                        check(part.mass>0&&std::isfinite(part.mass),"bad owner coverage");
                        auto ray=md::rayAt(c,p,part.center);
                        auto value=radiance(w,c,part.face,ray,bill.arm[Centroid].light);
                        sample.add(value,part.mass);mass+=part.mass;
                        ++mark.calls;
                        relight[Centroid][i].add(w,c,part.face,ray,weight*part.mass);
                        if(bill.audit.inspect(w,c,p,j,part,ray,value,wrong)){
                            mark.hidden=true;mark.hiddenBits|=1u<<j;
                        }
                    }
                    check(std::abs(mass-1)<1e-8,"missing candidate mass");
                    bill.audit.compare(w,c,p,bins[i],parts,sample,area,ref,refined);
                }
                if(sample.target>md::eps)md::support(f,p);
                bill.firstSeen+=sample.target>md::eps&&base.target<=md::eps;
                bill.lost+=sample.target<=md::eps&&base.target>md::eps;
                bill.maxDelta=std::max(bill.maxDelta,std::abs(base.target-sample.target));
                auto& v=candidate[i].val;
                v[md::Eight].l.add(sample,weight);
                v[openBias].l.add(j?area:sample,weight);
                v[withFallback].l.add(use?area:sample,weight);
                v[refCenters].l.add(ref,weight);
                v[highHidden].l.add(refined,weight);
                v[wrongOwner].l.add(wrong,weight);
            }
        }
        for(size_t i=0;i<n;++i){
            check(marks[i].calls==plans[i].pick.calls&&marks[i].calls<=32,"site exceeded budget");
            auto& common=fixed[i].val[md::Area8];
            common.finish(w,bill.area.light[md::Area8]);
            candidate[i].val[md::Area8]=common;
            for(int k=0;k<Arms;++k){
                auto& arm=bill.arm[k];
                auto& value=data.rows[k][i].val[md::Eight];
                value.finish(w,arm.light);
                relight[k][i].verify(w,value.l,arm.lighting);
                if(k==Stencil)replay[i].verify(w,value.l,60,bill.fixedReplay);
            }
            for(int field:{openBias,withFallback,refCenters,highHidden,wrongOwner})
                candidate[i].val[field].finish(w,bill.diagnostics);
        }
    }
};
} // namespace room::moments
