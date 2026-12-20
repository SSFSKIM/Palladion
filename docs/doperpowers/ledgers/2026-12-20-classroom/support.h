#pragma once
#include "room.h"

namespace room::support {
struct Cost {
    long boxes=0,candidates=0,eligible=0,kept=0,edges=0,projected=0,targetRows=0;
    long blockerRows=0,events=0,meshes=0,scanned=0;
    size_t peakScratch=0;
};
struct Point {double x,y;};
struct Rect {
    int l=1920,t=1080,r=0,b=0;
    void add(Point p,double pad){
        l=std::min(l,int(std::floor(p.x-pad)));t=std::min(t,int(std::floor(p.y-pad)));
        r=std::max(r,int(std::floor(p.x+pad))+1);b=std::max(b,int(std::floor(p.y+pad))+1);
    }
    void clamp(){
        l=std::max(0,l);t=std::max(0,t);r=std::min(r,1920);b=std::min(b,1080);
        check(r>l&&b>t&&(r-l)*(b-t)<=200000,"unexpected target ROI");
    }
    int width()const{return r-l;}
    int height()const{return b-t;}
    int size()const{return width()*height();}
    int key(int x,int y)const{return (y-t)*width()+x-l;}
    Pixel pixel(int i)const{return {l+i%width(),t+i/width()};}
};

struct Sweep {
    Camera a,b;
    double pad;
    explicit Sweep(int frame):a(frame),b(frame+1){
        auto u=[](int f){
            double t=std::clamp((f-30)/240.,0.,1.);
            return t*t*(3-2*t);
        };
        double du=u(frame+1)-u(frame);
        // Chord bound in authored dolly progress, not uniform time.
        // Each camera coordinate has |second derivative| <50; README.
        pad=50*du*du/8+1e-9;
    }
    double depth(const Camera& c,V p)const{return dot(c.forward,p-c.eye);}
    Point project(const Camera& c,V p,double& error)const{
        V q=p-c.eye;
        double z=dot(c.forward,q);
        check(z-pad>nearZ&&z+pad<farZ,"projection domain");
        double x=c.focal*dot(c.right,q)/z,y=-c.focal*dot(c.up,q)/z;
        // Relative to the projected chord point, not linear raster motion.
        // The absolute ratio may peak at a different end than min depth;
        // caller combines maxima over all vertices before dividing.
        error=std::max({error,std::abs(x),std::abs(y)});
        return {960+x,540+y};
    }
    double pixels(double ratio,double zmin)const{
        return (a.focal+ratio)*pad/(zmin-pad)+.004;
    }
};

// For each pixel row, take the full horizontal interval of a convex
// hull intersected with the padded strip. Its extrema are vertices
// or edge/wall intersections. Testing all chords avoids sorting a hull.
template<size_t N,class Add>
inline void raster(const Rect& rect,const std::array<Point,N>& pts,double pad,Add add){
    double top=1e30,bottom=-1e30;
    for(auto p:pts){top=std::min(top,p.y);bottom=std::max(bottom,p.y);}
    int first=std::max(rect.t,int(std::floor(top-pad)));
    int last=std::min(rect.b-1,int(std::floor(bottom+pad)));
    for(int y=first;y<=last;++y){
        double lo=y-pad,hi=y+1+pad,left=1e30,right=-1e30;
        auto take=[&](double x){left=std::min(left,x);right=std::max(right,x);};
        for(size_t i=0;i<N;++i){
            Point p=pts[i];
            if(lo<=p.y&&p.y<=hi)take(p.x);
            for(size_t j=0;j<i;++j){
                Point q=pts[j];
                for(double wall:{lo,hi})
                    if((p.y<wall&&q.y>wall)||(p.y>wall&&q.y<wall))
                        take(p.x+(q.x-p.x)*((wall-p.y)/(q.y-p.y)));
            }
        }
        if(left>right)continue;
        int l=std::max(rect.l,int(std::floor(left-pad)));
        int r=std::min(rect.r,int(std::floor(right+pad))+1);
        if(l<r)add(y,l,r);
    }
}

// All vertices of a retained face stay strictly between near and the
// closest possible eraser depth. Omitting a blocker is always legal.
// The opening rectangle query only reduces work, never admits a pixel.
inline std::map<int,std::vector<int>> blockers(const World& w,const Sweep& s,
                                               Rect roi,double nearestTarget,Cost& bill){
    const auto& c=s.a;
    std::array<V,4> wall{c.right+c.forward*((960-roi.l)/c.focal),
                         -c.right+c.forward*((roi.r-960)/c.focal),
                         -c.up+c.forward*((540-roi.t)/c.focal),
                         c.up+c.forward*((roi.b-540)/c.focal)};
    std::map<int,std::vector<int>> out;
    auto visit=[&](auto&& self,int i)->void{
        const Node& n=w.tree[i];
        ++bill.boxes;
        for(V v:wall){
            V p{v.x>0?n.box.hi.x:n.box.lo.x,v.y>0?n.box.hi.y:n.box.lo.y,
                v.z>0?n.box.hi.z:n.box.lo.z};
            if(dot(v,p-c.eye)<-1e-8)return;
        }
        if(n.right){self(self,i+1);self(self,n.right);return;}
        for(int j=n.begin;j<n.end;++j){
            ++bill.candidates;
            int id=w.indices[j];
            const auto& t=w.triangles[id];
            if(t.mesh==w.target)continue;
            bool ok=true;
            for(V p:{t.a,t.b,t.c}){
                double a=s.depth(c,p),b=s.depth(s.b,p);
                if(std::min(a,b)-s.pad<=nearZ||std::max(a,b)+s.pad>=nearestTarget)ok=false;
            }
            if(!ok)continue;
            ++bill.eligible;
            out[t.mesh].push_back(id);
        }
    };
    visit(visit,0);
    return out;
}

// Opening winding after snapping all vertices to 1/256 pixel. The
// homotopy from snapped to original edges lies INSIDE their danger
// bands. Exact integer crossing comparisons outside those bands.
struct Grid {std::int64_t x,y;};
inline Grid snap(Point p){
    check(std::abs(p.x)<3100000&&std::abs(p.y)<3100000,"winding coordinate bound");
    return {std::llround(p.x*256),std::llround(p.y*256)};
}
inline void winding(Rect rect,Point start,Point end,int n,std::vector<int>& diff,Cost& bill){
    Grid a=snap(start),b=snap(end);
    if(a.y>b.y){std::swap(a,b);n=-n;}
    if(a.y==b.y)return;
    for(int y=rect.t;y<rect.b;++y){
        const std::int64_t row=256*y+128;
        if(row<a.y||row>=b.y)continue;
        ++bill.events;
        auto dy=b.y-a.y;
        auto numerator=(a.x-128)*dy+(row-a.y)*(b.x-a.x);
        if(numerator<=0)continue;
        auto limit=(numerator+256*dy-1)/(256*dy);
        if(limit<=rect.l)continue;
        diff[rect.key(rect.l,y)]+=n;
        if(limit<rect.r)diff[rect.key(int(limit),y)]-=n;
    }
}

using Key=std::array<double,3>;
inline Key key(V p){return {p.x,p.y,p.z};}
inline V point(Key k){return {k[0],k[1],k[2]};}
using Boundary=std::map<std::pair<Key,Key>,int>;
inline void insert(Boundary& edges,V a,V b,V c){
    auto add=[&](Key l,Key r){
        if(l<r)++edges[{l,r}];
        else if(r<l)--edges[{r,l}];
    };
    add(key(a),key(b));add(key(b),key(c));add(key(c),key(a));
}

// This is an oriented chain, not a silhouette detector. A fold can
// lower its degree but cannot fake nonzero degree outside the union.
// Reverse faces for consistent positive projection at opening. Their
// chosen orientation stays fixed even if they turn through edge-on.
inline void exclude(const World& w,const Sweep& s,const std::vector<int>& ids,
                    Rect rect,std::vector<uint8_t>& live,Cost& bill){
    ++bill.meshes;
    Boundary edges;
    for(int id:ids){
        const auto& t=w.triangles[id];
        double side=dot(t.a-s.a.eye,cross(t.b-t.a,t.c-t.a));
        if(side==0)continue;
        ++bill.kept;
        if(side>0)insert(edges,t.a,t.b,t.c);
        else insert(edges,t.a,t.c,t.b);
    }
    std::vector<int> diff(rect.size()),danger(rect.size());
    bill.peakScratch=std::max(bill.peakScratch,
        edges.size()*sizeof(Boundary::value_type)+2*diff.size()*sizeof(int));
    for(const auto& [ends,n]:edges)if(n){
        ++bill.edges;
        V a=point(ends.first),b=point(ends.second);
        double ratio=0;
        std::array<Point,4> q{s.project(s.a,a,ratio),s.project(s.a,b,ratio),
                              s.project(s.b,a,ratio),s.project(s.b,b,ratio)};
        bill.projected+=4;
        auto z=std::min({s.depth(s.a,a),s.depth(s.a,b),s.depth(s.b,a),s.depth(s.b,b)});
        raster(rect,q,s.pixels(ratio,z),[&](int y,int l,int r){
            ++bill.blockerRows;
            ++danger[rect.key(l,y)];
            if(r<rect.r)--danger[rect.key(r,y)];
        });
        winding(rect,q[0],q[1],n,diff,bill);
    }
    for(int y=rect.t;y<rect.b;++y){
        int count=0,border=0;
        for(int x=rect.l;x<rect.r;++x){
            ++bill.scanned;
            int k=rect.key(x,y);
            count+=diff[k];border+=danger[k];
            check(border>=0,"negative edge mask");
            if(count!=0&&border==0)live[k]=0;
        }
    }
}

inline Frame bound(const World& w,int f){
    check(f>=0&&f<=90,"classroom sweep outside early dolly");
    Sweep s(f);
    Cost bill;
    Rect rect;
    struct Hull {std::array<Point,6> q;double pad;};
    std::vector<Hull> hulls;
    double front=farZ;
    for(int id:w.eraser){
        const auto& t=w.triangles[id];
        Hull h{};
        double z=farZ,ratio=0;
        int index=0;
        for(V p:{t.a,t.b,t.c})for(auto* camera:{&s.a,&s.b}){
            h.q[index++]=s.project(*camera,p,ratio);
            ++bill.projected;
            z=std::min(z,s.depth(*camera,p));
        }
        front=std::min(front,z-s.pad);
        h.pad=s.pixels(ratio,z);
        for(auto q:h.q)rect.add(q,h.pad);
        hulls.push_back(h);
    }
    rect.clamp();
    std::vector<int> delta(rect.size());
    for(auto& h:hulls)raster(rect,h.q,h.pad,[&](int y,int l,int r){
        ++bill.targetRows;
        ++delta[rect.key(l,y)];
        if(r<rect.r)--delta[rect.key(r,y)];
    });
    Frame out{f,{},{}};
    std::vector<uint8_t> live(rect.size());
    for(int y=rect.t;y<rect.b;++y){
        int sum=0;
        for(int x=rect.l;x<rect.r;++x){
            int k=rect.key(x,y);
            sum+=delta[k];
            if(sum>0){live[k]=1;out.footprint.emplace(x,y);}
        }
    }
    auto groups=blockers(w,s,rect,front,bill);
    for(auto& [mesh,ids]:groups){
        exclude(w,s,ids,rect,live,bill);
        if(std::none_of(live.begin(),live.end(),[](auto v){return v!=0;}))break;
    }
    for(int i=0;i<rect.size();++i)if(live[i])out.possible.insert(rect.pixel(i));
    size_t payload=hulls.capacity()*sizeof(Hull)+rect.size()*(sizeof(int)+sizeof(uint8_t))
        +bill.peakScratch+(out.possible.size()+out.footprint.size())*sizeof(Pixel);
    for(const auto& group:groups)payload+=sizeof(int)*group.second.capacity();
    std::cout<<"bound f="<<f<<" rect="<<rect.l<<","<<rect.t<<","<<rect.r<<","<<rect.b
             <<" area="<<rect.size()<<" footprint="<<out.footprint.size()
             <<" hidden="<<out.footprint.size()-out.possible.size()<<" possible="<<out.possible.size()
             <<" eps="<<s.pad<<" targetRows="<<bill.targetRows<<" boxes="<<bill.boxes
             <<" leafTests="<<bill.candidates<<" eligible="<<bill.eligible<<" used="<<bill.kept
             <<" meshes="<<bill.meshes<<" boundaryEdges="<<bill.edges<<" projections="<<bill.projected
             <<" boundaryRows="<<bill.blockerRows<<" windingEvents="<<bill.events
             <<" cellsScanned="<<bill.scanned<<" scratchPayload="<<payload<<'\n';
    return out;
}

inline void controls(){
    Rect rect{0,0,6,6};
    // A thin moving edge. Both endpoint segments miss the middle
    // sample; the swept hull must cover the intermediate strip.
    std::array<Point,4> sweep{{{.2,.1},{.2,2.2},{5.2,3.1},{5.2,5.2}}};
    bool middle=false,corner=false;
    raster(rect,sweep,.004,[&](int y,int l,int r){
        middle|=y==2&&l<=2&&r>2;
        corner|=y==0&&r>5;
    });
    check(middle&&!corner,"swept strip omitted interior or kept whole box");
    Boundary edges;
    V a{1,1,0},b{5,1,0},c{5,5,0},d{1,5,0};
    insert(edges,a,b,c);insert(edges,a,c,d);
    check(edges.at({key(a),key(c)})==0,"interior diagonal not cancelled");
    std::vector<int> diff(rect.size());
    Cost bill;
    for(const auto& [ends,count]:edges)if(count){
        V l=point(ends.first),r=point(ends.second);
        winding(rect,{l.x,l.y},{r.x,r.y},count,diff,bill);
    }
    for(int y=0;y<6;++y){
        int n=0;
        for(int x=0;x<6;++x){
            n+=diff[rect.key(x,y)];
            check(n==int(x>=1&&x<5&&y>=1&&y<5),"opening winding control");
        }
    }
}
} // namespace room::support
