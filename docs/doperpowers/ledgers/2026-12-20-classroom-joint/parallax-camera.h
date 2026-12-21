#pragma once
// Private CPU trial after time-view.h. NovaZeeke's Japanese Classroom
// via Benedikt Bitterli, CC BY 3.0; preserve the conversion's licence.
// Truck the pinhole parallel to the image plane, without changing cx.
// The former sensor shift is a target at ONE depth, never a ray offset.
namespace room::parallax {
inline Camera pose(const World& w,std::int64_t tick,std::int64_t start) {
    Camera c=glint::pose(w,0,-1);
    const auto p=glint::point(w.triangles.at(glint::face));
    const double z=dot(p-c.eye,c.forward);
    c.eye=c.eye-c.right*(sweep::shift(tick,start)*z/c.focal);
    c.frame=double(tick)/sweep::duration;
    return c;
}

namespace camera_detail {
namespace md=motion_detail;
using Tick=std::int64_t;
inline V project(const Camera& c,V p) {
    const auto v=p-c.eye;
    const double z=dot(v,c.forward);
    check(z>=nearZ&&z<=farZ,"parallax witness outside clip planes");
    return {c.cx+c.focal*dot(v,c.right)/z,540-c.focal*dot(v,c.up)/z,z};
}
inline bool bits(double a,double b) {
    return std::bit_cast<std::uint64_t>(a)==std::bit_cast<std::uint64_t>(b);
}
inline bool bits(V a,V b) {return bits(a.x,b.x)&&bits(a.y,b.y)&&bits(a.z,b.z);}
inline bool optics(const Camera& a,const Camera& b) {
    return bits(a.right,b.right)&&bits(a.up,b.up)&&bits(a.forward,b.forward)&&bits(a.focal,b.focal);
}
// The sensor-sharing precondition in time-reuse.cpp. Integer image
// displacement at a calibration point alone is not sufficient.
inline bool sensorKey(const Camera& a,const Camera& b) {
    const double d=b.cx-a.cx;
    return bits(a.eye,b.eye)&&optics(a,b)&&d>=0&&d<=9&&d==int(d);
}

// Repeat the independent projection and rank checks of the sensor
// experiment around the moving anchor. Width and light are observations,
// not constraints copied from the fixed-eye sweep.
struct Witness {
    double width=0;
    std::array<Hit,12> lanes{};
};

inline Witness inspect(const World& w,Tick tick,Tick start) {
    const auto c=parallax::pose(w,tick,start);
    const double dx=sweep::shift(tick,start),x=926.5+dx;
    const Pixel p{int(std::floor(x)),421};
    md::Window window(Set{{p.first-1,421},p,{p.first+1,421}});
    ink::Oracle oracle;
    auto bins=window.project(w,c,oracle.geometry);
    const auto& facet=w.triangles.at(glint::face);
    const V ray=c.ray(x,421.5),v=normalize(ray)*(-1),n=glint::normal(facet);
    RayBill rays;
    const auto h=nearest(w,c,ray,rays),alt=md::projected(bins[1],{x-p.first,.5});
    const double miss=peak(c.eye+ray*h.depth-glint::point(facet));
    std::cout<<"parallaxCenter tick="<<tick<<" dx="<<dx<<" x="<<x<<" cx="<<c.cx
             <<" eye="<<c.eye.x<<","<<c.eye.y<<","<<c.eye.z<<" face="<<h.face
             <<" projected="<<alt.face<<" axial="<<h.depth<<" miss="<<miss
             <<" nv="<<dot(n,v)<<" nh="<<dot(n,normalize(v+lighting::rig().sun))<<std::endl;
    check(h.face==glint::face&&alt.face==h.face&&std::abs(alt.depth-h.depth)<1e-9&&
          miss<1e-9&&dot(n,v)>0,"parallax lost calibrated facet");
    picks::Bill pick;
    const auto hits=pick.solve(w,c,window.sites); // includes bitwise BVH check
    joint::Ranked rank;
    const auto cuts=rank.solve(w,c,window.sites,std::vector<md::Line>(3,{0,0,-1}));
    Witness out;
    double far=0;
    for(int i=0;i<3;++i){
        const auto q=window.sites[i];
        for(int k=0;k<4;++k){
            const auto a=hits[i][k],b=md::projected(bins[i],md::lanes[k]);
            check(a.face==b.face&&std::abs(a.depth-b.depth)<1e-8,"parallax lane disagreement");
            out.lanes[4*i+k]=a;
        }
        auto pieces=md::square();
        for(const auto& s:bins[i])md::insert(pieces,s,oracle.geometry);
        ink::Side side;
        for(const auto& part:pieces)oracle.integrate(w,c,q,part.face,part.polygon,side);
        check(std::abs(side.mass-1)<1e-9,"parallax area loss");
        oracle.compare(side.faces,cuts[i].whole);
        for(const auto& [id,r]:side.faces){
            if(glint::rail(id))out.width+=r.mass;
            if(glint::deeper(w,c,q,id))far+=r.mass;
        }
    }
    std::cout<<"parallaxAdmission tick="<<tick<<" lanes="<<pick.matched
             <<" rail3="<<out.width<<" farther3="<<far<<" ownerL1="<<oracle.ownerError
             <<" firstL1="<<oracle.momentError<<std::endl;
    check(pick.matched==12&&out.width>md::eps&&far>md::eps,"no rail/background separation");
    return out;
}

inline Hit pointHit(const World& w,const Camera& c,double x,double y) {
    const Pixel p{int(std::floor(x)),int(std::floor(y))};
    md::Window window(Set{p});
    md::Count count;
    const auto bins=window.project(w,c,count);
    const auto independent=md::projected(bins[0],{x-p.first,y-p.second});
    RayBill cost;
    const auto hit=nearest(w,c,c.ray(x,y),cost);
    check(hit.face>=0&&hit.face==independent.face&&std::abs(hit.depth-independent.depth)<1e-8,
          "parallax depth witness disagreement");
    return hit;
}

// Follow a real background point, not a fixed screen coordinate.
// At the calibrated middle eye, the pixel just left of P sees behind
// the chair. At the first opening the chair should occlude THAT point.
inline void uncover(const World& w,const Camera& first,const Camera& middle,double z) {
    constexpr double x=925.5,y=421.5;
    const auto back=pointHit(w,middle,x,y);
    const auto q=middle.eye+middle.ray(x,y)*back.depth;
    const auto old=project(first,q);
    const auto front=pointHit(w,first,old.x,old.y);
    const double motion=x-old.x,expected=6*z/back.depth;
    std::cout<<"parallaxReveal background="<<back.face<<" atMiddleX="<<x
             <<" axial="<<back.depth<<" atFirstX="<<old.x<<" motion="<<motion
             <<" expected="<<expected<<" rigidError="<<6-motion
             <<" occluder="<<front.face<<" occluderAxial="<<front.depth
             <<" separation="<<old.z-front.depth<<std::endl;
    check(back.depth>z+.01&&motion>0&&motion<6&&std::abs(motion-expected)<1e-8&&
          std::abs(old.y-y)<1e-8&&std::abs(old.z-back.depth)<1e-8&&
          front.face!=back.face&&front.depth+.01<old.z,"unproved background reveal");
}
} // namespace camera_detail

inline void admit(const World& w,const pqbeam::time::Reader& src) {
    namespace d=camera_detail;
    const auto start=src.tick(0,0);
    const auto middle=glint::pose(w,0,-1);
    const auto first=parallax::pose(w,start,start);
    const auto p=glint::point(w.triangles.at(glint::face));
    const double z=dot(p-middle.eye,middle.forward);
    check(z>nearZ&&z<farZ&&d::bits(middle.eye,parallax::pose(w,src.tick(1,0),start).eye),
          "parallax middle eye drift");
    double error=0;
    int refused=0;
    for(int i=0;i<256;++i){
        const auto t=src.tick(i/128,i%128);
        const auto c=parallax::pose(w,t,start);
        check(c.cx==960&&d::optics(c,middle),"parallax sensor or orientation changed");
        const V target{920.5+i*3./64,421.5,z};
        error=std::max(error,peak(d::project(c,p)-target));
        if(i>=64){
            const auto base=src.tick(0,i%64);
            check(d::sensorKey(sweep::pose(w,base,start),sweep::pose(w,t,start))&&
                  !d::sensorKey(parallax::pose(w,base,start),c),"parallax sensor-key control");
            ++refused;
        }
    }
    std::cout<<"parallaxMotion ticks=256 projectedError="<<error
             <<" baselineMetres="<<std::sqrt(dot2(first.eye-middle.eye))
             <<" sensorAccepted="<<refused<<" movingRefused="<<refused<<std::endl;
    check(error<1e-9&&refused==192,"parallax trajectory drift");

    std::array<d::Witness,2> opening{};
    for(int f=0;f<2;++f)for(int j:{0,11,127}){
        const auto sample=d::inspect(w,src.tick(f,j),start);
        if(!j)opening[f]=sample;
    }
    // Attempt the old six-pixel correspondence only as a negative
    // control. No shifted information is used to render either frame.
    int id=0,depth=0;
    for(int i=0;i<12;++i){
        const auto a=opening[0].lanes[i],b=opening[1].lanes[i];
        if(a.face!=b.face)++id;
        else depth+=!d::bits(a.depth,b.depth);
    }
    const double delta=opening[1].width-opening[0].width;
    std::cout<<"parallaxNoReuse shift=6 lanes=12 changedID="<<id
             <<" sameIDChangedDepth="<<depth<<" railAreaDelta="<<delta<<std::endl;
    check(id+depth>0&&std::abs(delta)>1e-6,"missing integer-shift counterexample");
    d::uncover(w,first,middle,z);
}
} // namespace room::parallax
