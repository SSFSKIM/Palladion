#pragma once
// W-3d, mesh only, width 320, f31. Include after mixed::{Pixel,Set}.
namespace mixed::prefix {
using curved::insist;
inline bool full(const Camera&,Pixel);

// Audit only, after decisions. Real opening rays in the same pixel:
// the opaque endpoint is the sphere in BOTH cases; the prefix changes.
inline void negative(const Camera& c){
    Pixel p{190,127};
    insist(!full(c,p),"partial wave admitted as a uniform prefix");
    vector<Face> faces;
    c.collect(p.first,p.second,faces);
    for(int k:{0,3}){
        auto offset=ballLight::lanes[k];
        V v=c.ray(p.first+offset[0],p.second+offset[1]);
        Stack hits;
        stackAt(faces,v,true,hits);
        int layers=0,opaque=0;
        double depth=0;
        for(const auto& h:hits){
            if(faces[h.at].draw->m.opacity==1){opaque=h.draw;depth=h.z;break;}
            insist(h.draw==6,"unexpected layer in partial control");
            ++layers;
        }
        insist(opaque==5&&layers==(k==0?1:0),"lost mixed prefix on sphere");
        V entry=c.eye+v*((3-c.eye.y)/v.y);
        cout<<"partialPrefix f=31 x=190 y=127 lane="<<k<<" atY3="<<entry.x<<","<<entry.z
            <<" first="<<hits.front().draw<<" firstDepth="<<hits.front().z
            <<" layers="<<layers<<" sphereDepth="<<depth<<'\n';
    }
}

// Let c,s = cos,sin of the orbit, d=sqrt(60.25), F=focal and
// U=7.5F-2(y-90), r=d(x-160)/U. At world ordinate Y the ray has
// X = Y c/s - (7.5s-Y) r/[s(s-rc)]
// Z = 3.2 - (7.5s-Y) (2F+7.5(y-90))/[U(s-rc)].
// Enclose the entire square and shutter, not just the four lanes.
inline bool full(const Camera& opening,Pixel p){
    const auto [x,y]=p;
    if(x<189||x>191||y<121||y>129)return false;
    constexpr double s0=.989,s1=.991,c0=.134,c1=.148; // 81.5 to 82.25 degrees
    const double f=opening.focal,v=y-90,d=sqrt(60.25);
    const double u0=7.5*f-2*(v+1),u1=u0+2;
    const double r0=d*(x-160)/u1,r1=d*(x+1-160)/u0;
    const double b0=s0-r1*c1,b1=s1-r0*c0;
    if(!(u0>0&&b0>0&&r0>0))return false;
    auto left=[&](double Y){return Y*c0/s1-(7.5*s1-Y)*r1/(s0*b0)-1e-7;};
    auto right=[&](double Y){return Y*c1/s0-(7.5*s0-Y)*r0/(s1*b1)+1e-7;};
    const double rise0=(2*f+7.5*v)/(u1*b1),rise1=(2*f+7.5*(v+1))/(u0*b0);
    auto high=[&](double Y){return 3.2-(7.5*s0-Y)*rise0+1e-7;};
    const double entry=3.2-(7.5*s1-3)*rise1-1e-7;
    const double x3=left(3);
    // One extra grid pitch in X encloses both outer-row vertices;
    // .211 bounds |cos(4.5)|. Includes float mesh narrowing.
    const double roof=1.200001+.35*.211*1.5*(6./512-x3);
    bool domain=left(1.15)>-.95&&right(3)<-.05&&
                high(1.15)<.849&&high(2.27)<1.199&&rise0>0;
    bool ok=domain&&entry>roof;
    cout<<"prefix f=31 p="<<x<<","<<y<<" minX="<<left(1.15)
        <<" maxX="<<right(3)<<" entryMinZ="<<entry<<" entryMaxSheet="<<roof
        <<" exitMaxZ="<<high(2.27)<<" belowMaxZ="<<high(1.15)<<" full="<<ok<<'\n';
    return ok;
}

// X and Z increase with Y. In the domain above:
// * On 2.27..3 the mesh height decreases along increasing Y. Both
//   partials are negative on the surrounding grid (one pitch extra),
//   hence also on each grid triangle by its two axis-aligned edges.
//   Thus the bracket gives exactly one intersection. On 1.15..2.27
//   H>=1.199, below 1.15 Z is below even the global mesh minimum.
// * For Y>=2.27 only draws 3,5,6 can intervene: all other non-floor
//   draws have Y<=max(2.201,1.601*sqrt(2),1.851,2.101). The green
//   bar ends at Z=.04. The ball has Y>2.27 and .5<Z<1.17; every
//   possible hit lies strictly below H there, hence after the wave.
//   Nothing is assumed about the ordered stack outside the ball.
} // namespace mixed::prefix

namespace mixed {
inline Set certify(const World& world,const Set& sites){
    Camera c(world,320,31);
    curved::insist(c.poses.size()==13&&c.focal>247&&c.focal<248&&
                   c.poses[5].d->faces.size()==524288&&c.poses[4].d->faces.size()==9024,
                   "mixed prefix fixture");
    Set pass;
    for(auto p:sites)if(prefix::full(c,p))pass.insert(p);
    curved::insist(pass.count({190,122}),"lost full-wave witness");
    prefix::negative(c);
    ballLight::negative(world,31,190,122);
    cout<<"prefixSummary queries="<<sites.size()<<" pass="<<pass.size()
        <<" declined="<<sites.size()-pass.size()<<'\n';
    return pass;
}
} // namespace mixed
