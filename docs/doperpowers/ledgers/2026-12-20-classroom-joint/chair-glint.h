#pragma once
// Opt-in private CPU study after directpath.h. Camera frozen in CHAIR-GLINT.md.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli, CC BY 3.0.
// Keep the conversion's LICENSE.txt and the AgX notice with the inputs.
namespace room::glint {
namespace md=motion_detail;
constexpr Pixel anchor{926,421},second{926,398};
constexpr int face=45550,mate=45551;
inline bool rail(int id){return id==face||id==mate;}
inline bool around(Pixel p){
    return std::abs(p.first-anchor.first)<=1&&std::abs(p.second-anchor.second)<=1;
}
inline V point(const Triangle& t){return .50*t.a+.05*t.b+.45*t.c;}
inline V normal(const Triangle& t){
    return normalize(lighting::f32(normalize(cross(t.b-t.a,t.c-t.a))));
}
inline Camera pose(const World& w,int f,int j){
    Camera c=j<0?Camera(59+f):beam_trial::pose(f,j);
    const auto& t=w.triangles.at(face);
    V n=normal(t),l=lighting::rig().sun;
    V d=-normalize(n*(2*dot(n,l))-l);
    c.eye=point(t)-d*.53;
    double x=(anchor.first+.5-960)/c.focal,y=(540-anchor.second-.5)/c.focal;
    double h=std::hypot(1.,x),q=y/h,g=std::hypot(1.,q);
    V side=normalize(cross(d,t.b-t.c)),u=cross(side,d),axis=(d-u*q)/g;
    c.up=(u+d*q)/g;
    c.right=(side+axis*x)/h;
    c.forward=(axis-side*x)/h;
    return c;
}

// Conservative axial bounds over the entire pixel, not a depth guess at
// a possibly occluded centroid. Reciprocal plane depth is affine; when
// its range spans zero, leave the upper bound at farZ.
struct Range {double lo,hi;};
inline Range bounds(const World& w,const Camera& c,Pixel p,int id){
    if(id<0)return {farZ,farZ}; // sky, identified separately in the output
    const auto& t=w.triangles.at(id);
    V n=cross(t.b-t.a,t.c-t.a);
    double den=dot(n,t.a-c.eye);
    if(den==0)return {nearZ,farZ};
    double low=1/nearZ,high=1/farZ;
    for(int x:{0,1})for(int y:{0,1}){
        double d=dot(n,c.ray(p.first+x,p.second+y))/den;
        low=std::min(low,d);high=std::max(high,d);
    }
    return {1/high,low>0?std::min(farZ,1/low):farZ};
}
inline bool deeper(const World& w,const Camera& c,Pixel p,int id){
    if(rail(id)||id<0)return false;
    double back=std::max(bounds(w,c,p,face).hi,bounds(w,c,p,mate).hi);
    return bounds(w,c,p,id).lo>back+.01;
}

inline void admit(const World& w){
    using std::cout;
    const auto& t=w.triangles.at(face);
    check(t.mesh==27&&w.triangles.at(mate).mesh==27&&w.meshes.at(27).name=="ChairFrame"&&
          w.meshes.at(27).material=="ChairFrameBSDF"&&
          peak(t.a-V{-2.133441,3.014534,.779879})<1e-12&&
          peak(t.b-V{-2.145978,3.009369,.779337})<1e-12&&
          peak(t.c-V{-2.145978,3.074902,.045719})<1e-12,"wrong chair source");

    Set keys{second};
    for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)
        keys.emplace(anchor.first+x,anchor.second+y);
    md::Window win(keys);
    Camera fixed=pose(w,0,-1);
    for(int f=0;f<2;++f){
        Camera c=pose(w,f,-1);
        for(int j=-1;j<8;++j){
            auto k=pose(w,f,j);
            check(k.focal==fixed.focal&&peak(k.eye-fixed.eye)==0&&peak(k.right-fixed.right)==0&&
                  peak(k.forward-fixed.forward)==0&&peak(k.up-fixed.up)==0,"glint camera moved");
        }
        // First compare actual nearest ray and independent projected
        // depth, before any material evaluation or Screen-conditioned fit.
        RayBill rays;
        ink::Oracle oracle;
        auto bins=win.project(w,c,oracle.geometry);
        auto center=std::find(win.sites.begin(),win.sites.end(),anchor)-win.sites.begin();
        V ray=md::rayAt(c,anchor,{.5,.5});
        Hit hit=nearest(w,c,ray,rays),alt=md::projected(bins.at(center),{.5,.5});
        double expected=.53/std::sqrt(dot2(ray)),miss=peak(c.eye+ray*hit.depth-point(t));
        cout<<"glintCenter open="<<59+f<<" face="<<hit.face<<" axial="<<hit.depth
            <<" projected="<<alt.face<<":"<<alt.depth<<" expected="<<expected
            <<" miss="<<miss<<std::endl;
        check(hit.face==face&&alt.face==face&&miss<1e-9&&std::abs(hit.depth-expected)<1e-9&&
              std::abs(alt.depth-expected)<1e-9,"glint occluded or misaligned at open");
        V n=normal(t),v=-normalize(ray),l=lighting::rig().sun;
        LightBill bill;
        V rgb=radiance(w,c,hit.face,ray,bill).base;
        cout<<"glintLight open="<<59+f<<" nl="<<dot(n,l)<<" nv="<<dot(n,v)
            <<" nh="<<dot(n,normalize(v+l))<<" preAgX="<<rgb.x<<","<<rgb.y<<","<<rgb.z
            <<std::endl;
        check(bill.lit==1&&bill.metal==1&&dot(n,v)>.01&&dot(n,v)<.013&&
              dot(n,normalize(v+l))>.99999,"glint missed lit grazing metal");

        picks::Bill picks;
        auto lanes=picks.solve(w,c,win.sites); // includes bitwise nearest comparison
        joint::Ranked ranked;
        auto cuts=ranked.solve(w,c,win.sites,std::vector<md::Line>(keys.size(),{0,0,-1}));
        for(size_t i=0;i<win.sites.size();++i){
            Pixel p=win.sites[i];
            auto pieces=md::square();
            for(const auto& s:bins[i])md::insert(pieces,s,oracle.geometry);
            ink::Side side;
            for(const auto& piece:pieces)oracle.integrate(w,c,p,piece.face,piece.polygon,side);
            check(std::abs(side.mass-1)<1e-9,"glint open area loss");
            oracle.compare(side.faces,cuts[i].whole);
            cout<<"glintOpen open="<<59+f<<" xy="<<p.first<<","<<p.second<<" lanes=";
            for(int k=0;k<4;++k){
                auto a=lanes[i][k],b=md::projected(bins[i],md::lanes[k]);
                cout<<a.face<<":"<<a.depth<<";";
                check(a.face==b.face&&std::abs(a.depth-b.depth)<1e-8,"glint lane disagreement");
            }
            double farMass=0;
            cout<<" faceAreaDepthRange=";
            for(auto& [id,r]:side.faces){
                auto z=bounds(w,c,p,id);
                cout<<id<<":"<<r.mass<<":"<<z.lo<<":"<<z.hi<<";";
                if(deeper(w,c,p,id))farMass+=r.mass;
            }
            double first=side.faces[face].mass,both=first+side.faces[mate].mass;
            cout<<" face45550="<<first<<" rail="<<both<<" farther="<<farMass<<std::endl;
            if(p==anchor)check(first>md::eps&&both<1-md::eps&&farMass>md::eps,
                               "no partial glint against a distinct deeper surface");
        }
        cout<<"glintAdmission open="<<59+f<<" picks="<<picks.matched<<" sites="<<oracle.checked
            <<" ownerL1="<<oracle.ownerError<<" firstL1="<<oracle.momentError<<std::endl;
    }
}
} // namespace room::glint
