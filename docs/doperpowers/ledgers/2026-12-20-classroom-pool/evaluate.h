#pragma once
namespace room::pool {
// Same two comparator slots as the previous study. The five extra
// fields contain counterfactuals; none participates in admission.
enum Arm { Fixed,Pool };
constexpr int old=md::Open,full=md::DenseLanes,selected=md::Low,
              coalesced=md::Even,ideal=md::Odd;
struct Flags {
    unsigned prior=0,mask=0;
    int calls=0;
    bool approx=false;
};
struct Impact {
    long base=0,coral=0,effect=0,lost=0,extra=0;
    void add(const md::Value& prev,const md::Value& next){
        base+=lighting::differs(prev.base,next.base);
        coral+=lighting::differs(prev.edit,next.edit);
        effect+=peak(prev.bytes()-next.bytes())>0;
        lost+=peak(prev.bytes())>0&&peak(next.bytes())==0;
        extra+=peak(prev.bytes())==0&&peak(next.bytes())>0;
    }
    void print(const char* name)const{
        cout<<"rounding "<<name<<" base="<<base<<" coral="<<coral
            <<" effect="<<effect<<" lostEdit="<<lost<<" extraEdit="<<extra<<'\n';
    }
};
struct Work {
    mm::Batch batch;
    Prices price;
    RayBill original,paid;
    LightBill baseline,ownerAudit,exactAudit,candidate,resolve;
    ResponseBill fixedResponse;
    IlluminationBill cache;
    md::Work reference,area;
    Impact exact,views;
    long sites=0,priorCalls=0,priorFallback=0,match=0,expected=0,faceDrift=0;
    double areaGap=0,exactGap=0,approxGap=0;
    void print()const{
        check(reference.geometry.poses==400&&!reference.directDisagree&&
              reference.geometry.laneChecks==32*sites&&area.geometry.poses==16&&
              batch.poses==14&&batch.geometry.pixels==sites*7,"reference accounting");
        check(price.keys==batch.geometry.parts&&match==sites*4&&
              baseline.calls==original.rays&&original.rays==32*sites&&
              expected==candidate.calls&&price.maxPaid<=32&&
              candidate.calls==cache.hits+cache.sky&&cache.pixels==sites,"sample accounting");
        cout<<"poolExposure sites="<<sites<<" opening="<<match<<" previousCalls="<<priorCalls
            <<" previousFallback="<<priorFallback<<" paid="<<expected<<" fixedIdDiff="<<faceDrift
            <<" areaGap="<<areaGap<<" exactScene="<<exactGap<<" approxScene="<<approxGap<<'\n';
        batch.print();price.print();
        exact.print("same");views.print("views");
        original.print("fixedRays");paid.print("poolRays");
        baseline.print("R15");candidate.print("R15pool");
        ownerAudit.print("ownerAudit");exactAudit.print("exactAudit");
        cache.print("R15pool");fixedResponse.print("R15");
    }
};

inline Light four(const World& w,const Camera& c,Pixel p,const Lanes& hits,
                  double weight,LightBill& cost,Illumination* cache=nullptr,Response* replay=nullptr){
    Light light;
    for(int s=0;s<4;++s){
        V ray=md::rayAt(c,p,md::lanes[s]);
        int id=hits[s].face;
        light.add(radiance(w,c,id,ray,cost),.25);
        if(cache)cache->add(w,c,id,ray,.25*weight);
        if(replay)replay->add(w,c,id,ray,.25*weight);
    }
    return light;
}
inline void groups(const World& w,const Cameras& cam,const Groups& g,Light& sum,
                   LightBill& cost,Prices* price=nullptr,Illumination* cache=nullptr){
    for(const auto& part:g){
        V ray=part.direction();
        double weight=part.mass*(2./15);
        auto v=shade(w,part.key,ray,cost);
        sum.add(v,weight);
        if(price)price->pivots+=pivot(w,cam[part.j],part.face,part.key,normalize(part.sum));
        if(cache)cache->add(w,cam[part.j],part.face,ray,weight);
    }
}
inline double difference(const Light& a,const Light& b){
    return std::max({peak(a.base-b.base),peak(a.edit-b.edit),std::abs(a.alpha-b.alpha),
                     std::abs(a.target-b.target),std::abs(a.gain-b.gain)});
}
struct Endpoint {
    space::Exposure data;
    vector<Flags> flags;
    md::Errors phase,low;
    void evaluate(const World& w,const md::Window& win,const Frame& f,Work& bill,
                  BatchRows* retained=nullptr,vector<Lanes>* opening=nullptr){
        auto& fixed=data.rows[Fixed];auto& pooled=data.rows[Pool];
        fixed=md::frame(w,win,f,bill.reference);
        size_t n=fixed.size();
        pooled.resize(n);flags.resize(n);
        for(size_t i=0;i<n;++i){
            data.selected.push_back(fixed[i].observed());
            low.add(win.sites[i],fixed[i],nullptr,md::Low,md::Dense);
            phase.add(win.sites[i],fixed[i],nullptr,md::Even,md::Odd);
            pooled[i].first=fixed[i].first;pooled[i].last=fixed[i].last;
            pooled[i].val[md::Dense]=fixed[i][md::Dense];
            pooled[i].val[ideal].l.add(fixed[i][md::Open].l,1./15);
            fixed[i].val[md::Eight]={};fixed[i].val[md::Area8]={};
        }

        BatchRows parts;
        Cameras cam;
        size_t storage=sizeof(parts);
        vector<array<Lanes,8>> truth(n); // audit-only fixed arm
        for(int j=0;j<8;++j){
            cam.push_back(mm::pose(f.f,j));
            auto& c=cam.back();
            if(j){
                parts[j]=bill.batch.solve(w,c,win.sites);
                storage+=parts[j].capacity()*sizeof(mm::Parts);
                for(auto& list:parts[j])storage+=list.capacity()*sizeof(mm::Part);
            }
            auto bins=win.project(w,c,bill.area.geometry);
            for(size_t i=0;i<n;++i){
                Pixel p=win.sites[i];
                auto& hits=truth[i][j];
                hits=trace(w,c,p,bill.original);
                for(int s=0;s<4;++s){
                    auto h=md::projected(bins[i],md::lanes[s]);
                    bill.faceDrift+=h.face!=hits[s].face;
                    check(md::target(w,h.face)==md::target(w,hits[s].face),"fixed projection disagreement");
                    if(md::target(w,h.face))md::support(f,p);
                }
                Light unused;
                auto q=md::integrate(w,c,p,bins[i],false,unused,bill.area);
                if(q.target>md::eps)md::support(f,p);
                fixed[i].val[md::Area8].l.add(q,(j?2.:1.)/15);
                if(j){
                    pooled[i].val[ideal].l.add(q,2./15);
                    if(!parts[j][i].empty()){
                        double mass=0;
                        for(auto& z:parts[j][i])if(md::target(w,z.face))mass+=z.mass;
                        bill.areaGap=std::max(bill.areaGap,std::abs(q.target-mass));
                    }
                }
            }
        }
        bill.price.peakStore=std::max(bill.price.peakStore,storage);

        for(size_t i=0;i<n;++i){
            Pixel p=win.sites[i];
            Schedule plan;
            plan.build(w,cam,p,parts,i,bill.price,bill.paid);
            if(opening)opening->push_back(plan.hits[0]);
            mm::Sizes sizes{};
            for(int j=1;j<8;++j)sizes[j]=int(parts[j][i].size());
            auto before=mm::admit(sizes);
            auto& mark=flags[i];mark.mask=plan.fallback;
            mark.calls=plan.calls;mark.approx=plan.approx;
            bill.priorCalls+=before.calls;bill.expected+=plan.calls;++bill.sites;
            auto& v=pooled[i].val;
            Illumination cache;
            Response replay;
            auto start=bill.candidate.calls;
            for(int j=0;j<8;++j){
                auto& c=cam[j];
                double weight=(j?2.:1.)/15;
                const Light base=four(w,c,p,truth[i][j],weight,bill.baseline,nullptr,&replay);
                fixed[i].val[md::Eight].l.add(base,weight);
                if(!j)for(int s=0;s<4;++s){
                    auto a=truth[i][0][s],b=plan.hits[0][s];
                    check(a.face==b.face&&a.depth==b.depth,"opening changed");++bill.match;
                }
                const bool fallback=!j||(plan.fallback&(1u<<j));
                if(fallback){
                    auto sample=four(w,c,p,plan.hits[j],weight,bill.candidate,&cache);
                    v[md::Eight].l.add(sample,weight);
                    v[coalesced].l.add(sample,weight);
                    v[selected].l.add(sample,weight);
                }

                // Control only: unlimited per-owner shading, and the
                // two counterfactual choices of fallback poses.
                Light all;
                if(!j||parts[j][i].empty())all=base;
                else for(auto& z:parts[j][i]){
                    V ray=md::rayAt(c,p,z.center);
                    all.add(radiance(w,c,z.face,ray,bill.ownerAudit),z.mass);
                }
                if(j&&!before.use[j]){mark.prior|=1u<<j;++bill.priorFallback;}
                v[old].l.add(before.use[j]?all:base,weight);
                v[full].l.add(all,weight);
                if(!fallback)v[selected].l.add(all,weight);
            }
            groups(w,cam,plan.exact,v[coalesced].l,bill.exactAudit);
            groups(w,cam,plan.paid,v[md::Eight].l,bill.candidate,&bill.price,&cache);
            check(bill.candidate.calls-start==plan.calls&&plan.calls<=32,"pooled budget exceeded");
            auto& value=v[md::Eight];
            value.finish(w,bill.candidate);
            cache.verify(w,value.l,bill.cache);
            if(value.l.target>md::eps)md::support(f,p);
            auto gap=difference(v[coalesced].l,v[selected].l);
            check(gap<1e-9,"same-response coalescing changed light");
            check(std::abs(value.l.target-v[selected].l.target)<1e-10&&
                  std::abs(value.l.alpha-v[selected].l.alpha)<1e-10,"merged support changed");
            bill.exactGap=std::max(bill.exactGap,gap);
            bill.approxGap=std::max(bill.approxGap,difference(value.l,v[coalesced].l));
            for(int k:{old,full,selected,coalesced,ideal})v[k].finish(w,bill.resolve);
            bill.exact.add(v[selected],v[coalesced]);
            bill.views.add(v[coalesced],value);
            auto& control=fixed[i].val;
            control[md::Eight].finish(w,bill.baseline);
            replay.verify(w,control[md::Eight].l,60,bill.fixedResponse);
            control[md::Area8].finish(w,bill.area.light[md::Area8]);
            v[md::Area8]=control[md::Area8];
        }
        if(retained)*retained=std::move(parts);
    }
};
} // namespace room::pool
