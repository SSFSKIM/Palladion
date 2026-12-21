#pragma once
// Private CPU probe after parallax-camera.h. Japanese Classroom by
// NovaZeeke via Benedikt Bitterli (CC BY 3.0); keep staged licence.
// One immutable World and one optical basis. No Screen state, prior
// hits, coverage or world-space interpolation enters the plan.
#include <optional>

namespace room::parallax {
namespace swept_detail {
namespace sd=joint::sparse_detail;
namespace rd=joint::rank_detail;
namespace pd=boundary::polygon_detail;
namespace co=moments::cone;
using std::vector;
using std::cout;
using Cells=vector<boundary::Cell>;
using Pool=pd::Select::Pool;
constexpr int left=918,right=934,top=344,bottom=434;
constexpr size_t maxFaces=512;

struct Entry {
    V normal;
    int id;
    bool flat;
};

// For fixed optics each camera-coordinate dot is monotone in each
// component of (world - eye), with sign set by the corresponding
// coefficient. Use the extreme eye *per component*, not the larger
// of the two endpoint projections. Preserve the exact dot evaluation
// order of Canonical. Its padded positive-slab projection is nested.
inline V leastEye(const Box& eye,V n) {
    return {n.x>0?eye.lo.x:eye.hi.x,n.y>0?eye.lo.y:eye.hi.y,n.z>0?eye.lo.z:eye.hi.z};
}
inline bool touches(sd::Rect r) {
    return r.l<right&&r.r>left&&r.t<bottom&&r.b>top;
}

struct Plan {
    const World* scene=nullptr;
    std::optional<Camera> basis;
    Box eye;
    vector<Entry> entries;
    sd::Canonical project;
    long builds=0,boxes=0,leaves=0,normals=0,degenerate=0,moved=0;
    bool ready=false;

    bool node(const Box& world) {
        auto support=[&](V n) {
            const V tip{n.x>0?world.hi.x:world.lo.x,n.y>0?world.hi.y:world.lo.y,
                        n.z>0?world.hi.z:world.lo.z};
            return dot(n,tip-leastEye(eye,n));
        };
        ++boxes;
        const auto& c=*basis;
        return touches(project.project({{-support(-c.right),-support(c.up),-support(-c.forward)},
                                        { support(c.right), support(-c.up), support(c.forward)}},c));
    }

    bool face(const Triangle& t) {
        ++leaves;
        const auto& c=*basis;
        // Keep the three coordinates of each vertex correlated.
        auto high=[&](V n) {
            const V o=leastEye(eye,n);
            return std::max({dot(n,t.a-o),dot(n,t.b-o),dot(n,t.c-o)});
        };
        return touches(project.project({{-high(-c.right),-high(c.up),-high(-c.forward)},
                                        { high(c.right), high(-c.up), high(c.forward)}},c));
    }

    void build(const World& w) {
        scene=&w; ++builds;
        basis=parallax::pose(w,sweep::duration,0);
        eye.add(parallax::pose(w,0,0).eye);
        eye.add(parallax::pose(w,2*sweep::duration,0).eye);
        // DFS and original leaf order. Never sort by source ID: two
        // different starts can collapse onto the same requested rank.
        auto visit=[&](auto&& self,int i)->bool {
            const auto& b=w.tree[i];
            if(!node(b.box))return true;
            if(b.right)return self(self,i+1)&&self(self,b.right);
            for(int j=b.begin;j<b.end;++j) {
                const int id=w.indices[j];
                const auto& t=w.triangles[id];
                if(!face(t))continue;
                const V normal=cross(t.b-t.a,t.c-t.a);
                ++normals;
                if(dot2(normal)==0){++degenerate;continue;}
                bool flat=false;
                for(int k=0;k<3;++k)flat|=t.a[k]==t.b[k]&&t.a[k]==t.c[k];
                if(entries.size()==maxFaces)return false;
                if(entries.size()==entries.capacity())moved+=long(entries.size());
                entries.push_back({normal,id,flat});
            }
            return true;
        };
        ready=visit(visit,0);
    }
    bool allows(const World& w,const Camera& c) const {
        if(!ready||scene!=&w||!camera_detail::optics(c,*basis)||
           !camera_detail::bits(c.cx,basis->cx))return false;
        for(int k=0;k<3;++k)if(!(eye.lo[k]<=c.eye[k]&&c.eye[k]<=eye.hi[k]))return false;
        return true;
    }
};

struct Work {
    joint::Ranked rank;
    pd::Select select;
    pd::Cost rings;
    long read=0,denoms=0,flat=0,bounds=0,skipped=0,rejected=0,peakMap=0,peakPoly=0;

    void emit(const World& w,const Camera& c,const co::Cone& global,const Entry& e,
              rd::Grid& q,Pool& pool) {
        auto& bill=rank.bill;
        auto& cost=bill.canonical;
        auto& d=bill.query;
        ++read;
        const auto& t=w.triangles[e.id];
        const auto rect=cost.face(t,c);
        if(!q.intersects(rect)){++cost.faceMiss;return;}
        const double den=dot(t.a-c.eye,e.normal);
        ++denoms;
        if(den==0)return;
        ++d.setups;
        // Same directions and signed dot order as sd::gates. The edge
        // normals are also the EXACT inputs for this pose's local setup.
        auto edge=[&](V a,V b){return cross(a-c.eye,b-a)*(den>0?1.:-1.);};
        V a=edge(t.a,t.b),b=edge(t.b,t.c),g=edge(t.c,t.a);
        const auto n=e.normal;
        const V inv=n/den;
        const sd::Gate gates[]{ {global,a},{global,b},{global,g},
                                 {global,inv,-1/farZ},{global,-n/den,1/nearZ} };
        const int y0=std::max(q.t,rect.t),y1=std::min(q.b,rect.b);
        // Prove constant outcomes for the whole canonical rectangle,
        // before clipping x to a request. Every intermediate endpoint
        // of restrictRow lies inside it. Its actual parenthesization
        // matters; crossing gates still use the original code in order.
        int pending[5],count=0;
        for(int j=0;j<5;++j) {
            const auto& gate=gates[j];
            const int l=gate.x<0?rect.r-1:rect.l,r=gate.x<0?rect.l:rect.r-1;
            const int lo=gate.y<0?y1-1:y0,hi=gate.y<0?y0:y1-1;
            ++bounds;
            if((gate.c+gate.y*lo)+l*gate.x>=0){++skipped;continue;}
            ++bounds;
            if((gate.c+gate.y*hi)+r*gate.x<0){++rejected;return;}
            pending[count++]=j;
        }
        q.cost.rowWindows+=y1-y0;
        for(int y=q.next[y0];y<y1;y=q.next[y+1]) {
            ++q.cost.rowVisits;
            const auto& row=q.row[y];
            if(rect.r<=row.l||rect.l>=row.r){++q.cost.rowsOutside;continue;}
            int l=rect.l,r=rect.r;
            ++d.rows;
            bool keep=true;
            for(int j=0;j<count;++j) {
                ++d.gates;
                if(!gates[pending[j]].restrictRow(y,l,r)){keep=false;break;}
            }
            if(!keep)continue;
            ++cost.tested;
            l=std::max(l,q.l);r=std::min(r,q.r);
            if(l>=r){++cost.trimmed;continue;}
            q.push(e.id,y,l,r,d);
        }
        if(pool.index.size()==q.spans.size())return;
        pool.index.resize(q.spans.size(),int(pool.faces.size()));
        // The coarse gates use n/den. Local axis-flat reciprocal depth
        // instead uses the canonical axis plane, including signed zeros.
        V z=inv;
        double zx=gates[3].x,zy=gates[3].y,nx=gates[4].x,ny=gates[4].y;
        if(e.flat) {
            ++flat;
            z=sd::depthVector(t,c.eye,n,den);
            zx=dot(global.dx,z);zy=dot(global.dy,z);
            nx=dot(global.dx,-z);ny=dot(global.dy,-z);
        }
        pool.faces.push_back({e.id,{z,zx,zy},{a,gates[0].x,gates[0].y},
                              {b,gates[1].x,gates[1].y},{g,gates[2].x,gates[2].y},nx,ny});
    }

    void resolve(const Camera& c,const vector<Pixel>& sites,const vector<joint::Input>& rows,
                 const vector<bool>& hard,const vector<int>& back,rd::Grid& q,Pool& pool,Cells& out) {
        auto& d=rank.bill.query;
        auto& s=rank.bill.work;
        long storage=long(out.capacity()*sizeof(boundary::Cell)),poly=0;
        for(int y=q.t;y<q.b;y=q.next[y+1]) {
            q.active.clear();
            for(int k=q.row[y].first;k<q.row[y].last;++k) {
                size_t n=0;
                for(int i:q.active) {
                    ++d.activeTests;
                    if(q.spans[i].end>k)q.active[n++]=i;
                }
                q.active.resize(n);
                const auto& slot=q.slots[k];
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                ++d.geometry.pixels;
                s.setups+=long(q.active.size()); // depth dots, not eager triangle setup
                const int i=back[slot.site];
                auto& cell=out[i];
                const auto p=sites[i];
                select.solve(pool,q,c.ray(p.first,p.second),hard[i]);
                if(hard[i]) {
                    pd::retain(pool.material,cell,s,rings);
                    poly+=long(cell.pieces.capacity()*sizeof(boundary::Piece));
                    for(const auto& piece:cell.pieces)
                        poly+=long(piece.polygon.capacity()*sizeof(boundary::P));
                } else cell.cut=sd::collect(pool.material,rows[i].line,s,cell.uniform);
                const auto& v=cell.cut;
                storage+=long((v.in.capacity()+v.out.capacity()+v.whole.capacity())*sizeof(moments::Part));
            }
        }
        select.finish(pool);
        d.peakQueue=std::max(d.peakQueue,q.payload());
        s.outBytes=std::max(s.outBytes,storage+poly);
        peakPoly=std::max(peakPoly,poly);
    }
};

// Verification only. Rebuild the entire ranked discovery independently
// to catch a missing *losing* rival even when no final pixel is changed.
// Also compare every generated current-eye plane with the standalone
// stock pool, before discarding the two candidate structures.
struct Audit {
    long cells=0,events=0,planes=0,polygons=0,vertices=0;
    joint::Sparse extra;
    rd::Traffic traffic;
    void discovery(const World& w,const Camera& c,const vector<Pixel>& keys,
                   const rd::Grid& q,const Pool& pool) {
        rd::Grid ref(keys,traffic);
        Pool old;
        const co::Cone global(c,{0,0});
        auto visit=[&](auto&& self,int i)->void {
            const auto& b=w.tree[i];
            ++extra.query.geometry.boxes;
            if(!ref.intersects(extra.canonical.node(b.box,c)))return;
            if(b.right){self(self,i+1);self(self,b.right);return;}
            for(int j=b.begin;j<b.end;++j){
                const int id=w.indices[j];
                rd::emit(c,global,w.triangles[id],id,ref,extra);
                old.cache(c,global,w.triangles[id],id,ref.spans.size());
            }
        };
        visit(visit,0);
        check(q.slots.size()==ref.slots.size()&&q.spans.size()==ref.spans.size()&&
              pool.index==old.index&&pool.faces.size()==old.faces.size(),"path grid dimensions");
        for(size_t i=0;i<q.slots.size();++i)
            check(q.slots[i].site==ref.slots[i].site&&q.slots[i].head==ref.slots[i].head,
                  "path slot order");
        for(size_t i=0;i<q.spans.size();++i){
            const auto& a=q.spans[i];const auto& b=ref.spans[i];
            check(a.id==b.id&&a.end==b.end&&a.next==b.next,"path ordered rank event");
            ++events;
        }
        using camera_detail::bits;
        auto same=[](const pd::Select::Plane& a,const pd::Select::Plane& b) {
            return bits(a.n,b.n)&&bits(a.x,b.x)&&bits(a.y,b.y);
        };
        for(size_t i=0;i<pool.faces.size();++i) {
            const auto& a=pool.faces[i];const auto& b=old.faces[i];
            check(a.id==b.id&&same(a.z,b.z)&&same(a.a,b.a)&&same(a.b,b.b)&&same(a.c,b.c)&&
                  bits(a.nearX,b.nearX)&&bits(a.nearY,b.nearY),"path current plane changed");
            ++planes;
        }
    }
    void results(const Cells& got,const Cells& expected) {
        check(got.size()==expected.size(),"path cell count");
        for(size_t i=0;i<got.size();++i) {
            const auto& a=got[i];const auto& b=expected[i];
            check(a.uniform==b.uniform&&joint::sameCut(a.cut,b.cut)&&a.pieces.size()==b.pieces.size(),
                  "path certificate, ordered owner or moment changed");
            ++cells;
            for(size_t j=0;j<a.pieces.size();++j) {
                const auto& p=a.pieces[j];const auto& q=b.pieces[j];
                check(p.face==q.face&&p.polygon.size()==q.polygon.size(),"path polygon order");
                ++polygons;
                for(size_t k=0;k<p.polygon.size();++k) {
                    auto x=p.polygon[k],y=q.polygon[k];
                    check(camera_detail::bits(x.x,y.x)&&camera_detail::bits(x.y,y.y),
                          "path vertex bits");
                    ++vertices;
                }
            }
        }
    }
};
} // namespace swept_detail

struct Geometry {
    swept_detail::Plan plan;
    swept_detail::Work paid;
    swept_detail::Audit audit;
    boundary::Geometry stock,fallback;
    long scans=0,visible=0,used=0,bypass=0,checkedGrid=0;
    swept_detail::Cells solve(const World& w,const Camera& c,const std::vector<Pixel>& sites,
                              const std::vector<joint::Input>& rows,const std::vector<bool>& hard) {
        using namespace swept_detail;
        check(sites.size()==rows.size()&&rows.size()==hard.size(),"path input size");
        scans+=long(rows.size());
        if(!plan.scene)plan.build(w);
        bool ok=plan.allows(w,c)&&sites.size()<=sweep::count;
        vector<Pixel> keys;
        vector<int> back;
        for(size_t i=0;i<sites.size();++i){
            const auto p=sites[i];
            ++checkedGrid;
            ok&=p.first>=left&&p.first<right&&p.second>=top&&p.second<bottom;
            if(rows[i].screen.a==1)continue;
            ++visible;
            keys.push_back(p);back.push_back(int(i));
        }
        paid.peakMap=std::max(paid.peakMap,long(keys.capacity()*sizeof(Pixel)+back.capacity()*sizeof(int)));
        if(!ok) {
            ++bypass;
            return fallback.solve(w,c,sites,rows,hard);
        }
        ++used;
        Cells out(sites.size());
        auto& output=paid.rank.bill.work.outBytes;
        output=std::max(output,long(out.capacity()*sizeof(boundary::Cell)));
        if(!keys.empty()) {
            auto& d=paid.rank.bill.query;
            ++d.poses; d.slots+=long(keys.size());
            rd::Grid q(keys,paid.rank.traffic);
            const co::Cone global(c,{0,0});
            Pool pool;
            for(const auto& e:plan.entries)paid.emit(w,c,global,e,q,pool);
            paid.resolve(c,sites,rows,hard,back,q,pool,out);
            audit.discovery(w,c,keys,q,pool);
        }
        audit.results(out,stock.solve(w,c,sites,rows,hard));
        return out;
    }
    void print() const {
        using namespace swept_detail;
        const auto& d=paid.rank.bill.query;
        const auto& s=paid.rank.bill.work;
        const auto& a=paid.select;
        const auto& b=paid.rings;
        const auto& t=paid.rank.traffic;
        check(visible==stock.visible+fallback.visible&&scans==stock.scans+fallback.scans&&
              audit.events==d.spans&&
              audit.planes==a.planes&&audit.events==a.links&&a.sites==d.geometry.pixels&&
              a.ids==d.spanLength&&s.proof+s.unknown==a.sites&&a.sky+a.early+a.escalated==a.sites&&
              a.earlyIds-a.early==a.ids-a.opened&&audit.polygons==b.emitted&&audit.vertices==b.vertices&&
              paid.read==long(plan.entries.size())*d.poses,"path accounting");
        const auto& fresh=stock.dispatch.bill.query;
        check(a.sites==stock.visible&&stock.scans==audit.cells&&fresh.gates>=d.gates&&
              d.activeTests==fresh.activeTests&&a.ids==stock.deferred.ids&&
              a.opened==stock.deferred.opened&&b.requests==stock.cost.requests,
              "path fresh work drift");
        // No comparison input is billed as candidate work. If bypassed,
        // the original stock solves for those poses are also required.
        cout<<"pathBuild count="<<plan.builds<<" ready="<<plan.ready<<" boxes="<<plan.boxes
            <<" faces="<<plan.leaves<<" dots="<<6*plan.boxes+18*plan.leaves
            <<" projects="<<plan.project.projects<<" divisions="<<plan.project.divisions
            <<" nodePayload_B="<<plan.boxes*sizeof(Node)
            <<" leafPayload_B="<<plan.leaves*(sizeof(int)+sizeof(Triangle))
            <<" normals="<<plan.normals<<" degenerate="<<plan.degenerate
            <<" retained="<<plan.entries.size()<<" entry_B="<<sizeof(Entry)
            <<" copy_B="<<plan.moved*sizeof(Entry)
            <<" held_B="<<sizeof(plan)+plan.entries.capacity()*sizeof(Entry)<<'\n';
        cout<<"pathDiscovery used="<<used<<" fallback="<<bypass<<" poses="<<d.poses
            <<" gridChecks="<<checkedGrid<<" reads="<<paid.read
            <<" planRead_B="<<paid.read*sizeof(Entry)<<" triangleRead_B="<<paid.read*sizeof(Triangle)
            <<" faceDots="<<paid.rank.bill.canonical.faceDots
            <<" divisions="<<paid.rank.bill.canonical.divisions<<" tileLookups="<<t.tileLookups
            <<" planeDenDots="<<paid.denoms<<" setups="<<d.setups<<" edgeCrosses="<<3*d.setups
            <<" gateDots="<<15*d.setups<<" flatCorrections="<<paid.flat
            <<" extraSlopeDots="<<4*paid.flat<<" gateBounds="<<paid.bounds
            <<" redundant="<<paid.skipped<<" rejected="<<paid.rejected
            <<" rows="<<d.rows<<" gates="<<d.gates<<" ranks="<<t.rankCalls
            <<" spans="<<d.spans<<" expiry="<<d.activeTests<<'\n';
        cout<<"pathLocal visible="<<a.sites<<" cached="<<a.planes<<" depthDots="<<a.ids
            <<" opened="<<a.opened<<" edgeDots="<<3*a.opened<<" affine="<<a.depthTests
            <<" early="<<a.early<<" sky="<<a.sky<<" escalated="<<a.escalated
            <<" clipPairs="<<s.clip.pairs<<" clipSplits="<<s.clip.cuts
            <<" hard="<<b.requests<<" owners="<<s.owners<<" peakMap_B="<<paid.peakMap
            <<" peakQueue_B="<<d.peakQueue<<" peakPool_B="<<a.peakPool<<" peakLocal_B="<<a.peakLocal
            <<" peakFace_B="<<s.faceBytes<<" peakPolygons_B="<<paid.peakPoly
            <<" peakOutput_B="<<s.outBytes<<'\n';
        // Strong comparison: grant fresh the same deferred aperture
        // algorithm. Count canonical projection, discovery and pool
        // construction only; local reductions are shared costs.
        const auto& f=stock.dispatch.bill.canonical;
        const long cached=stock.deferred.planes;
        cout<<"pathFront freshProjectDots="<<f.nodeDots+f.faceDots
            <<" newProjectDots="<<6*plan.boxes+18*plan.leaves+paid.rank.bill.canonical.faceDots
            <<" freshCross="<<4*(fresh.setups+cached)
            <<" newCross="<<plan.normals+3*d.setups
            <<" freshFormDots="<<15*fresh.setups+10*cached
            <<" newFormDots="<<15*d.setups+4*paid.flat
            <<" freshGates="<<fresh.gates<<" newGates="<<d.gates<<" bounds="<<paid.bounds<<'\n';
        cout<<"pathAudit cells="<<audit.cells<<" spans="<<audit.events<<" planes="<<audit.planes
            <<" polygons="<<audit.polygons<<" vertices="<<audit.vertices
            <<" extraBoxes="<<audit.extra.query.geometry.boxes<<" extraGates="<<audit.extra.query.gates
            <<" mismatches=0\n";
        cout<<"pathStock calls="<<used<<" paidFallbackCalls="<<bypass<<'\n';
        if(used)stock.print();
        if(bypass){cout<<"pathFallback paid=1\n";fallback.print();}
    }
};

// Cold controls use no CLOCK colour, mask, or visibility decisions.
// All-visible rows force both polygon and ordinary cuts, including a
// deliberately empty request and sparse holes. Refusals use stock.
inline void geometryControls(const World& w) {
    using namespace swept_detail;
    std::vector<Pixel> sites;
    for(int i=0;i<sweep::count;++i)sites.push_back(sweep::pixel(i));
    std::vector<joint::Input> rows(sites.size());
    std::vector<bool> hard(sites.size());
    for(size_t i=0;i<rows.size();++i) {
        rows[i].line={0,0,-1};hard[i]=i%2==0;
    }
    const auto first=parallax::pose(w,0,0);
    const auto last=parallax::pose(w,2*sweep::duration,0);
    const auto mid=parallax::pose(w,sweep::duration,0);
    Geometry trial;
    trial.solve(w,first,sites,rows,hard);
    trial.solve(w,last,sites,rows,hard);
    for(size_t i=0;i<rows.size();++i)rows[i].screen.a=i%7!=0;
    trial.solve(w,mid,sites,rows,hard);
    auto bad=mid;
    bad.eye.x=trial.plan.eye.hi.x+1e-5;
    trial.solve(w,bad,sites,rows,hard);
    bad=mid;bad.cx=std::nextafter(bad.cx,1000.);
    trial.solve(w,bad,sites,rows,hard);
    sites[0].first-=1;
    trial.solve(w,mid,sites,rows,hard);
    sites[0]=sweep::pixel(0);
    for(auto& row:rows)row.screen.a=1;
    trial.solve(w,mid,sites,rows,hard);
    Geometry opaque;
    const auto blank=opaque.solve(w,mid,sites,rows,hard);
    check(opaque.used==1&&opaque.visible==0&&
          opaque.paid.rank.bill.work.outBytes==long(blank.capacity()*sizeof(boundary::Cell)),
          "opaque path omitted cell storage");
    check(trial.used==4&&trial.bypass==3&&trial.plan.ready&&trial.plan.builds==1&&
          trial.audit.cells==4*sweep::count&&trial.audit.vertices>0&&trial.audit.events>0,
          "swept path controls");
    std::cout<<"pathControls endpoints=2 holes=1 opaque=1 outsideEye=1 optics=1 crop=1"
             <<" opaque_B="<<opaque.paid.rank.bill.work.outBytes
             <<" events="<<trial.audit.events<<" vertices="<<trial.audit.vertices<<std::endl;
}
} // namespace room::parallax
