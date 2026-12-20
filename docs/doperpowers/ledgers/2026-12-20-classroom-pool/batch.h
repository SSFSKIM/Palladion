#pragma once
// Private CPU control for NovaZeeke's Japanese Classroom, via Benedikt
// Bitterli (CC BY 3.0); preserve the full staged conversion and notice.
// After classroom-moments/geometry.h. No target or light input to binning.
#include <bit>

namespace room::moments {
namespace batch_detail {
// The ray is affine in full raster coordinates. An admissible pixel
// must pass the maximum of each form over its own unit square. These
// necessary (not jointly sufficient) tests give one x interval per row.
struct Gate {
    double x,y,c;
    Gate(const cone::Cone& global,V n,double bias=0){
        auto f=global.line(n);
        x=f.x;y=f.y;
        double pad=1e-10*(peak(n)+std::abs(bias));
        c=f.c+bias+std::max(0.,x)+std::max(0.,y)+pad;
    }
    bool restrictRow(int row,int& l,int& r)const{
        double k=c+y*row;
        double a=k+l*x,b=k+(r-1)*x;
        if(a>=0&&b>=0)return true;
        if(a<0&&b<0)return false;
        // Root bracketed by the endpoints. The guard above is in
        // form units, so a shallow gradient expands rather than shrinks.
        double root=std::clamp(-k/x,double(l),double(r-1));
        if(x>0)l=int(std::ceil(root));
        else r=int(std::floor(root))+1;
        return l<r;
    }
};

struct Span {int id,end,next;};
struct Slot {int site=-1,head=-1;};
struct Queue {
    int l=Camera::width,r=0,t=Camera::height,b=0;
    std::vector<Slot> slots;
    std::vector<Span> spans;
    std::vector<int> active;
    Slot& at(int x,int y){return slots[(y-t)*(r-l)+x-l];}
    explicit Queue(const std::vector<Pixel>& sites){
        check(!sites.empty(),"empty batch");
        for(auto [x,y]:sites){
            check(x>=0&&x<Camera::width&&y>=0&&y<Camera::height,"batch outside image");
            l=std::min(l,x);r=std::max(r,x+1);
            t=std::min(t,y);b=std::max(b,y+1);
        }
        check((r-l)*(b-t)<=200000,"batch rectangle");
        slots.resize((r-l)*(b-t));
        for(int i=0;i<int(sites.size());++i){
            auto [x,y]=sites[i];
            Slot& s=at(x,y);
            check(s.site<0,"duplicate batch pixel");
            s.site=i;
        }
    }
    void push(int id,int y,int left,int end){
        int& head=at(left,y).head;
        check(spans.size()<size_t(std::numeric_limits<int>::max()),"span index overflow");
        spans.push_back({id,end,head});
        head=int(spans.size())-1;
    }
    long payload()const{
        return long(slots.capacity()*sizeof(Slot)+spans.capacity()*sizeof(Span)
                    +active.capacity()*sizeof(int));
    }
};

// One diagnostic-only nearest query per returned Part, including
// owners which a later budget rule may decline. Never change a part.
struct Audit {
    Geometry replay;
    RayBill probes;
    long checked=0,sites=0,tagged=0,nearestHidden=0,both=0,drift=0,large=0;
    double hiddenMass=0,taggedMass=0,driftMass=0,peakMass=0;
    int owner=-1,hit=-1;
    double frame=0;
    Pixel at{};
    void compare(const World& w,const Camera& c,Pixel p,const Parts& parts){
        auto old=room::moments::solve(w,c,p,replay);
        ++sites;
        check(old.size()==parts.size(),"batch owner count changed");
        auto bits=[](double d){return std::bit_cast<std::uint64_t>(d);};
        for(size_t i=0;i<parts.size();++i){
            const Part& f=parts[i];const Part& r=old[i];
            ++checked;
            check(f.face==r.face&&bits(f.mass)==bits(r.mass)&&
                  bits(f.center.x)==bits(r.center.x)&&bits(f.center.y)==bits(r.center.y)&&
                  f.hidden==r.hidden,"batch ordered moment changed");
            auto h=nearest(w,c,c.ray(p.first+f.center.x,p.second+f.center.y),probes);
            bool other=h.face!=f.face;
            tagged+=f.hidden;nearestHidden+=other;both+=f.hidden&&other;
            if(f.hidden)taggedMass+=f.mass;
            if(other)hiddenMass+=f.mass;
            if(f.hidden==other)continue;
            ++drift;
            driftMass+=f.mass;large+=f.mass>1e-10;
            if(f.mass>peakMass){
                peakMass=f.mass;at=p;frame=c.frame;owner=f.face;hit=h.face;
            }
        }
    }
    void print()const{
        std::cout<<"batchReplay sites="<<sites<<" exactParts="<<checked
                 <<" boxes="<<replay.boxes<<" leafTests="<<replay.leaves
                 <<" accepted="<<replay.accepted<<" sortComparisons="<<replay.orders
                 <<" facePairs="<<replay.pairs<<" splits="<<replay.cuts
                 <<" vertexTests="<<replay.vertices<<" parts="<<replay.parts<<'\n';
        std::cout<<"batchTags all="<<checked<<" local="<<tagged<<" nearest="<<nearestHidden
                 <<" both="<<both<<" disagreements="<<drift<<" localMass="<<taggedMass
                 <<" nearestMass="<<hiddenMass<<" disagreementMass="<<driftMass
                 <<" above1e-10="<<large<<" peak="<<peakMass<<"@"<<frame<<","<<at.first<<","<<at.second
                 <<" faces="<<owner<<","<<hit<<'\n';
        probes.print("batchTagAuditOnly");
    }
};
} // namespace batch_detail

struct Batch {
    Geometry geometry;
    batch_detail::Audit audit;
    long poses=0,slots=0,setups=0,rows=0,gates=0,spans=0,spanLength=0;
    long activeTests=0,records=0,peakActive=0,peakSpans=0,peakQueue=0,peakOutput=0;

    void emit(const World& w,const Camera& c,const cone::Cone& global,int id,batch_detail::Queue& q){
        const Triangle& f=w.triangles[id];
        V n=cross(f.b-f.a,f.c-f.a);
        double d=dot(f.a-c.eye,n);
        if(d==0||dot2(n)==0)return;
        ++setups;
        auto edge=[&](V a,V b){
            return batch_detail::Gate(global,cross(a-c.eye,b-a)*(d>0?1.:-1.));
        };
        std::array<batch_detail::Gate,5> mask{
            edge(f.a,f.b),edge(f.b,f.c),edge(f.c,f.a),
            batch_detail::Gate(global,n/d,-1/farZ),batch_detail::Gate(global,-n/d,1/nearZ)};
        for(int y=q.t;y<q.b;++y){
            ++rows;
            int left=q.l,right=q.r;
            bool keep=true;
            for(const auto& line:mask){
                ++gates;
                if(!line.restrictRow(y,left,right)){keep=false;break;}
            }
            if(!keep)continue;
            ++spans;spanLength+=right-left;
            q.push(id,y,left,right);
        }
    }

    Parts narrow(const World& w,const Camera& c,Pixel p,const batch_detail::Queue& q){
        ++geometry.pixels;
        cone::Cone local(c,p);
        cone::Faces faces(1);
        for(int index:q.active){
            ++records;
            int id=q.spans[index].id;
            cone::Face f;
            if(!local.build(w.triangles[id],id,c.eye,f,geometry))continue;
            ++geometry.accepted;
            faces.push_back(std::move(f));
            if(faces.size()>129)break;
        }
        geometry.peakFaces=std::max(geometry.peakFaces,long(faces.size()-1));
        long bytes=long(faces.capacity()*sizeof(cone::Face));
        for(const auto& f:faces)bytes+=long(f.start.capacity()*sizeof(cone::XY));
        geometry.peakFaceBytes=std::max(geometry.peakFaceBytes,bytes);
        if(faces.size()>129){++geometry.capacity;return {};}
        return cone::measure(faces,geometry);
    }

    std::vector<Parts> solve(const World& w,const Camera& c,const std::vector<Pixel>& sites){
        batch_detail::Queue q(sites);
        ++poses;slots+=long(q.slots.size());
        // Four OUTER walls only. The previous discovery used the same
        // supporting-corner rejection once per pixel, not once per pose.
        cone::Cone global(c,{0,0}),bounds(c,{q.l,q.t}),farCorner(c,{q.r-1,q.b-1});
        bounds.side[1]=farCorner.side[1];bounds.side[3]=farCorner.side[3];
        auto visit=[&](auto&& self,int index)->void{
            const Node& node=w.tree[index];
            if(!bounds.overlaps(node.box,c.eye,geometry))return;
            if(node.right){self(self,index+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++geometry.leaves;
                emit(w,c,global,w.indices[j],q);
            }
        };
        visit(visit,0);

        // Store one start per row span, not a face list per pixel.
        // Step through holes too, but never solve a hole.
        std::vector<Parts> out(sites.size());
        long bytes=long(out.capacity()*sizeof(Parts));
        for(int y=q.t;y<q.b;++y){
            q.active.clear();
            for(int x=q.l;x<q.r;++x){
                const auto& slot=q.at(x,y);
                size_t k=0;
                for(int i:q.active){
                    ++activeTests;
                    if(q.spans[i].end>x)q.active[k++]=i;
                }
                q.active.resize(k);
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                peakActive=std::max(peakActive,long(q.active.size()));
                if(slot.site<0)continue;
                auto& parts=out[slot.site];
                parts=narrow(w,c,{x,y},q);
                bytes+=long(parts.capacity()*sizeof(Part));
            }
        }
        peakSpans=std::max(peakSpans,long(q.spans.size()));
        peakQueue=std::max(peakQueue,q.payload());
        peakOutput=std::max(peakOutput,bytes);
        // Full old solver and independent tag probes are verification.
        for(size_t i=0;i<sites.size();++i)audit.compare(w,c,sites[i],out[i]);
        return out;
    }

    void print()const{
        check(audit.checked==geometry.parts&&audit.probes.rays==audit.checked&&
              audit.sites==geometry.pixels&&geometry.pixels==audit.replay.pixels&&
              geometry.hidden==audit.tagged&&geometry.accepted==audit.replay.accepted&&
              geometry.capacity==audit.replay.capacity&&geometry.invalid==audit.replay.invalid&&
              geometry.ambiguous==audit.replay.ambiguous,"batch replay accounting");
        std::cout<<"batchDiscovery poses="<<poses<<" rectangleSites="<<slots
                 <<" setups="<<setups<<" rows="<<rows<<" gateTests="<<gates
                 <<" spans="<<spans<<" spanLength="<<spanLength<<" activeTests="<<activeTests
                 <<" narrowTests="<<records<<" peakActive="<<peakActive<<" peakSpans="<<peakSpans
                 <<" peakQueueBytes="<<peakQueue<<" peakOutputBytes="<<peakOutput
                 <<" spanBytes="<<sizeof(batch_detail::Span)<<'\n';
        geometry.print();
        audit.print();
    }
};
} // namespace room::moments
