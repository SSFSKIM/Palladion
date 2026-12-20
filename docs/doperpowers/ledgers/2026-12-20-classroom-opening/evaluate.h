#pragma once
namespace room::opening {
// md::Eight and md::Area8 are the budgeted estimate and clipped R15
// respectively. Give names to the other private comparison slots.
constexpr int prior=md::Open,hybrid=md::DenseLanes,owners=md::Low,
              selected=md::Even,same=md::Odd;
struct Flags {
    unsigned fallback=0;
    int calls=0;
    bool approx=false,miss=false;
};
struct Bill {
    pool::Work replay;
    mm::Batch opening;
    pool::Prices price;
    RayBill ids,extra;
    LightBill paid,audit,exact,resolve;
    IlluminationBill cache;
    md::Work area;
    pool::Impact identical,views;
    long matched=0,expected=0,metalReduced=0,containsOpening=0,mergedOpening=0;
    double exactGap=0,viewGap=0,maxArea=0;
    void print()const{
        auto sites=replay.sites;
        check(opening.poses==2&&opening.geometry.pixels==sites&&area.geometry.poses==2&&
              opening.geometry.parts+replay.batch.geometry.parts==price.keys&&
              matched==4*sites&&ids.rays==matched&&price.maxPaid<=32&&expected==paid.calls&&
              cache.pixels==sites&&cache.hits+cache.sky==paid.calls,"opening counts");
        cout<<"priorAndSharedLater\n";
        replay.print();
        cout<<"separateOpening sites="<<sites<<" idMatches="<<matched<<" paid="<<expected
            <<" openGroups="<<containsOpening<<" reducedWithOpening="<<mergedOpening
            <<" reducedMetal="<<metalReduced<<" exactScene="<<exactGap<<" viewScene="<<viewGap
            <<" massGap="<<maxArea<<'\n';
        opening.print();price.print();
        ids.print("idOnly");extra.print("extraRays");paid.print("R15area");
        audit.print("ownerControl");exact.print("exactControl");
        identical.print("same");views.print("views");cache.print("R15area");
    }
};
struct Endpoint {
    pool::Endpoint before;
    vector<md::Row> rows;
    vector<Flags> flags;
    void evaluate(const World& w,const md::Window& win,const Frame& f,Bill& bill){
        pool::BatchRows parts;
        vector<pool::Lanes> previous;
        before.evaluate(w,win,f,bill.replay,&parts,&previous);
        pool::Cameras cam;
        for(int j=0;j<8;++j)cam.push_back(mm::pose(f.f,j));
        parts[0]=bill.opening.solve(w,cam[0],win.sites);
        size_t storage=sizeof(parts);
        for(auto& pose:parts){
            storage+=pose.capacity()*sizeof(mm::Parts);
            for(auto& list:pose)storage+=list.capacity()*sizeof(mm::Part);
        }
        bill.price.peakStore=std::max(storage,bill.price.peakStore);
        auto bins=win.project(w,cam[0],bill.area.geometry);
        size_t n=win.sites.size();
        rows.resize(n);flags.resize(n);
        long areaPositive=0,pickPositive=0,misses=0,extra=0;
        double missedMass=0;
        md::Errors openingError;
        for(size_t i=0;i<n;++i){
            Pixel p=win.sites[i];
            pool::Schedule plan;
            plan.build(w,cam,p,parts,i,bill.price,bill.extra,&bill.ids);
            check(!(plan.fallback&1u)&&plan.calls<=32,"opening fallback or budget");
            for(int s=0;s<4;++s){
                auto a=previous[i][s],b=plan.hits[0][s];
                check(a.face==b.face&&a.depth==b.depth,"opening depth or owner changed");
                ++bill.matched;
            }
            auto& flag=flags[i];
            flag={plan.fallback,plan.calls,plan.approx,false};
            bill.expected+=plan.calls;
            for(auto& g:plan.paid){
                bill.containsOpening+=g.j==0;
                bill.mergedOpening+=g.reduced&&g.j==0;
                if(g.reduced&&g.key.mesh>=0){
                    auto& m=w.meshes.at(g.key.mesh).material;
                    bill.metalReduced+=m=="ChairStainlessBSDF"||m=="ChairFrameBSDF"||m=="WindowFrameBSDF";
                }
            }
            auto& old=before.data.rows[pool::Pool][i];
            auto& fixed=before.data.rows[pool::Fixed][i];
            auto& row=rows[i];auto& v=row.val;
            row.first=old.first;row.last=old.last;
            v[md::Dense]=old[md::Dense];v[md::Area8]=old[md::Area8];
            v[prior]=old[md::Eight];

            // Replace only the pre-film opening light. Use clipped area
            // for this diagnostic, never to schedule or shade the candidate.
            Light unused;
            Light area=md::integrate(w,cam[0],p,bins[i],false,unused,bill.area);
            const auto& open=fixed[md::Open].l;
            v[hybrid].l=v[prior].l;
            v[hybrid].l.add(open,-1./15);v[hybrid].l.add(area,1./15);
            bool present=area.target>md::eps,picked=open.target>0;
            areaPositive+=present;pickPositive+=picked;extra+=!present&&picked;
            if(present)md::support(f,p);
            if(present&&!picked){flag.miss=true;++misses;missedMass+=area.target;}
            md::Row instant;
            instant.val[md::Eight]=fixed[md::Open];
            instant.val[md::Area8].l=area;
            instant.val[md::Area8].finish(w,bill.resolve);
            openingError.add(p,instant,nullptr,md::Eight,md::Area8);

            Illumination cache;
            auto start=bill.paid.calls;
            for(int j=0;j<8;++j){
                double weight=(j?2.:1.)/15;
                bool fallback=plan.fallback&(1u<<j);
                Light four;
                if(fallback){
                    four=pool::four(w,cam[j],p,plan.hits[j],weight,bill.paid,&cache);
                    v[md::Eight].l.add(four,weight);v[same].l.add(four,weight);
                }
                Light all;
                if(parts[j][i].empty())all=four;
                else for(auto& part:parts[j][i]){
                    V ray=md::rayAt(cam[j],p,part.center);
                    all.add(radiance(w,cam[j],part.face,ray,bill.audit),part.mass);
                }
                if(!j)bill.maxArea=std::max(bill.maxArea,std::abs(all.target-area.target));
                v[owners].l.add(all,weight);
                v[selected].l.add(fallback?four:all,weight);
            }
            pool::groups(w,cam,plan.exact,v[same].l,bill.exact);
            pool::groups(w,cam,plan.paid,v[md::Eight].l,bill.paid,&bill.price,&cache);
            check(bill.paid.calls-start==plan.calls,"wrong site bill");
            auto& value=v[md::Eight];
            value.finish(w,bill.paid);
            cache.verify(w,value.l,bill.cache);
            if(value.l.target>md::eps)md::support(f,p);
            for(int k:{hybrid,owners,selected,same})v[k].finish(w,bill.resolve);
            bill.exactGap=std::max(bill.exactGap,pool::difference(v[same].l,v[selected].l));
            bill.viewGap=std::max(bill.viewGap,pool::difference(value.l,v[same].l));
            check(bill.exactGap<1e-9&&std::abs(value.l.target-v[selected].l.target)<1e-10&&
                  std::abs(value.l.alpha-v[selected].l.alpha)<1e-10,"merged response or support drift");
            bill.identical.add(v[selected],v[same]);bill.views.add(v[same],value);
        }
        cout<<"instant f="<<f.f<<" n="<<n<<" areaPositive="<<areaPositive<<" pickPositive="<<pickPositive
            <<" areaOnly="<<misses<<" missedMass="<<missedMass<<" pickOnly="<<extra;
        openingError.print();
    }
};
} // namespace room::opening
