#pragma once
// Private after chair-glint.h. Off-axis pinhole: fixed eye, axes, axial
// clip planes and light. The animated crop moves over the same image
// plane, NOT a camera truck or a translation of already resolved RGB.
namespace room::sweep {
constexpr std::int64_t duration=11760000;
inline double shift(std::int64_t tick,std::int64_t start){
    check(start>=0&&tick>=start&&tick-start<=2*duration,"outside sweep");
    return -6.+double(6*(tick-start))/duration;
}
inline Camera pose(const World& w,std::int64_t tick,std::int64_t start){
    Camera c=glint::pose(w,0,-1); // calibrated optical basis, no 30 Hz stepping
    c.cx+=shift(tick,start);
    c.frame=double(tick)/duration;
    return c;
}

// Real first / last ticks and a fractional near-edge tick. Project the
// actual room independently of the ranked broad phase. Also check that
// nearest and four-lane queries use exactly the same off-axis camera.
inline void admitAt(const World& w,std::int64_t tick,std::int64_t start){
    namespace md=motion_detail;
    Camera c=pose(w,tick,start);
    double dx=shift(tick,start),x=926.5+dx;
    Pixel p{int(std::floor(x)),421};
    md::P u{x-p.first,.5};
    md::Window window(Set{{p.first-1,421},p,{p.first+1,421}});
    ink::Oracle oracle;
    auto bins=window.project(w,c,oracle.geometry);
    auto ray=c.ray(x,421.5);
    RayBill rays;
    auto h=nearest(w,c,ray,rays),z=md::projected(bins.at(1),u);
    V aim=glint::point(w.triangles.at(glint::face));
    std::cout<<"sweepCenter tick="<<tick<<" dx="<<dx<<" cx="<<c.cx<<" x="<<x
             <<" owner="<<h.face<<" projected="<<z.face<<" axial="<<h.depth<<std::endl;
    check(h.face==glint::face&&z.face==h.face&&std::abs(z.depth-h.depth)<1e-9&&
          peak(c.eye+ray*h.depth-aim)<1e-9,"sweep missed calibrated point");
    picks::Bill pick;
    auto lanes=pick.solve(w,c,window.sites);
    joint::Ranked rank;
    auto cuts=rank.solve(w,c,window.sites,std::vector<md::Line>(3,{0,0,-1}));
    double area=0,far=0;
    for(int i=0;i<3;++i){
        auto q=window.sites[i];
        for(int k=0;k<4;++k){
            auto a=lanes[i][k],b=md::projected(bins[i],md::lanes[k]);
            check(a.face==b.face&&std::abs(a.depth-b.depth)<1e-8,"sweep lane mismatch");
        }
        auto pieces=md::square();
        for(auto& s:bins[i])md::insert(pieces,s,oracle.geometry);
        ink::Side side;
        for(auto& part:pieces)oracle.integrate(w,c,q,part.face,part.polygon,side);
        check(std::abs(side.mass-1)<1e-9,"sweep area loss");
        oracle.compare(side.faces,cuts[i].whole);
        for(auto& [id,r]:side.faces){
            if(glint::rail(id))area+=r.mass;
            if(glint::deeper(w,c,q,id))far+=r.mass;
        }
    }
    std::cout<<"sweepAdmission tick="<<tick<<" lanes="<<pick.matched
             <<" rail3="<<area<<" farther3="<<far<<" ownerL1="<<oracle.ownerError
             <<" firstL1="<<oracle.momentError<<std::endl;
    check(area>.5&&area<.6&&far>md::eps,"sweep lost rail or background");
}
} // namespace room::sweep
