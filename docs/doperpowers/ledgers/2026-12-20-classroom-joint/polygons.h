#pragma once
// Private CPU adapter. Include after sparse.h, film.h and interface.h.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli, CC BY 3.0.
// Preserve the full conversion and licence. No transmission cells,
// projected reference sheets, hit labels or oracle weights enter here.
#include "rank.h"

namespace room::boundary {
struct Cell {
    ink::Cut cut;
    Pieces pieces; // empty unless requested on a nonopaque step
    bool uniform=false; // sufficient full-owner certificate, not the final owner count
};

namespace polygon_detail {
namespace sd=room::joint::sparse_detail;
namespace co=room::moments::cone;
struct Cost {
    long requests=0,proved=0,single=0,source=0,turns=0,split=0,fans=0;
    long emitted=0,vertices=0,negative=0,flat=0,signDifferences=0,tiny=0,sky=0;
    long maxPieces=0,maxVertices=0,peakPolys=0;
    long double negativeMass=0,signMass=0;
};
// Use local differences, not shoelace about a remote origin.
inline long double turn(P a,P b,P c){
    long double x=a.x,y=a.y;
    return (b.x-x)*(c.y-y)-(b.y-y)*(c.x-x);
}
inline void square(Cell& cell,int id){
    cell.pieces={{id,{{0,0},{1,0},{1,1},{0,1}}}};
}

// Normal convex fragments pass directly, moving their existing vertex
// storage. Degenerate turns and repeated vertices can break a consumer
// which clips against every edge. In that case offer separate positive
// triangles in the same fan used by the canonical moment computation.
inline void emit(Pieces& out,int id,co::Ring& r,Cost& b){
    ++b.source;
    check(r.size()>=3,"missing visibility polygon");
    bool convex=true;
    for(size_t i=0;i<r.size()&&convex;++i){
        size_t j=(i+1)%r.size();
        for(size_t k=0;k<r.size();++k)if(k!=i&&k!=j){
            ++b.turns;
            if(!(turn(r[i],r[j],r[k])>0)){convex=false;break;}
        }
    }
    if(convex){
        out.push_back({id,std::move(r)});
        return;
    }
    ++b.split;
    for(size_t i=2;i<r.size();++i){
        ++b.fans;
        P a=r[0],v=r[i-1],w=r[i];
        long double t=turn(a,v,w);
        double d=motion_detail::cross2(v-a,w-a);
        if((d>0)!=(t>0)){
            ++b.signDifferences;
            b.signMass+=(std::abs(t)+std::abs(d))*.5L;
        }
        if(t>0)out.push_back({id,{a,v,w}});
        else if(t==0)++b.flat;
        else{
            ++b.negative;
            b.negativeMass-=t*.5L;
            check(t>=-2e-13L,"reversed visibility fragment");
        }
    }
}

// Retain the live rings *at* the existing per-face reduction, not in a
// shadow query. Hard steps have no one-line reduction. All other steps
// go straight through the original sparse_detail::collect.
inline void retain(const std::vector<sd::Raw>& raw,Cell& dst,sd::Stats& s,Cost& b){
    ++b.requests;++s.constant;
    int winner=sd::certify(raw,s);
    dst.uniform=winner!=-2;
    auto& result=dst.cut;
    if(dst.uniform){
        ++s.proof;++b.proved;
        sd::append(result.whole,winner,{1,.5,.5});
        square(dst,winner);
    }else{
        ++s.unknown;
        co::Faces faces(1); // sky, also subject to all nearer masks
        for(const auto& r:raw){
            co::Face f;
            if(!sd::aperture(r,f,s))continue;
            faces.push_back(std::move(f));
            check(faces.size()<=129,"polygon face capacity");
        }
        long bytes=long(faces.capacity()*sizeof(co::Face));
        for(auto& f:faces)bytes+=long(f.start.capacity()*sizeof(P));
        s.faceBytes=std::max(s.faceBytes,bytes);
        std::sort(faces.begin(),faces.end(),[&](const auto& a,const auto& b){
            ++s.clip.orders;
            double x=a.depth.high(),y=b.depth.high();
            return x==y?a.id<b.id:x>y;
        });
        co::Sum covered;
        for(auto& face:faces){
            co::Pieces live{face.start};
            for(const auto& rival:faces){
                if(live.empty())break;
                if(rival.id>=0&&rival.id!=face.id)sd::removeMask(live,face,rival,s);
            }
            if(live.empty())continue;
            s.clip.pieces+=long(live.size());
            co::Sum total;
            for(auto& ring:live){
                auto m=sd::moment(ring,s);
                sd::plus(total,m);
                if(m.area>0)emit(dst.pieces,face.id,ring,b);
            }
            sd::plus(covered,total);
            sd::append(result.whole,face.id,total);
            s.tiny+=total.area>0&&total.area<=1e-14;
            if(total.area>0)s.minOwner=std::min(s.minOwner,total.area);
        }
        s.maxLoss=std::max({s.maxLoss,std::abs(covered.area-1),
                            std::abs(covered.x-.5),std::abs(covered.y-.5)});
        check(!result.whole.empty()&&s.maxLoss<1e-9,"lost polygon coverage");
        if(result.whole.size()==1){
            ++s.single;
            square(dst,result.whole[0].face);
        }
    }
    // film::decode for a non-Line returns the constant clear line.
    result.out=result.whole;
    s.owners+=long(result.whole.size());s.out+=long(result.out.size());
    b.single+=result.whole.size()==1;
    b.emitted+=long(dst.pieces.size());
    b.maxPieces=std::max(b.maxPieces,long(dst.pieces.size()));
    check(!dst.pieces.empty(),"no positive visibility piece");
    for(const auto& piece:dst.pieces){
        b.vertices+=long(piece.polygon.size());b.sky+=piece.face<0;
        b.maxVertices=std::max(b.maxVertices,long(piece.polygon.size()));
    }
    for(auto& owner:result.whole)b.tiny+=owner.mass<=1e-14;
}

// Audit only: check exported moments by ID, including owners without
// any point hit. Never substitute these recomputed values for a cut.
struct Audit {
    long pieces=0,fans=0;
    long double areaL1=0,firstL1=0;
    void compare(const Cell& dst){
        std::map<int,std::array<long double,3>> delta;
        for(const auto& piece:dst.pieces){
            ++pieces;
            const auto& v=piece.polygon;
            auto& d=delta[piece.face];
            for(size_t i=2;i<v.size();++i){
                ++fans;
                auto a=v[0],b=v[i-1],c=v[i];
                long double m=turn(a,b,c)*.5L;
                check(m>0,"nonpositive exported fan");
                d[0]+=m;
                d[1]+=m*(static_cast<long double>(a.x)+b.x+c.x)/3;
                d[2]+=m*(static_cast<long double>(a.y)+b.y+c.y)/3;
            }
        }
        for(auto f:dst.cut.whole){
            auto& d=delta[f.face];
            check(d[0]>0,"dropped positive owner in polygon export");
            d[0]-=f.mass;d[1]-=f.mass*f.center.x;d[2]-=f.mass*f.center.y;
        }
        check(delta.size()==dst.cut.whole.size(),"spurious polygon face");
        long double a=0,b=0;
        for(auto& item:delta){
            a+=std::abs(item.second[0]);
            b+=std::abs(item.second[1])+std::abs(item.second[2]);
        }
        areaL1=std::max(areaL1,a);firstL1=std::max(firstL1,b);
        check(a<1e-9L&&b<1e-9L,"polygon export changed moments");
    }
};

// Private work discriminator; this overlay never drives a rendered sample.
// Cache four planes only for triangles that generated nonempty ranked spans.
// All aperture math is pixel-local (in particular no translation of the
// old plane intercept from raster (0,0)). The eager control can use the
// very same cache: one depth dot + three edge dots for *each* active ID.
struct Select {
    struct Plane {
        V n;
        double x,y;
        co::Form local(V ray)const{return {x,y,dot(ray,n)};}
    };
    struct Face {int id;Plane z,a,b,c;double nearX,nearY;};
    struct Depth {int k;co::Form z;};
    struct Pool {
        std::vector<Face> faces;
        std::vector<int> index;
        std::vector<Depth> active;
        std::vector<sd::Raw> material;
        void cache(const Camera& c,const co::Cone& global,const Triangle& t,int id,size_t end){
            if(end==index.size())return;
            V n=cross(t.b-t.a,t.c-t.a);
            double d=dot(t.a-c.eye,n);
            check(d!=0&&dot2(n)>0,"degenerate ranked plane");
            auto plane=[&](V p){return Plane{p,dot(global.dx,p),dot(global.dy,p)};};
            auto edge=[&](V a,V b){return plane(cross(a-c.eye,b-a)*(d>0?1.:-1.));};
            index.resize(end,int(faces.size()));
            // Re-evaluate negative slopes to preserve signed zeros on
            // cancellation (negating the result is not bit equivalent).
            auto inv=sd::depthVector(t,c.eye,n,d);
            auto nearPlane=plane(-inv);
            faces.push_back({id,plane(inv),edge(t.a,t.b),edge(t.b,t.c),edge(t.c,t.a),
                             nearPlane.x,nearPlane.y});
        }
    };
    long planes=0,links=0,sites=0,sky=0,ids=0,opened=0,depthTests=0;
    long early=0,earlyHard=0,earlyIds=0,escalated=0,failedFull=0,checked=0;
    long peakPool=0,peakLocal=0;

    // The maximum lower bound among ALL admitted IDs is a proposal,
    // not a hit. If full it is exactly the candidate certify() would
    // choose among full IDs. Still require affine dominance everywhere,
    // including over partial, empty-wedge and grazing competitors.
    bool solve(Pool& pool,const joint::rank_detail::Grid& q,V ray,bool hard){
        ++sites;
        auto& active=pool.active;
        auto& out=pool.material;
        active.clear();out.clear();
        if(q.active.empty()){++sky;earlyHard+=hard;return true;}
        size_t win=0;
        auto better=[&](Depth a,Depth b){
            return a.z.low()==b.z.low()?pool.faces[a.k].id<pool.faces[b.k].id:a.z.low()>b.z.low();
        };
        for(int i:q.active){
            int k=pool.index[i];
            active.push_back({k,pool.faces[k].z.local(ray)});
            if(active.size()>1&&better(active.back(),active[win]))win=active.size()-1;
        }
        ids+=long(active.size());
        auto open=[&](Depth h){
            ++opened;
            const auto& f=pool.faces[h.k];
            bool full=true;
            auto gate=[&](co::Form v,V n,double b=0.){
                v.c+=b;
                full&=v.low()>1e-10*(peak(n)+std::abs(b));
                return v;
            };
            auto edge=[&](Plane e){return gate(e.local(ray),e.n);};
            auto z=h.z;
            return sd::Raw{f.id,z,{edge(f.a),edge(f.b),edge(f.c),gate(z,f.z.n,-1/farZ),
                                  gate({f.nearX,f.nearY,-z.c},-f.z.n,1/nearZ)},full};
        };
        auto best=open(active[win]);
        bool ok=best.full;
        failedFull+=!ok;
        for(size_t i=0;ok&&i<active.size();++i)if(i!=win){
            ++depthTests;
            auto z=active[i].z;
            double scale=1+std::abs(z.c)+std::abs(z.x)+std::abs(z.y);
            ok=(best.z-z).low()>1e-10*scale;
        }
        if(ok){
            ++early;earlyHard+=hard;earlyIds+=long(active.size());
            out.push_back(best);
        }else{
            ++escalated;
            for(size_t i=0;i<active.size();++i)out.push_back(i==win?best:open(active[i]));
        }
        return ok;
    }
    // After both choices, compare the actual collapsed cut to the fresh
    // cut, or EVERY ordered input to the unchanged clipper on escalation.
    void audit(const Pool& pool,bool shortcut,const std::vector<sd::Raw>& fresh,
               sd::Line line,const Cell& dst){
        ++checked;
        if(shortcut){
            sd::Stats extra;bool proof=false;
            auto cut=sd::collect(pool.material,line,extra,proof);
            check(proof&&dst.uniform&&joint::sameCut(cut,dst.cut),"unsafe depth shortcut");
            return;
        }
        auto same=[](co::Form a,co::Form b){
            auto bits=[](double x){return std::bit_cast<std::uint64_t>(x);};
            return bits(a.x)==bits(b.x)&&bits(a.y)==bits(b.y)&&bits(a.c)==bits(b.c);
        };
        check(fresh.size()==pool.material.size(),"deferred candidate count");
        for(size_t i=0;i<fresh.size();++i){
            auto& a=fresh[i];auto& b=pool.material[i];
            check(a.id==b.id&&a.full==b.full&&same(a.z,b.z),"deferred face changed");
            for(int j=0;j<5;++j)check(same(a.wall[j],b.wall[j]),"deferred aperture changed");
        }
    }
    void finish(const Pool& p){
        planes+=long(p.faces.size());links+=long(p.index.size());
        peakPool=std::max(peakPool,long(p.faces.capacity()*sizeof(Face)+p.index.capacity()*sizeof(int)));
        peakLocal=std::max(peakLocal,long(p.active.capacity()*sizeof(Depth)+p.material.capacity()*sizeof(sd::Raw)));
    }
    void print(long n,long candidates,long spans,long proof,long provedHard)const{
        check(sites==n&&checked==n&&ids==candidates&&links==spans&&sky+early+escalated==n&&
              earlyIds-early==ids-opened&&proof>=sky+early&&provedHard>=earlyHard,"escalation bill");
        std::cout<<"selectCache triangles="<<planes<<" spanLinks="<<links<<" crosses="<<4*planes
                 <<" normDots="<<planes<<" planeDenDots="<<planes<<" slopeDots="<<10*planes<<" faceBytes="<<sizeof(Face)
                 <<" peakPoolBytes="<<peakPool<<" peakLocalBytes="<<peakLocal<<'\n';
        std::cout<<"selectLocal visible="<<sites<<" sky="<<sky<<" depthDots="<<ids
                 <<" nominations="<<ids-sites+sky<<" affineTests="<<depthTests
                 <<" earlyNonSky="<<early<<" earlyHardInclSky="<<earlyHard<<" earlyIDs="<<earlyIds
                 <<" escalate="<<escalated<<" failedFull="<<failedFull<<" missedProof="<<proof-sky-early
                 <<" eagerApertures="<<ids<<" openedApertures="<<opened<<" eagerEdgeDots="<<3*ids
                 <<" edgeDots="<<3*opened<<" auditSites="<<checked<<'\n';
    }
};
} // namespace polygon_detail

struct Geometry {
    joint::Ranked dispatch;
    polygon_detail::Select deferred;
    polygon_detail::Cost cost;
    polygon_detail::Audit audit;
    long scans=0,visible=0,peakMap=0,peakCells=0;
    long packedCalls=0,packedEmpty=0,packedSites=0;
    std::vector<Cell> solve(const World& w,const Camera& c,const std::vector<Pixel>& sites,
                            const std::vector<link::Decoded>& rows,const std::vector<bool>& hard){
        return solveWith(w,c,sites,rows,hard,[](const auto&,auto&){},
                         joint::rank_detail::emit,[](const auto&){});
    }
    // Vary only the discovery of ordered ranked events. Keep the
    // established reduction, clip order and proof checks in one place.
    // A packed caller already supplied the visible subsequence in
    // original order. Grid still reorders by (y,x) internally: its
    // slot.site, NOT the sorted rank, is the caller's output index.
    std::vector<Cell> solveWith(const World& w,const Camera& c,const std::vector<Pixel>& sites,
                                const auto& rows,const std::vector<bool>& hard,
                                auto begin,auto emitFace,auto sealed,bool packed=false){
        namespace sd=room::joint::sparse_detail;
        namespace rd=room::joint::rank_detail;
        namespace co=room::moments::cone;
        check(sites.size()==rows.size()&&rows.size()==hard.size(),"polygon inputs");
        std::vector<int> back;
        std::vector<Pixel> filtered;
        if(packed){
            for(size_t i=0;i<sites.size();++i){
                const double a=rows[i].screen.a;
                check(a>=0&&a<1,"packed geometry requires visible sites");
            }
            ++packedCalls;
            packedEmpty+=sites.empty();
            packedSites+=long(sites.size());
        }else{
            for(size_t i=0;i<sites.size();++i){
                if(rows[i].screen.a==1)continue;
                filtered.push_back(sites[i]);back.push_back(int(i));
            }
            peakMap=std::max(peakMap,long(filtered.capacity()*sizeof(Pixel)+back.capacity()*sizeof(int)));
        }
        scans+=long(sites.size());
        const auto& keys=packed?sites:filtered;
        std::vector<Cell> out(sites.size());
        long storage=long(out.capacity()*sizeof(Cell));
        peakCells=std::max(peakCells,storage);
        if(keys.empty())return out;
        visible+=long(keys.size());
        rd::Grid q(keys,dispatch.traffic);
        begin(keys,q);
        polygon_detail::Select::Pool pool;
        auto& bill=dispatch.bill;
        auto& d=bill.query;
        auto& g=d.geometry;
        ++d.poses;d.slots+=long(keys.size());
        co::Cone global(c,{0,0});
        auto visit=[&](auto&& self,int idx)->void{
            const auto& node=w.tree[idx];
            ++g.boxes;
            if(!q.intersects(bill.canonical.node(node.box,c)))return;
            if(node.right){self(self,idx+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++g.leaves;
                int id=w.indices[j];
                emitFace(c,global,w.triangles[id],id,q,bill);
                pool.cache(c,global,w.triangles[id],id,q.spans.size());
            }
        };
        visit(visit,0);
        sealed(q);
        std::vector<sd::Raw> raw;
        auto& s=bill.work;
        long polyBytes=0;
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            q.active.clear();
            for(int k=q.row[y].first;k<q.row[y].last;++k){
                size_t n=0;
                for(int i:q.active){
                    ++d.activeTests;
                    if(q.spans[i].end>k)q.active[n++]=i;
                }
                q.active.resize(n);
                const auto& slot=q.slots[k];
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                ++g.pixels;
                int i=packed?slot.site:back[slot.site];
                const auto& row=rows[i]; // a projection may return a temporary
                co::Cone local(c,sites[i]);
                bool shortcut=deferred.solve(pool,q,local.origin,hard[i]);
                raw.clear();
                for(int z:q.active){
                    int id=q.spans[z].id;
                    ++s.setups;
                    raw.push_back(sd::setup(local,c.eye,w.triangles[id],id));
                }
                auto& dst=out[i];
                if(hard[i]){
                    check(!row.cut&&row.line.x==0&&row.line.y==0&&row.line.b<0,
                          "expected unreduced hard step");
                    polygon_detail::retain(raw,dst,s,cost);
                    polyBytes+=long(dst.pieces.capacity()*sizeof(Piece));
                    for(auto& piece:dst.pieces)polyBytes+=long(piece.polygon.capacity()*sizeof(P));
                    audit.compare(dst);
                }else dst.cut=sd::collect(raw,row.line,s,dst.uniform);
                deferred.audit(pool,shortcut,raw,row.line,dst);
                auto& r=dst.cut;
                storage+=long((r.whole.capacity()+r.in.capacity()+r.out.capacity())*sizeof(moments::Part));
            }
        }
        deferred.finish(pool);
        d.peakQueue=std::max(d.peakQueue,q.payload());
        s.rawBytes=std::max(s.rawBytes,long(raw.capacity()*sizeof(sd::Raw)));
        s.outBytes=std::max(s.outBytes,storage+polyBytes);
        peakCells=std::max(peakCells,storage);cost.peakPolys=std::max(cost.peakPolys,polyBytes);
        return out;
    }
    void print()const{
        dispatch.print();
        auto& b=cost;
        auto& r=dispatch.bill;
        deferred.print(visible,r.work.setups,r.query.spans,r.work.proof,b.proved);
        check(visible==dispatch.bill.query.geometry.pixels&&b.emitted==audit.pieces&&
              b.proved<=b.single&&b.single<=b.requests&&b.requests<=visible,"polygon accounting");
        if(packedCalls){
            check(packedEmpty<=packedCalls&&packedSites<=visible&&visible<=scans,"packed accounting");
            // Logical map traffic avoided; exclude caller allocations
            // and the unchanged Grid directory and event payloads.
            std::cout<<"polygonPacked calls="<<packedCalls<<" empty="<<packedEmpty
                     <<" sites="<<packedSites<<" alphaChecks="<<packedSites
                     <<" avoidedMapWrite_B="<<packedSites*(sizeof(Pixel)+sizeof(int))
                     <<" avoidedBackRead_B="<<packedSites*sizeof(int)<<'\n';
        }
        std::cout<<"polygonDiscovery scans="<<scans<<" visible="<<visible<<" hard="<<b.requests
                 <<" proved="<<b.proved<<" single="<<b.single<<" multiple="<<b.requests-b.single
                 <<" sourcePieces="<<b.source<<" turns="<<b.turns<<" retriangulated="<<b.split
                 <<" fanTests="<<b.fans<<" emitted="<<b.emitted<<" vertices="<<b.vertices
                 <<" skyPieces="<<b.sky<<" tinyOwners="<<b.tiny<<" maxPieces="<<b.maxPieces
                 <<" maxVertices="<<b.maxVertices<<" peakMap="<<peakMap<<" peakCells="<<peakCells
                 <<" peakPolygons="<<b.peakPolys<<" negative="<<b.negative
                 <<" negativeMass="<<b.negativeMass<<" flat="<<b.flat<<" signDiff="<<b.signDifferences
                 <<" signMass="<<b.signMass<<'\n';
        std::cout<<"polygonAuditOnly pieces="<<audit.pieces<<" fans="<<audit.fans
                 <<" areaL1="<<audit.areaL1<<" firstL1="<<audit.firstL1<<'\n';
    }
};

// Independent post-seal fixture. Rank order differs from both the input
// order and the output indices of the ordinary, hole-preserving solve.
inline void packedControls(const World& w){
    const Camera c(59);
    const std::vector<Pixel> sites{{961,541},{960,540},{959,541}};
    struct Projection {
        std::vector<double> alpha;
        mutable size_t reads=0;
        size_t size()const{return alpha.size();}
        link::Decoded operator[](size_t i)const{
            ++reads;
            return {{{},alpha.at(i),{}},{0,0,-1},0,false};
        }
    } rows{{0,.5,std::nextafter(1.,0.)}};
    const std::vector<bool> hard{true,false,true};
    link::Decoded hidden{{{},1,{}},{0,0,-1},0,false};
    Geometry ordinary,packed;
    const auto ref=ordinary.solve(w,c,{sites[0],{960,541},sites[1],sites[2]},
                                  {rows[0],hidden,rows[1],rows[2]},{true,false,false,true});
    rows.reads=0;
    int began=0,sealed=0;
    auto run=[&](const auto& p,const auto& view,const auto& flags){
        return packed.solveWith(w,c,p,view,flags,[&](const auto& keys,const auto& q){
            ++began;
            check(&keys==&p&&q.slots.size()==3&&q.slots[0].site==1&&
                  q.slots[1].site==2&&q.slots[2].site==0,"packed key copy or rank drift");
        },joint::rank_detail::emit,[&](const auto&){++sealed;},true);
    };
    const auto out=run(sites,rows,hard);
    check(out.size()==3&&ref.size()==4&&ordinary.peakMap>0&&!packed.peakMap&&
          rows.reads==6&&packed.deferred.checked==3,"packed geometry work");
    for(size_t i=0;i<out.size();++i){
        const auto& a=out[i];const auto& b=ref[i+(i!=0)];
        check(a.uniform==b.uniform&&joint::sameCut(a.cut,b.cut)&&
              a.pieces.size()==b.pieces.size(),"packed cut or hard flag");
        for(size_t j=0;j<a.pieces.size();++j){
            const auto& x=a.pieces[j];const auto& y=b.pieces[j];
            check(x.face==y.face&&x.polygon.size()==y.polygon.size(),"packed polygon order");
            for(size_t k=0;k<x.polygon.size();++k){
                auto bits=[](double v){return std::bit_cast<std::uint64_t>(v);};
                check(bits(x.polygon[k].x)==bits(y.polygon[k].x)&&
                      bits(x.polygon[k].y)==bits(y.polygon[k].y),"packed vertex bits");
            }
        }
    }
    check(run(std::vector<Pixel>{},Projection{},std::vector<bool>{}).empty()&&
          packed.packedCalls==2&&packed.packedEmpty==1&&packed.packedSites==3,"packed empty");
    for(double a:{1.,-1.,std::numeric_limits<double>::quiet_NaN()}){
        rows.alpha[1]=a;
        bool rejected=false;
        try{(void)run(sites,rows,hard);}catch(const std::runtime_error&){rejected=true;}
        check(rejected,"invalid packed alpha accepted");
    }
    check(began==1&&sealed==1,"unexpected packed callbacks");
    std::cout<<"polygonPackedControls sites=3 projected=1 borrowed=1 order=1 empty=1 rejected=3 exact=1\n";
}

inline void polygonControls(){
    namespace sd=room::joint::sparse_detail;
    namespace pd=room::boundary::polygon_detail;
    sd::Stats s;
    pd::Cost cost;
    pd::Audit audit;
    auto solve=[&](std::vector<sd::Raw> raw){
        Cell r;
        pd::retain(raw,r,s,cost);
        sd::Stats old;
        bool proof=false;
        auto baseline=sd::collect(raw,{0,0,-1},old,proof);
        check(proof==r.uniform&&joint::sameCut(baseline,r.cut),"polygon replay negative");
        audit.compare(r);
        return r;
    };
    auto empty=solve({});
    check(empty.uniform&&empty.pieces.size()==1&&empty.pieces[0].face==-1,"lost sky");
    sd::Raw rear{0,{0,0,.25},{},true};
    auto bar=[](double lo,double hi){
        sd::Raw r{1,{0,0,.5},{},false};
        r.wall[0]={1,0,-lo};r.wall[1]={-1,0,hi};return r;
    };
    auto islands=solve({bar(.25,.75),rear});
    long seen=0;
    for(auto& p:islands.pieces)if(p.face==0){
        ++seen;
        check(std::abs(motion_detail::area(p.polygon)-.25)<1e-12,"rear island mass");
    }
    check(!islands.uniform&&seen==2,"lost disconnected owner");
    auto cap=bar(0,1);
    // x+y >= 2-2^-23 has area 2^-47, no corner subtraction.
    cap.wall[0]={1,1,-2+0x1p-23};
    auto sliver=solve({rear,cap});
    long double mass=0;
    for(const auto& p:sliver.pieces)if(p.face==1){
        const auto& q=p.polygon;
        for(size_t i=2;i<q.size();++i)mass+=pd::turn(q[0],q[i-1],q[i])/2;
    }
    check(mass==0x1p-47L,"lost positive corner");
    std::cout<<"polygonControls sky=1 rearPieces="<<seen<<" corner="<<mass<<" ordered=1\n";
}
} // namespace room::boundary
