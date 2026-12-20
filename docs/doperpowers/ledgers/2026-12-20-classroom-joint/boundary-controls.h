#pragma once
// Exercise the decoder and per-owner intersection without a backdrop
// oracle. In particular a correct total is not a correct distribution.
namespace room::boundary {
inline void controls(){
    auto rect=[](double x0,double y0,double x1,double y1){
        return motion_detail::Ring{{x0,y0},{x1,y0},{x1,y1},{x0,y1}};
    };
    auto field=[](double t,const motion_detail::Ring& q){
        pqfilm::Cell c{t,{}};
        for(auto v:q)c.polygon.push_back({v.x,v.y});
        return c;
    };
    auto packet=[](pqfilm::Step step){
        step.kind=pqfilm::Kind::Complex;
        Wire w;
        w.send(step);
        step.cells.clear();
        return w.read();
    };
    auto close=[](double x,double y){return std::abs(x-y)<1e-8;};
    auto verify=[&](const Mass& m,int id,double weight,double x,double y){
        const auto& owner=m.weighted.at(id);
        check(m.z>0&&owner.mass>0&&close(owner.mass/m.z,weight)&&
              close(owner.first.x/owner.mass,x)&&close(owner.first.y/owner.mass,y),
              "boundary owner mass or centroid");
    };
    // Sky consists of two strips. The middle face loses its centre.
    // Both outer strips and both halves of the middle survive.
    const Pieces three{{-1,rect(0,0,.25,1)},{3,rect(.25,0,.75,1)},
                       {-1,rect(.75,0,1,1)}};
    pqfilm::Step ring;
    ring.cells={field(1,rect(0,0,.25,1)),field(1,rect(.75,0,1,1)),
                field(1,rect(.25,0,.75,.25)),field(1,rect(.25,.75,.75,1)),
                field(0,rect(.25,.25,.75,.75))};
    Integrator solve;
    const auto encoded=packet(ring);
    auto hole=solve.solve(encoded,three);
    verify(hole,-1,2./3,.5,.5);verify(hole,3,1./3,.5,.5);

    // Equivalent external contour with CW inner loop. These are true
    // signed fan inputs, independent of the encoder's sign convention.
    Edges directed;
    auto loop=[&](motion_detail::Ring q){
        for(size_t i=0;i<q.size();++i)
            directed.push_back({q[i],q[(i+1)%q.size()],1});
    };
    loop(rect(0,0,1,1));
    loop({{.25,.25},{.25,.75},{.75,.75},{.75,.25}});
    auto manual=solve.solve(directed,three);
    verify(manual,-1,2./3,.5,.5);verify(manual,3,1./3,.5,.5);

    // T=.25 everywhere except the upper right quadrant, where T=1.
    // Subdivide the left edge without a matching vertex on the right.
    pqfilm::Step attenuated;
    attenuated.cells={field(.25,rect(0,0,.5,.25)),field(.25,rect(0,.25,.5,1)),
                      field(.25,rect(.5,0,1,.5)),field(1,rect(.5,.5,1,1))};
    auto weighted=solve.solve(packet(attenuated),
                              {{9,rect(0,0,.5,1)},{2,rect(.5,0,1,1)}});
    verify(weighted,9,2./7,.25,.5);verify(weighted,2,5./7,.75,.65);

    // At the corner opposite the fan anchor each of the large signed
    // terms dwarfs the tiny remaining area. It still owns the result.
    constexpr double h=0x1p-23;
    pqfilm::Step cap;
    cap.cells={field(0,{{0,0},{1,0},{1,1-h},{1-h,1},{0,1}}),
               field(1,{{1-h,1},{1,1-h},{1,1}})};
    auto tiny=solve.solve(packet(cap),three);
    verify(tiny,-1,1,1-h/3,1-h/3);
    check(std::abs(tiny.z/(h*h*.5)-1)<1e-8,"lost signed corner");
    std::cout<<"boundaryControl hole="<<hole.z<<" directed="<<manual.z
             <<" attenuated="<<weighted.z<<" cap="<<tiny.z<<'\n';
}
} // namespace room::boundary
