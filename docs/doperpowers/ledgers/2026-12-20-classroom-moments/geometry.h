#pragma once
// Private CPU study, NovaZeeke's Japanese Classroom via Benedikt Bitterli,
// CC BY 3.0. Keep the staged geometry with its original LICENSE.txt.
// Include after room.h and motion.h. No projection/partition oracle here.
namespace room::moments {
struct Part {
    int face;
    double mass;
    motion_detail::P center;
    bool hidden=false; // audit only; never use this to admit a face
};
using Parts=std::vector<Part>;

struct Geometry {
    long pixels=0,boxes=0,planes=0,leaves=0,built=0,accepted=0;
    long orders=0,pairs=0,tests=0,vertices=0,cuts=0,discarded=0,pieces=0;
    long peakFaces=0,peakPieces=0,peakCorners=0,peakFaceBytes=0;
    long capacity=0,ambiguous=0,invalid=0,overFour=0,parts=0;
    long auditFaces=0,hidden=0;
    double tiny=0,loss=0,hiddenMass=0;
    void print()const{
        std::cout<<"momentGeometry pixels="<<pixels<<" boxes="<<boxes<<" planeTests="<<planes
                 <<" leafTests="<<leaves<<" built="<<built<<" accepted="<<accepted
                 <<" sortComparisons="<<orders<<" facePairs="<<pairs<<" polygonTests="<<tests<<" vertexTests="<<vertices
                 <<" splits="<<cuts<<" discarded="<<discarded<<" tiny="<<tiny
                 <<" pieces="<<pieces<<" maxFaces="<<peakFaces<<" maxPieces="<<peakPieces
                 <<" maxCorners="<<peakCorners<<" peakFacePayload="<<peakFaceBytes
                 <<" capacity="<<capacity<<" ambiguous="<<ambiguous<<" invalid="<<invalid
                 <<" maxLoss="<<loss<<" overFour="<<overFour<<" parts="<<parts<<'\n';
        std::cout<<"momentCenterAudit faceTests="<<auditFaces<<" hidden="<<hidden
                 <<" hiddenMass="<<hiddenMass<<'\n';
    }
};

namespace cone {
using XY=motion_detail::P;
using Ring=std::vector<XY>;
using Pieces=std::vector<Ring>;
struct Form {
    double x=0,y=0,c=0;
    double at(XY p)const{return x*p.x+y*p.y+c;}
    Form operator-(Form f)const{return {x-f.x,y-f.y,c-f.c};}
    double low()const{return c+std::min(0.,x)+std::min(0.,y);}
    double high()const{return c+std::max(0.,x)+std::max(0.,y);}
};
struct Face {
    int id=-1; // default is sky
    Form depth{}; // reciprocal axial depth
    std::array<Form,5> wall{};
    int n=0;
    Ring start{{0,0},{1,0},{1,1},{0,1}};
};
using Faces=std::vector<Face>;

struct Sum {
    double area=0,x=0,y=0;
    void add(const Ring& r){
        // Signed area and first moments; translate for narrow slivers.
        XY o=r.front();
        for(size_t i=2;i<r.size();++i){
            XY u=r[i-1]-o,v=r[i]-o;
            double a=(u.x*v.y-u.y*v.x)*.5;
            area+=a;
            x+=a*(o.x+(u.x+v.x)/3);
            y+=a*(o.y+(u.y+v.y)/3);
        }
    }
};
inline bool positive(const Ring& p,Geometry& g){
    if(p.size()<3)return false;
    Sum m;m.add(p);
    if(m.area>1e-14)return true;
    ++g.discarded;g.tiny+=std::abs(m.area);
    return false;
}

// Partition exactly once per line. Whole polygons pass through without
// cutting. The zero line belongs to 'in' only, never to both areas.
inline void split(Ring& in,Form f,Ring& out,Geometry& g){
    ++g.tests;
    g.vertices+=long(in.size());
    g.peakCorners=std::max(g.peakCorners,long(in.size()));
    double lo=1e300,hi=-1e300;
    for(auto p:in){
        double h=f.at(p);
        lo=std::min(lo,h);hi=std::max(hi,h);
    }
    if(lo>=0)return;
    if(hi<=0){out.swap(in);return;}
    ++g.cuts;
    Ring yes;
    XY p=in.back();double a=f.at(p);
    g.vertices+=long(in.size())+1;
    for(auto q:in){
        double b=f.at(q);
        if((a>0&&b<0)||(a<0&&b>0)){
            XY at=p+(q-p)*(a/(a-b));
            yes.push_back(at);out.push_back(at);
        }
        if(b>=0)yes.push_back(q);
        if(b<=0)out.push_back(q);
        p=q;a=b;
    }
    in.swap(yes);
}

// Clip the initiating face to the pixel once; use its nonredundant
// half-spaces (not its fragments) whenever it competes with another.
inline bool aperture(Face& f,Form w,Geometry& g){
    if(w.low()>=0)return true;
    if(w.high()<=0)return false;
    f.wall.at(f.n++)=w;
    Ring outside;
    split(f.start,w,outside,g);
    return positive(f.start,g);
}

struct Cone {
    V origin,dx,dy;
    std::array<V,4> side;
    Cone(const Camera& c,Pixel p){
        origin=c.ray(p.first,p.second);
        dx=c.right/c.focal;dy=-c.up/c.focal;
        side={c.right+c.forward*((c.cx-p.first)/c.focal),
              -c.right+c.forward*((p.first+1-c.cx)/c.focal),
              -c.up+c.forward*((540-p.second)/c.focal),
              c.up+c.forward*((p.second+1-540)/c.focal)};
    }
    Form line(V n)const{return {dot(dx,n),dot(dy,n),dot(origin,n)};}
    bool overlaps(const Box& b,V eye,Geometry& g)const{
        ++g.boxes;
        for(V n:side){
            ++g.planes;
            V tip{n.x>0?b.hi.x:b.lo.x,n.y>0?b.hi.y:b.lo.y,n.z>0?b.hi.z:b.lo.z};
            if(dot(n,tip-eye)<-1e-9)return false;
        }
        return true;
    }
    // World ray = origin + dx*u + dy*v. Three edge-plane inequalities
    // and two reciprocal-depth inequalities avoid dividing vertices by z.
    bool build(const Triangle& t,int id,V eye,Face& face,Geometry& g)const{
        V n=cross(t.b-t.a,t.c-t.a);
        double d=dot(t.a-eye,n);
        if(d==0||dot2(n)==0)return false;
        ++g.built;
        face.id=id;
        face.depth=line(n/d);
        auto edge=[&](V a,V b){
            return aperture(face,line(cross(a-eye,b-a)*(d>0?1.:-1.)),g);
        };
        return edge(t.a,t.b)&&edge(t.b,t.c)&&edge(t.c,t.a)&&
               aperture(face,face.depth-Form{0,0,1/farZ},g)&&
               aperture(face,Form{0,0,1/nearZ}-face.depth,g);
    }
};

// For each subject independently subtract the union of nearer masks.
// On a surviving fragment carve out (competitor aperture AND closer).
// Each piece outside the first violated inequality survives this mask;
// no sorting of overlapping planes or nearest-owner cell insertion.
inline bool subtract(Pieces& live,const Face& subject,const Face& other,Geometry& g){
    ++g.pairs;
    Form z=other.depth-subject.depth;
    bool tie=z.x==0&&z.y==0&&z.c==0;
    if(tie?other.id>subject.id:z.high()<=0)return true;
    bool close=!tie&&std::max(std::abs(z.high()),std::abs(z.low()))<1e-11;
    Pieces next;
    for(auto& cell:live){
        Ring inside=std::move(cell);
        // Skip a whole fragment as soon as one inequality excludes it.
        bool miss=false;
        for(int i=0;i<=other.n;++i){
            Form w=i==other.n?z:other.wall[i];
            if(w.low()>=0)continue;
            ++g.tests;
            bool any=false;
            for(XY p:inside){++g.vertices;if(w.at(p)>0){any=true;break;}}
            if(!any){miss=true;break;}
        }
        if(miss){
            next.push_back(std::move(inside));
            if(next.size()>128){++g.capacity;return false;}
            continue;
        }
        for(int i=0;i<=other.n&&!inside.empty();++i){
            Form w=i==other.n?z:other.wall[i];
            if(w.low()>=0)continue;
            Ring outside;
            split(inside,w,outside,g);
            if(positive(outside,g))next.push_back(std::move(outside));
            if(!positive(inside,g))inside.clear();
        }
        if(close&&!inside.empty()){
            Sum m;m.add(inside);
            if(m.area>1e-12){++g.ambiguous;return false;}
        }
        if(next.size()>128){++g.capacity;return false;}
    }
    live.swap(next);
    g.peakPieces=std::max(g.peakPieces,long(live.size()));
    return true;
}

// A centroid belongs to the convex source projection, not necessarily
// to a visible fragment. This check is not needed to shade that face.
inline bool behind(const Faces& faces,int id,XY p,Geometry& g){
    int closest=-1;
    double best=0;
    for(const Face& f:faces){
        if(f.id<0)continue;
        ++g.auditFaces;
        double z=f.depth.at(p);
        if(z<best||(z==best&&f.id>=closest))continue;
        int i=0;
        while(i<f.n&&f.wall[i].at(p)>=0)++i;
        if(i==f.n){best=z;closest=f.id;}
    }
    return closest!=id;
}

inline Parts measure(Faces& faces,Geometry& g){
    // Descending upper depth is only a work heuristic: every overlap
    // still uses its own affine comparison, including plane crossings.
    std::sort(faces.begin(),faces.end(),[&](const Face& a,const Face& b){
        ++g.orders;
        double x=a.depth.high(),y=b.depth.high();
        return x==y?a.id<b.id:x>y;
    });
    Parts result;
    double total=0,mx=0,my=0;
    for(const Face& f:faces){
        Pieces live{f.start};
        for(const Face& rival:faces){
            if(live.empty())break;
            if(rival.id<0||rival.id==f.id)continue;
            if(!subtract(live,f,rival,g))return {};
        }
        if(live.empty())continue;
        Sum sum;
        for(const auto& p:live)sum.add(p);
        g.pieces+=long(live.size());
        double a=sum.area;
        XY c{sum.x/a,sum.y/a};
        if(!(a>0&&a<=1+1e-10&&c.x>=0&&c.x<=1&&c.y>=0&&c.y<=1)){
            ++g.invalid;return {};
        }
        total+=a;mx+=sum.x;my+=sum.y;
        result.push_back({f.id,a,c});
    }
    double err=std::max({std::abs(total-1),std::abs(mx-.5),std::abs(my-.5)});
    g.loss=std::max(g.loss,err);
    if(!(err<1e-10)){++g.invalid;return {};}
    for(auto& r:result){
        r.hidden=behind(faces,r.face,r.center,g);
        if(r.hidden){++g.hidden;g.hiddenMass+=r.mass;}
    }
    g.overFour+=result.size()>4;
    g.parts+=long(result.size());
    return result;
}
} // namespace cone

inline Parts solve(const World& w,const Camera& c,Pixel pixel,Geometry& g){
    ++g.pixels;
    cone::Cone coneQuery(c,pixel);
    cone::Faces faces(1); // sky always competes
    auto query=[&](auto&& self,int index)->bool{
        const Node& node=w.tree[index];
        if(!coneQuery.overlaps(node.box,c.eye,g))return true;
        if(node.right)return self(self,index+1)&&self(self,node.right);
        for(int j=node.begin;j<node.end;++j){
            int id=w.indices[j];
            ++g.leaves;
            cone::Face f;
            if(!coneQuery.build(w.triangles[id],id,c.eye,f,g))continue;
            ++g.accepted;
            faces.push_back(std::move(f));
            if(faces.size()>129)return false;
        }
        return true;
    };
    bool ok=query(query,0);
    g.peakFaces=std::max(g.peakFaces,long(faces.size()-1));
    long bytes=long(faces.capacity()*sizeof(cone::Face));
    for(const auto& face:faces)bytes+=long(face.start.capacity()*sizeof(cone::XY));
    g.peakFaceBytes=std::max(g.peakFaceBytes,bytes);
    if(!ok){++g.capacity;return {};}
    return cone::measure(faces,g);
}

inline void geometryControls(){
    using namespace cone;
    Geometry g;
    auto near=[](double x,double y){check(std::abs(x-y)<1e-10,"moment control mismatch");};
    auto piece=[](const Parts& parts,int id)->Part{
        for(Part p:parts)if(p.face==id)return p;
        throw std::runtime_error("missing moment control face");
    };
    Face back,front;
    back.id=0;back.depth.c=.25;
    front.id=1;front.depth.c=.5;
    // Two disconnected strips of the back face. Their common centroid
    // is hidden. Affine shading integrates exactly; curvature does not.
    Face bar=front;
    check(aperture(bar,{1,0,-.25},g)&&aperture(bar,{-1,0,.75},g),"bar control");
    Faces islands{Face{},back,bar};
    auto parts=measure(islands,g);
    auto a=piece(parts,0),b=piece(parts,1);
    check(parts.size()==2&&a.hidden&&!b.hidden,"hidden moment control");
    near(a.mass,.5);near(a.center.x,.5);near(a.center.y,.5);near(b.mass,.5);
    near(a.mass*a.center.x,.25);
    double quadratic=a.mass*(a.center.x-.5)*(a.center.x-.5);
    near(quadratic,0);
    double exact=2*(.5*.5*.5-.25*.25*.25)/3;
    near(exact,7./96);
    // No aperture change; the order exchanges at x=.3.
    Face crossing=front;
    crossing.depth={.25,0,.175};
    Faces crossCase{Face{},back,crossing};
    auto win=piece(measure(crossCase,g),1);
    near(win.mass,.7);near(win.center.x,.65);
    Face tied=back;tied.id=2;
    Faces ties{tied,Face{},back};
    near(piece(measure(ties,g),0).mass,1);

    // At opening x<=0 all four ordered lanes miss. Keep those samples
    // and use exact masses for x<=2j/15 at the other seven R15 times.
    double wall=0;
    for(int j=1;j<8;++j){
        double h=2*j/15.;
        Face f=front;
        check(aperture(f,{-1,0,h},g),"moving wall control");
        Faces pair{Face{},back,f};
        auto stripe=piece(measure(pair,g),1);
        near(stripe.mass,h);near(stripe.center.x,h/2);
        wall+=2*stripe.mass/15;
    }
    near(wall,112./225);

    // Actual camera ray inequalities, reversed winding, one vertex
    // before near: 1/z=(2-1.5(x+y))/near, x+y in [2/3,1].
    Camera c(30);
    Cone rays(c,{960,540});
    auto at=[&](int x,int y,double z){return c.eye+c.ray(960+x,540+y)*z;};
    Triangle t{at(0,0,.5*nearZ),at(1,0,2*nearZ),at(0,1,2*nearZ),0};
    for(int i=0;i<2;++i){
        Face f;
        check(rays.build(t,0,c.eye,f,g),"near cut control");
        Faces clipped{Face{},f};
        auto cut=measure(clipped,g);
        near(piece(cut,0).mass,5./18);near(piece(cut,-1).mass,13./18);
        std::swap(t.b,t.c);
    }
    // Five actual visible IDs. Never silently truncate or merge to fit.
    Faces five{Face{}};
    for(int i=0;i<5;++i){
        Face f=front;f.id=i;
        check(aperture(f,{1,0,-i/5.},g)&&aperture(f,{-1,0,(i+1)/5.},g),"strip control");
        five.push_back(f);
    }
    check(measure(five,g).size()==5&&g.overFour==1,"lost over-budget case");
    std::cout<<"momentControls nearCut=both depthExchange=.3 wall="<<wall
             <<" hiddenBackMass="<<a.mass<<" nearestSubstituteLoss="<<a.mass
             <<" affine="<<a.mass*a.center.x<<" quadratic="<<quadratic
             <<" quadraticExact="<<exact<<" overFour="<<g.overFour<<'\n';
}
} // namespace room::moments
