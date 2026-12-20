#pragma once
// Controls for the phase comparison. Include after check.h and the shift declaration.
void phaseChecks(const Shape& mesh) {
    check(mesh);
    auto sum=[](auto inside,bool move) {
        double a=0;
        for (int j=0;j<8;++j) {
            XY q=move ? shift(j) : XY{0,0};
            for (auto p:positions) if (inside(p+q)) a+=weight(R15,j)*.25;
        }
        return a;
    };
    auto axis=[](XY p) {return p.x<.88;};
    auto tilted=[](XY p) {return p.x<.5+.3*(p.y-.5);};
    insist(std::abs(sum(axis,false)-1)<1e-12 && std::abs(sum(axis,true)-.9)<1e-12,
           "last lane did not cross stationary axis");
    insist(std::abs(sum(tilted,false)-.5)<1e-12 &&
           std::abs(sum(tilted,true)-8./15)<1e-12,"lost oblique failure");
    for (bool reverse:{false,true}) {
        std::array<double,5> moments{};
        for (int j=0;j<8;++j) {
            auto s=shift(j,reverse);
            double w=weight(R15,j),u=timeAt(R15,j);
            if (!j) insist(s.x==0 && s.y==0,"opening pick moved");
            for (auto p:positions) {
                XY q=p+s;
                insist(q.x>0 && q.x<1 && q.y>0 && q.y<1,"neighbour required");
            }
            std::array<double,5> terms{s.x,s.y,s.x*s.y,s.x*u,s.y*u};
            for (int i=0;i<5;++i) moments[i]+=w*terms[i];
        }
        for (double x:moments) insist(std::abs(x)<1e-14,"offset correlation");
    }

    // Test the sign of a projection shift against moving the rays instead.
    for (int j:{1,4,7}) {
        Eye eye(17,timeAt(R15,j),6);
        auto poly=mesh.contour(eye);
        XY q=shift(j);
        for (auto& p:poly) p=p-q;
        std::array<int,12> masks{};
        raster(poly,1920,1080,[&](int x,int y,Foot f){
            if (x>=923 && x<935 && y==728) masks[x-923]=f.mask;
        });
        for (int i=0;i<12;++i) for (int s=0;s<4;++s)
            insist(bool(masks[i] & (1<<s)) ==
                   direct(mesh,eye,XY{923.+i,728.}+positions[s]+q),"shifted lane");
    }
    std::cout<<"phase controls passed\n";
}
