#pragma once
// Private CPU discriminator for NovaZeeke's Japanese Classroom via
// Benedikt Bitterli (CC BY 3.0). Keep the full notice with the geometry.
// After classroom-pool/batch.h. No labels, lighting or reference partition.
namespace room::ink {
struct Cut {
    moments::Parts whole,in,out; // raw per-face integrals, including sky
};

namespace cut_detail {
namespace co=room::moments::cone;
using Line=motion_detail::Line;
using Queue=room::moments::batch_detail::Queue;
struct Check {
    double a=0,x=0,y=0;
    void add(co::Sum m){a+=m.area;x+=m.x;y+=m.y;}
    double error(double area,double u,double v)const{
        return std::max({std::abs(a-area),std::abs(x-u),std::abs(y-v)});
    }
};

inline void append(moments::Parts& dst,int id,co::Sum m){
    if(m.area==0)return;
    check(m.area>0&&m.area<=1+1e-10,"bad cut area");
    co::XY p{m.x/m.area,m.y/m.area};
    check(p.x>=-1e-10&&p.x<=1+1e-10&&p.y>=-1e-10&&p.y<=1+1e-10,
          "cut centroid outside pixel");
    dst.push_back({id,m.area,p}); // no centre visibility tag consumed or computed
}

struct Operator {
    moments::Geometry clip;
    long clear=0,solid=0,partial=0,both=0,sidePieces=0,sideCorners=0,wholeCorners=0;
    long whole=0,incount=0,outcount=0;
    double maxLoss=0,maxSplit=0,roundoff=0;

    // No fresh visibility lookup at the centroid. Cut only the
    // pieces that survived subtraction, before losing their shapes.
    void accumulate(co::Sum& dst,const co::Ring& r){
        if(r.size()<3)return;
        ++sidePieces;sideCorners+=long(r.size());
        co::Sum m;m.add(r);
        if(m.area<0){
            check(m.area>=-1e-14,"negative ink piece");
            roundoff-=m.area;
            return;
        }
        dst.area+=m.area;dst.x+=m.x;dst.y+=m.y;
    }

    Cut measure(co::Faces& faces,Line edge,moments::Geometry& g){
        check((edge.x!=0||edge.y!=0)&&std::isfinite(edge.x+edge.y+edge.b),"invalid ink edge");
        co::Form w{edge.x,edge.y,edge.b}; // inside is nonnegative
        bool all=w.low()>=0,none=w.high()<=0;
        solid+=all;clear+=none;partial+=!all&&!none;
        std::sort(faces.begin(),faces.end(),[&](const co::Face& a,const co::Face& b){
            ++g.orders;
            double u=a.depth.high(),v=b.depth.high();
            return u==v?a.id<b.id:u>v;
        });
        Cut result;
        Check unit,halves;
        for(const auto& f:faces){
            co::Pieces live{f.start};
            for(const auto& rival:faces){
                if(live.empty())break;
                if(rival.id<0||rival.id==f.id)continue;
                check(co::subtract(live,f,rival,g),"unsupported ink overlap or complexity");
            }
            if(live.empty())continue;
            g.pieces+=long(live.size());
            co::Sum full,inside,outside;
            for(auto& poly:live){
                full.add(poly);wholeCorners+=long(poly.size());
                if(all||none)continue;
                co::Ring rest;
                co::split(poly,w,rest,clip);
                accumulate(inside,poly);
                accumulate(outside,rest);
            }
            if(all)inside=full;
            if(none)outside=full;
            unit.add(full);halves.add(inside);halves.add(outside);
            Check pair;pair.add(inside);pair.add(outside);
            maxSplit=std::max(maxSplit,pair.error(full.area,full.x,full.y));
            append(result.whole,f.id,full);
            append(result.in,f.id,inside);
            append(result.out,f.id,outside);
            both+=inside.area>0&&outside.area>0;
        }
        maxLoss=std::max({maxLoss,unit.error(1,.5,.5),halves.error(1,.5,.5)});
        check(maxLoss<1e-10&&maxSplit<1e-10,"ink partition not conserved");
        whole+=long(result.whole.size());
        incount+=long(result.in.size());outcount+=long(result.out.size());
        return result;
    }
};
} // namespace cut_detail

struct CutBill {
    moments::Batch discovery;
    cut_detail::Operator op;
    long wholePayload=0,sidePayload=0;
    std::vector<Cut> solve(const World& world,const Camera& c,const std::vector<Pixel>& sites,
                           const std::vector<motion_detail::Line>& edges){
        namespace co=room::moments::cone;
        check(edges.size()==sites.size(),"ink edge count");
        cut_detail::Queue q(sites);
        auto& d=discovery;
        auto& g=d.geometry;
        ++d.poses;d.slots+=long(q.slots.size());
        // Same span admission as Batch. Do not call Batch::solve:
        // that has already thrown away the visible polygon boundaries.
        co::Cone global(c,{0,0}),bounds(c,{q.l,q.t}),farCorner(c,{q.r-1,q.b-1});
        bounds.side[1]=farCorner.side[1];bounds.side[3]=farCorner.side[3];
        auto visit=[&](auto&& self,int idx)->void{
            const auto& node=world.tree[idx];
            if(!bounds.overlaps(node.box,c.eye,g))return;
            if(node.right){self(self,idx+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++g.leaves;
                d.emit(world,c,global,world.indices[j],q);
            }
        };
        visit(visit,0);
        std::vector<Cut> out(sites.size());
        long whole=long(out.capacity()*sizeof(moments::Parts));
        long sides=long(out.capacity()*sizeof(Cut))-whole;
        for(int y=q.t;y<q.b;++y){
            q.active.clear();
            for(int x=q.l;x<q.r;++x){
                const auto& slot=q.at(x,y);
                size_t n=0;
                for(int i:q.active){
                    ++d.activeTests;
                    if(q.spans[i].end>x)q.active[n++]=i;
                }
                q.active.resize(n);
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                if(slot.site<0)continue;
                ++g.pixels;
                co::Cone local(c,{x,y});
                co::Faces faces(1); // sky
                for(int idx:q.active){
                    ++d.records;
                    int id=q.spans[idx].id;
                    co::Face f;
                    if(!local.build(world.triangles[id],id,c.eye,f,g))continue;
                    ++g.accepted;faces.push_back(std::move(f));
                    check(faces.size()<=129,"ink face cap");
                }
                g.peakFaces=std::max(g.peakFaces,long(faces.size()-1));
                long bytes=long(faces.capacity()*sizeof(co::Face));
                for(auto& f:faces)bytes+=long(f.start.capacity()*sizeof(co::XY));
                g.peakFaceBytes=std::max(g.peakFaceBytes,bytes);
                auto& cut=out[slot.site];
                cut=op.measure(faces,edges[slot.site],g);
                whole+=long(cut.whole.capacity()*sizeof(moments::Part));
                sides+=long((cut.in.capacity()+cut.out.capacity())*sizeof(moments::Part));
            }
        }
        d.peakSpans=std::max(d.peakSpans,long(q.spans.size()));
        d.peakQueue=std::max(d.peakQueue,q.payload());
        wholePayload=std::max(wholePayload,whole);sidePayload=std::max(sidePayload,sides);
        return out;
    }
    void print()const{
        const auto& d=discovery;
        const auto& g=d.geometry;
        check(g.pixels==op.solid+op.clear+op.partial&&op.whole+op.both==op.incount+op.outcount,
              "cut bill drift");
        std::cout<<"inkDiscovery poses="<<d.poses<<" sites="<<g.pixels<<" boxes="<<g.boxes
                 <<" planeTests="<<g.planes<<" leafTests="<<g.leaves<<" setups="<<d.setups
                 <<" slots="<<d.slots<<" rows="<<d.rows<<" gates="<<d.gates
                 <<" spans="<<d.spans<<" spanLength="<<d.spanLength<<" expiry="<<d.activeTests
                 <<" localTests="<<d.records<<" peakActive="<<d.peakActive
                 <<" peakQueueBytes="<<d.peakQueue<<'\n';
        std::cout<<"inkVisibility accepted="<<g.accepted<<" sort="<<g.orders<<" pairs="<<g.pairs
                 <<" polygonTests="<<g.tests<<" vertexTests="<<g.vertices<<" splits="<<g.cuts
                 <<" discarded="<<g.discarded<<" tiny="<<g.tiny<<" pieces="<<g.pieces
                 <<" visibleCorners="<<op.wholeCorners<<" whole="<<op.whole
                 <<" peakFaceBytes="<<g.peakFaceBytes<<" peakWholeBytes="<<wholePayload<<'\n';
        std::cout<<"inkCut solid="<<op.solid<<" clear="<<op.clear<<" partial="<<op.partial
                 <<" polygonTests="<<op.clip.tests<<" vertexTests="<<op.clip.vertices
                 <<" splits="<<op.clip.cuts<<" sidePieces="<<op.sidePieces
                 <<" sideCorners="<<op.sideCorners<<" in="<<op.incount<<" out="<<op.outcount
                 <<" both="<<op.both<<" peakSideBytes="<<sidePayload
                 <<" negativeRoundoff="<<op.roundoff<<" unitError="<<op.maxLoss
                 <<" faceError="<<op.maxSplit<<'\n';
    }
};

inline void cutControls(){
    namespace co=room::moments::cone;
    moments::Geometry g;
    cut_detail::Operator op;
    auto close=[](double a,double b){check(std::abs(a-b)<1e-12,"synthetic cut mismatch");};
    auto find=[](const moments::Parts& v,int id)->moments::Part{
        for(auto part:v)if(part.face==id)return part;
        throw std::runtime_error("missing synthetic cut face");
    };
    co::Face back,front;
    back.id=0;back.depth.c=.25;
    front.id=1;front.depth.c=.5;
    // The nearer bar hides the rear centroid. Testing that centre
    // against the overlay also misses a whole rear island.
    auto bar=front;
    check(co::aperture(bar,{1,0,-.25},g)&&co::aperture(bar,{-1,0,.75},g),"bar");
    co::Faces pair{co::Face{},bar,back};
    auto cut=op.measure(pair,{-1,0,.375},g);
    auto rear=find(cut.whole,0);
    close(rear.mass,.5);close(rear.center.x,.5);
    auto east=find(cut.out,0),west=find(cut.in,0);
    close(east.mass,.25);close(west.mass,.25);
    close(east.center.x,.875);close(west.center.x,.125);
    close(find(cut.in,1).mass,.125);
    close(find(cut.out,1).mass,.375);
    // Matching the exact border of one face must remove it completely.
    auto half=front;
    check(co::aperture(half,{-1,0,.5},g),"half");
    co::Faces seam{co::Face{},half,back};
    auto hide=op.measure(seam,{-1,0,.5},g);
    check(hide.in.size()==1&&hide.out.size()==1&&hide.in[0].face==1&&hide.out[0].face==0,
          "hidden half leaked");
    // The real first offset leaves an open triangular cap that
    // contains no point samples. Exercise sky as a visible owner.
    co::Faces sky{co::Face{}};
    for(int a:{1,2}){
        int b=3-a;
        cut_detail::Line edge{-double(a),-double(b),1./32};
        for(auto lane:motion_detail::lanes)check(edge.at(lane)<0,"cap lane");
        auto cap=op.measure(sky,edge,g);
        auto r=find(cap.in,-1);
        close(r.mass,1./4096);close(r.center.x,1./(96*a));close(r.center.y,1./(96*b));
        close(find(cap.out,-1).mass,4095./4096);
        auto flip=op.measure(sky,{-edge.x,-edge.y,-edge.b},g);
        close(find(flip.out,-1).mass,r.mass);
    }
    std::cout<<"inkGeometryControls rearWhole="<<rear.mass<<" rearIn="<<west.mass
             <<" centerClass="<<(rear.center.x<=.375?rear.mass:0.)
             <<" independentIn="<<rear.mass*.375<<" hiddenLeak=0 cap="<<1./4096<<" capHits=0\n";
}
} // namespace room::ink
