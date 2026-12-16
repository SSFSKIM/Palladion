#pragma once
namespace vis {
Scene fence(int n) {
    Scene s{full()};
    auto slab=[&](P a,P b,P c,P d) {
        s.push_back(triangle(a,b,c,{0,0,.8},true));
        s.push_back(triangle(c,d,a,{0,0,.8},true));
    };
    for (int k=0;k<n;k++) {
        double lo=(k+.42)/n, hi=(k+.58)/n;
        slab({lo,-1},{hi,-1},{hi,2},{lo,2});
        slab({-1,lo},{2,lo},{2,hi},{-1,hi});
    }
    return s;
}

void growth() {
    auto run=[](const std::string& name,const Scene& s) {
        auto p=gather(s);
        auto f=p.thin.at(0);
        auto r=solve(f,p.solid);
        auto w=r.w;
        std::cout<<name<<" refs="<<p.solid.size()+1<<" pointTests="<<p.points
          <<" depthTests="<<p.depthTests<<" raw/live="<<f.bits<<"/"<<f.live
          <<" pointArea="<<.25*std::popcount(f.live)<<" allArea="<<r.visible.area
          <<" sampledArea="<<(f.bits?solve(f,p.solid,Known::Sampled).visible.area:0)
          <<" pairs="<<w.pairs<<" passes="<<w.passes<<" sides="<<w.sides
          <<" cuts="<<w.cuts<<" zCuts="<<w.depthCuts<<" pieces="<<r.count
          <<" peak="<<w.pieces<<"/"<<w.peakVerts<<"/"<<w.maxPoly<<" spill="<<w.overflow()<<std::endl;
        return r;
    };
    auto clean=run("interior",{full(),full({0,0,.3},true)});
    require(!clean.w.passes && !clean.w.peakVerts,"interior needs no scratch");
    run("island",island(false));
    run("hole",island(true));
    run("wedge",wedge());
    run("crossA",crossing(.1875));
    run("crossB",crossing(.3125));
    for (int n:{1,2,4,8,16}) {
        auto s=fence(n);
        auto r=run("fence"+std::to_string(n),s);
        require(std::abs(r.visible.area-.7056)<1e-10,"grid visibility");
        require(std::abs(r.visible.x-.3528)<1e-10 && std::abs(r.visible.y-.3528)<1e-10,"grid moments");
        std::reverse(s.begin()+1,s.end());
        require(target(s).distance(r.visible)<1e-9,"occluder order changed support");
    }
}
}
