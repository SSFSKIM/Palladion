#pragma once
namespace ribbon {
struct Err {
    double squares=0,peak=0,jitter=0,step=0;
    int count=0,pairs=0;
    void add(double error,double prior,bool first) {
        require(std::isfinite(error),"non-finite comparison");
        squares+=error*error;
        peak=std::max(peak,std::abs(error));
        ++count;
        if (!first) {
            ++pairs;
            double d=error-prior;
            step=std::max(step,std::abs(d));
            jitter+=d*d;
        }
    }
    void log() const {
        std::cout<<" "<<std::sqrt(squares/count)<<"/"<<peak<<"/"<<std::sqrt(jitter/pairs)<<"/"<<step;
    }
};

bool same(const Atlas& a,const Atlas& b) {
    if (a.knots.size()!=b.knots.size()) return false;
    for (size_t i=0;i<a.knots.size();++i) {
        auto u=a.knots[i],v=b.knots[i];
        if (u.u!=v.u || u.L!=v.L || u.m0!=v.m0 || u.m1!=v.m1 || u.m2!=v.m2) return false;
    }
    return true;
}

void motion() {
    for (auto test:tests) {
        Mesh mesh(test.s);
        Atlas best(mesh,2048), budget(mesh,256);
        require(!best.knots.empty(),"high cap exceeded");
        if (best.cost.attempts==2)
            require(same(best,Atlas(mesh,2048,8)),"full retry changed table");
        bool refused=budget.knots.empty();
        if (budget.cost.attempts==2 && !refused)
            require(same(budget,Atlas(mesh,256,8)),"budget retry changed table");
        std::cout<<test.name<<" knots/nodes/spans/lights/attempts";
        for (auto a:{&best,&budget})
            std::cout<<" "<<a->knots.size()<<"/"<<a->cost.nodes<<"/"<<a->cost.spans
                     <<"/"<<a->cost.lights<<"/"<<a->cost.attempts;
        std::cout<<std::endl;
        constexpr int frames=32,columns=20;
        Err stats[5];
        double prev[columns][5]{}, residual=0,areaResidual=0;
        Work u8,mid,w,limited;
        I active=0,emptyLane=0,positive=0;
        double missedPeak=0;
        for (int f=0;f<frames;f++) {
            auto m=test.m.at(f);
            for (int j=0;j<columns;j++) {
                double x=j-3;
                bool live=m.touches(x);
                auto left=lanes(mesh,m,x,u8,0);
                auto midpoint=lanes(mesh,m,x,mid,.5);
                // The oracle does not inherit the candidate's swept bounds.
                auto coarse=dense(mesh,m,x,resolution(mesh)/4);
                auto ref=dense(mesh,m,x,resolution(mesh));
                double target=ref.code();
                Film hi,lo;
                if (live) {
                    ++active;
                    hi=expose(best,m,x,w);
                    if (!refused) lo=expose(budget,m,x,limited);
                } else require(ref.area==0,"swept candidate loss");
                if (refused) lo=left;
                auto excess=[&](const Atlas& a, Film q) {
                    double allowance=a.absolute*ref.area+a.relative*ref.energy;
                    return std::abs(q.energy-ref.energy)-allowance;
                };
                areaResidual=std::max(areaResidual,std::abs(hi.area-ref.area));
                residual=std::max(residual,excess(best,hi));
                if (!refused) residual=std::max(residual,excess(budget,lo));
                if (ref.area>0) {
                    ++positive;
                    if (!left.area) {++emptyLane;missedPeak=std::max(missedPeak,target);}
                }
                double v[]={coarse.code(),left.code(),midpoint.code(),hi.code(),lo.code()};
                for (int k=0;k<5;k++) {
                    stats[k].add(v[k]-target,prev[j][k],!f);
                    prev[j][k]=v[k]-target;
                }
            }
        }
        std::cout<<" rms/peak/deltaRms/deltaPeak: coarse left midpoint high limited";
        for (auto& e:stats) e.log();
        std::cout<<"\n active/positive/noLeft/peak="<<active<<"/"<<positive<<"/"<<emptyLane<<"/"<<missedPeak
                 <<" leftTests/hits="<<u8.pointTests<<"/"<<u8.pointHits
                 <<" high planes/cells/fans/loads/comparisons/local="<<w.planes<<"/"<<w.cells<<"/"<<w.fans
                 <<"/"<<w.loads<<"/"<<w.comparisons<<"/"<<w.local
                 <<" areaDelta="<<areaResidual<<" energyExcess="<<residual<<std::endl;
        require(areaResidual<1e-5,"area mismatch");
        require(residual<1e-6,"energy enclosure disagreement");
        if (refused) require(stats[4].squares==stats[1].squares,"fallback is not whole shot");
    }
    for (int n:{1,16,256,4096}) {
        Surface s=tests[1].s; s.divisions=n;
        Atlas a(Mesh(s),256);
        std::cout<<"linear rows="<<n<<" knots="<<a.knots.size()<<" nodes="<<a.cost.nodes
                 <<" visits="<<a.cost.spans<<" lights="<<a.cost.lights<<"\n";
    }
}
}
