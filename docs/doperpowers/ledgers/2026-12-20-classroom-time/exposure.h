#pragma once
namespace room::temporal {
namespace mm=room::moments;
struct Arm {
    mm::Batch batch;
    pool::Prices price;
    LightBill shades,unlimited,exact;
    pool::Impact sameChange,viewChange;
    md::Work area;
    IlluminationBill cache;
    long sites=0,reducedMetal=0;
    double massGap=0,sameGap=0,viewGap=0;
    void print(int k,long count)const{
        check(sites==count&&batch.geometry.pixels==8*sites&&batch.poses==16&&
              area.geometry.poses==16&&price.full==batch.geometry.parts&&
              price.exact==exact.calls&&price.full==unlimited.calls&&
              price.full-price.exactJoins-price.litJoins==shades.calls&&
              price.maxPaid<=32&&shades.calls==cache.hits+cache.sky,"time billing");
        cout<<"colourArm "<<names[k]<<" sites="<<sites<<" paid="<<shades.calls
            <<" massGap="<<massGap<<" exactGap="<<sameGap<<" viewGap="<<viewGap
            <<" reducedMetal="<<reducedMetal<<'\n';
        batch.print();price.print();shades.print(names[k]);cache.print(names[k]);
        sameChange.print("same");viewChange.print("views");
    }
};
struct Bill {
    md::Work control;
    picks::Bill ownership;
    array<Arm,Count> arms{};
    void print(long sites)const{
        check(control.geometry.poses==400&&control.geometry.laneChecks==32*sites&&
              !control.directDisagree,"old visibility controls");
        ownership.print();
        for(int k=0;k<Count;++k)arms[k].print(k,sites);
    }
};

struct Endpoint {
    // Same unmodified cohort and M192 rows for every arm. The
    // midpoints are colour quadrature only, never ownership inputs.
    array<vector<md::Row>,Count> rows;
    vector<bool> eligible;
    array<vector<bool>,Count> merged;
    md::Errors low,phase;
    void evaluate(const World& w,const md::Window& win,const Frame& f,const Rules& clocks,Bill& bill){
        auto base=md::frame(w,win,f,bill.control);
        const size_t n=base.size();
        auto ids=bill.ownership.solve(w,Camera(f.f),win.sites);
        check(ids.size()==n,"incomplete opening picks");
        for(size_t i=0;i<n;++i){
            Pixel p=win.sites[i];
            for(auto h:ids[i])if(md::target(w,h.face))md::support(f,p);
            auto& r=base[i];
            eligible.push_back(r.observed());
            low.add(p,r,nullptr,md::Low,md::Dense);
            phase.add(p,r,nullptr,md::Even,md::Odd);
            r.val[md::Eight]={};r.val[md::Area8]={};
        }
        for(int k=0;k<Count;++k){
            auto& arm=bill.arms[k];auto& price=arm.price;
            auto& answer=rows[k];answer=base;
            pool::Cameras cam;
            pool::BatchRows parts;
            size_t retained=sizeof(parts);
            for(int j=0;j<8;++j){
                auto node=clocks[k][j];
                cam.emplace_back(f.f+node.t());
                const auto& c=cam.back();
                parts[j]=arm.batch.solve(w,c,win.sites);
                retained+=parts[j].capacity()*sizeof(mm::Parts);
                auto bins=win.project(w,c,arm.area.geometry);
                for(size_t i=0;i<n;++i){
                    auto& list=parts[j][i];
                    check(!list.empty(),"incomplete area solve; no stencil substitution");
                    retained+=list.capacity()*sizeof(mm::Part);
                    Pixel p=win.sites[i];
                    Light unused;
                    auto q=md::integrate(w,c,p,bins[i],false,unused,arm.area);
                    double mass=0;
                    for(auto& part:list)if(md::target(w,part.face))mass+=part.mass;
                    if(mass>md::eps||q.target>md::eps)md::support(f,p);
                    arm.massGap=std::max(arm.massGap,std::abs(mass-q.target));
                    answer[i].val[md::Area8].l.add(q,node.weight);
                }
            }
            price.peakStore=std::max(price.peakStore,retained);
            for(size_t i=0;i<n;++i)integrate(w,win.sites[i],k,i,clocks[k],cam,parts,arm);
        }
    }

    void integrate(const World& w,Pixel p,int k,size_t i,const Rule& rule,
                   const pool::Cameras& cam,const pool::BatchRows& parts,Arm& arm){
        auto& price=arm.price;
        auto& row=rows[k][i].val;
        pool::Groups groups;
        md::Value full,exact;
        int size=0;
        for(int j=0;j<8;++j){
            Light all;
            for(auto part:parts[j][i]){
                V ray=md::rayAt(cam[j],p,part.center);
                // Use units of 2/15 for all three schedules, as in
                // pool::groups. Scale the sum AND mass before reduction.
                double m=part.mass*(rule[j].weight/(2./15));
                pool::Group group{pool::key(w,part.face,ray),j,part.face,ray,m,normalize(ray)*m,1};
                ++size;++price.keys;
                auto it=std::find_if(groups.begin(),groups.end(),[&](const auto& a){
                    ++price.probes;return a.shares(group);
                });
                if(it==groups.end())groups.push_back(group);
                else{it->absorb(group);++price.exactJoins;}
                all.add(radiance(w,cam[j],part.face,ray,arm.unlimited),part.mass);
            }
            full.l.add(all,rule[j].weight);
        }
        ++arm.sites;
        price.full+=size;price.fullOver+=size>32;price.maxFull=std::max(price.maxFull,size);
        int demand=int(groups.size());
        price.exact+=demand;price.exactOver+=demand>32;price.maxExact=std::max(price.maxExact,demand);
        price.peakScratch=std::max(price.peakScratch,sizeof(groups)+groups.capacity()*sizeof(pool::Group));
        pool::groups(w,cam,groups,exact.l,arm.exact);
        bool approx=demand>32;
        price.approxSites+=approx;merged[k].push_back(approx);
        // Fail the study if the full-coverage hypothesis is infeasible.
        // No masks or fixed-lane rescue are allowed in these arms.
        price.reduce(groups,32);
        price.maxPaid=std::max(price.maxPaid,int(groups.size()));
        for(auto& g:groups)if(g.reduced&&g.key.mesh>=0){
            auto& m=w.meshes.at(g.key.mesh).material;
            arm.reducedMetal+=m=="ChairStainlessBSDF"||m=="ChairFrameBSDF"||m=="WindowFrameBSDF";
        }
        Illumination response;
        auto& paid=row[md::Eight];
        pool::groups(w,cam,groups,paid.l,arm.shades,&price,&response);
        paid.finish(w,arm.shades);
        row[md::Area8].finish(w,arm.area.light[md::Area8]);
        full.finish(w,arm.unlimited);exact.finish(w,arm.exact);
        response.verify(w,paid.l,arm.cache);
        arm.sameChange.add(full,exact);arm.viewChange.add(exact,paid);
        arm.sameGap=std::max(arm.sameGap,pool::difference(full.l,exact.l));
        arm.viewGap=std::max(arm.viewGap,pool::difference(paid.l,exact.l));
        check(arm.sameGap<1e-9&&std::abs(full.l.alpha-paid.l.alpha)<1e-10&&
              std::abs(full.l.target-paid.l.target)<1e-10,"time pooling support drift");
    }
};
} // namespace room::temporal
