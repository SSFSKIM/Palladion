#pragma once
// Include after sphere_base.inc and transfer::{P,Pixel,Ring}.
// Private 320-wide f31/32 mesh fixture ONLY. See PREFIX.md for the
// union-domain proof. All P are LOCAL, with square [0,1]^2.
namespace transfer {
struct GateBill {
    long queries=0,dry=0,full=0,partial=0,corners=0,segments=0,planes=0;
    long distances=0,crossings=0,pieces=0,vertices=0;
    int maxStrips=0,maxVertices=0;
    bool checked=false;
    void print()const{
        curved::insist(queries==dry+full+partial,"wet accounting");
        cout<<"gate queries="<<queries<<" dry="<<dry<<" full="<<full<<" partial="<<partial
            <<" cornerTests="<<corners<<" segmentReads="<<segments
            <<" splitStrips="<<segments-corners<<" maxStrips="<<maxStrips
            <<" clipPlanes="<<planes<<" distances="<<distances<<" intersections="<<crossings
            <<" splitPieces="<<pieces<<" splitVertices="<<vertices
            <<" maxRing="<<maxVertices<<" control="<<checked<<'\n';
    }
};

namespace outerRow {
using curved::insist;
inline vector<Ring> regions(const Camera&,Pixel,GateBill&);

// Control only. Actual orders at opening from 06e979b20: (190,127)
// lanes 0 and 3 both end at the sphere, with and without the wave.
// No contribution to discovery, selection, scores or candidate bill.
inline void control(const Camera& c){
    GateBill audit;
    auto parts=regions(c,{190,127},audit);
    for(int k:{0,3}){
        auto xy=ballLight::lanes[k];
        P lane{xy[0],xy[1]};
        int count=0;
        for(const auto& ring:parts){
            P prev=ring.back();
            bool inside=true;
            for(auto v:ring){
                if(curved::det(v-prev,lane-prev)<-1e-12)inside=false;
                prev=v;
            }
            count+=inside;
        }
        insist(count==(k==0?1:0),"wrong partial wave at f31 opening");
    }
    auto centre=regions(c,{190,122},audit);
    insist(audit.partial==1&&audit.full==1&&centre.size()==1,"lost opening prefix controls");
    cout<<"gateControl f=31 partial=190,127 lanes0/3=1/0 pieces="<<parts.size()
        <<" full=190,122\n";
}

// At Y=3 the homogeneous coordinates of the ray point are affine
// functions of the pixel-local offset. The common denominator is positive.
struct Form {
    double a,b,c;
    double operator()(P p)const{return a+p.x*b+p.y*c;}
    Form operator*(double s)const{return {a*s,b*s,c*s};}
    Form operator+(Form t)const{return {a+t.a,b+t.b,c+t.c};}
    Form operator-(Form t)const{return {a-t.a,b-t.b,c-t.c};}
};
struct Entry {
    Form x,z,w;
    Entry(const Camera& c,Pixel p){
        const double h=c.eye.y-3;
        V r=c.ray(p.first,p.second),dx=c.right/c.focal,dy=c.up*(-1/c.focal);
        w={-r.y,-dx.y,-dy.y};
        x=w*c.eye.x+Form{r.x,dx.x,dy.x}*h;
        z=w*c.eye.z+Form{r.z,dx.z,dy.z}*h;
    }
};

inline Ring cut(const Ring& in,Form wall,GateBill& bill){
    Ring out;
    if(in.empty())return out;
    ++bill.planes;
    bill.distances+=long(in.size())+1;
    out.reserve(in.size()+1);
    P a=in.back();
    double u=wall(a);
    for(P b:in){
        double v=wall(b);
        if((u>0&&v<0)||(u<0&&v>0)){
            out.push_back(a+(b-a)*(u/(u-v)));
            ++bill.crossings;
        }
        if(v>=0)out.push_back(b);
        a=b;u=v;
    }
    return out;
}

inline vector<Ring> regions(const Camera& c,Pixel p,GateBill& bill){
    auto [x,y]=p;
    insist(c.width==320&&c.height==180&&c.poses.size()==13&&
           c.eye.x>.81&&c.eye.x<1.11&&c.eye.y>7.41&&
           x>=165&&x<=206&&y>=116&&y<=156,"outer row outside fixture");
    const Draw& mesh=*c.poses[5].d;
    insist(mesh.id==6&&mesh.verts.size()==513*513,"outer row mesh");
    ++bill.queries;
    const Entry e(c,p);
    constexpr double step=6./512;
    auto index=[&](P q){
        ++bill.corners;
        insist(e.w(q)>0,"outer row behind camera");
        int i=int(floor((e.x(q)/e.w(q)+3)/step));
        insist(i>=0&&i<512,"outer row range");
        return i;
    };
    auto above=[&](int i){
        ++bill.segments;
        auto a=mesh.verts[512*513+i].p,b=mesh.verts[512*513+i+1].p;
        insist(a.y==3&&b.y==3&&a.x==-3+i*step&&b.x==a.x+step&&a.z>b.z,
               "lost decreasing mesh row");
        return e.z-e.w*a.z-(e.x-e.w*a.x)*((b.z-a.z)/step);
    };

    // X and Z decrease right/down; the mesh height decreases with X.
    // Thus the upper left maximizes the gap and the lower right minimizes it.
    // Boundary ties have zero area; the discrete lane convention is separate.
    int hi=index({0,0});
    if(above(hi)({0,0})<=0){++bill.dry;return {};}
    int lo=index({1,1});
    static const Ring square{{0,0},{1,0},{1,1},{0,1}};
    if(above(lo)({1,1})>=0){++bill.full;return {square};}

    ++bill.partial;
    insist(lo<=hi&&hi-lo<=2,"outer row span");
    bill.maxStrips=max(bill.maxStrips,hi-lo+1);
    vector<Ring> out;
    for(int i=lo;i<=hi;++i){
        double left=-3+i*step;
        Ring r=cut(square,e.x-e.w*left,bill);
        r=cut(r,e.w*(left+step)-e.x,bill);
        r=cut(r,above(i),bill);
        if(r.size()<3)continue;
        double twice=0;
        for(size_t j=2;j<r.size();++j)twice+=curved::det(r[j-1]-r[0],r[j]-r[0]);
        insist(twice>=-1e-14&&r.size()<=7,"bad wet strip");
        if(twice<=0)continue;
        bill.maxVertices=max(bill.maxVertices,int(r.size()));
        bill.vertices+=long(r.size());
        ++bill.pieces;
        out.push_back(std::move(r));
    }
    insist(!out.empty(),"partial wet region vanished");
    return out;
}
} // namespace outerRow

inline vector<Ring> wet(const Camera& c,Pixel p,GateBill& bill){
    if(!bill.checked&&abs(c.eye.x-camera_eye(31./60.).x)<1e-9){
        outerRow::control(c);
        bill.checked=true;
    }
    return outerRow::regions(c,p,bill);
}
} // namespace transfer
