#pragma once
// Private classroom control. NovaZeeke's Japanese Classroom, via
// Benedikt Bitterli (CC BY 3.0); retain the full staged LICENSE.txt.
// Include after pool/schedule.h. No coverage, light, or clock dependency.
#include <bit>

namespace room::picks {
using Four=pool::Lanes;
using Owners=std::vector<Four>;
struct Bill {
    long poses=0,sites=0,spanNodes=0,boxes=0,slabAxes=0,faces=0;
    long ranges=0,signDots=0,rejected=0,emitted=0,full=0,tests=0;
    long hits=0,leafChecks=0,blocked=0,writes=0,ties=0,edgeHits=0;
    long matched=0,sky=0,scratch=0,output=0;
    RayBill control;
    Owners solve(const World&,const Camera&,const std::vector<Pixel>&);
    void print()const{
        check(matched==4*sites&&control.rays==matched,"pick comparison incomplete");
        std::cout<<"picks poses="<<poses<<" sites="<<sites<<" queries="<<matched
                 <<" sky="<<sky<<" spanNodes="<<spanNodes<<" boxes="<<boxes
                 <<" slabAxes="<<slabAxes<<" faces="<<faces<<" rangeTests="<<ranges
                 <<" signDots="<<signDots<<" rejected="<<rejected<<" emitted="<<emitted
                 <<" inside="<<full<<" laneTests="<<tests<<" depthHits="<<hits
                 <<" leafChecks="<<leafChecks<<" leafRejected="<<blocked
                 <<" writes="<<writes<<" depthTies="<<ties<<" edgeHits="<<edgeHits
                 <<" peakScratch="<<scratch<<" peakOutput="<<output<<'\n';
        control.print("picksBvhControl");
    }
};

namespace detail {
struct Scene {
    const std::vector<Triangle>& triangles;
    const std::vector<int>& indices;
    const std::vector<Node>& tree;
};
struct Packet {
    std::array<V,4> ray;
    std::array<int,4> winnerLeaf{-1,-1,-1,-1};
};
struct Span {
    Box directions;
    int begin,end,left=-1,right=-1;
};

// Conservative hull of the *rounded* slab intervals over these rays.
// If a component crosses zero, just omit its constraint in this pass.
inline bool possible(const Box& bounds,V eye,const Box& dir,Bill& work){
    ++work.boxes;
    double low=nearZ,high=farZ;
    for(int k=0;k<3;++k){
        double a=dir.lo[k],b=dir.hi[k];
        if(a<=0&&b>=0)continue;
        ++work.slabAxes;
        double l=bounds.lo[k]-eye[k]-1e-9,r=bounds.hi[k]-eye[k]+1e-9;
        if(b<0)std::swap(l,r);
        low=std::max(low,std::min(l/a,l/b));
        high=std::min(high,std::max(r/a,r/b));
        if(low>high)return false;
    }
    return true;
}

// Same entry condition as index.h. If the leaf passes, every
// enclosing box passed at the then-equal or looser depth limit.
inline bool entered(const Box& bounds,V eye,V ray,Hit best){
    double low=nearZ,high=best.face<0?farZ:best.depth;
    for(int k=0;k<3;++k){
        double a=bounds.lo[k]-eye[k]-1e-9,b=bounds.hi[k]-eye[k]+1e-9;
        if(ray[k]==0){if(a>0||b<0)return false;continue;}
        a/=ray[k];b/=ray[k];
        low=std::max(low,std::min(a,b));high=std::min(high,std::max(a,b));
        if(low>high)return false;
    }
    return true;
}

struct Primitive {
    int id,leaf;
    std::array<V,3> edge;
    double numerator;
    Primitive(const Triangle& t,V eye,int i,int at):id(i),leaf(at){
        V a=t.a-eye,b=t.b-eye,d=t.c-eye;
        edge={cross(b,d),cross(a,b),cross(d,a)};
        numerator=dot(a,edge[0]);
    }

    // 0: opposing strict signs on every ray. 2: weak agreement
    // everywhere. 1: split or test. Dot order matches the point test.
    int classify(const Box& rays,Bill& work)const{
        ++work.ranges;
        bool pos=false,neg=false,nonneg=true,nonpos=true;
        for(V e:edge){
            V a=rays.lo,b=rays.hi;
            if(e.x<0)std::swap(a.x,b.x);
            if(e.y<0)std::swap(a.y,b.y);
            if(e.z<0)std::swap(a.z,b.z);
            double lo=dot(a,e),hi=dot(b,e);
            work.signDots+=2;
            pos|=lo>0;neg|=hi<0;
            if(pos&&neg)return 0;
            nonneg&=lo>=0;nonpos&=hi<=0;
        }
        return nonneg||nonpos?2:1;
    }
};

struct Search {
    const Scene& scene;
    V eye;
    Bill& work;
    std::vector<Packet> packets;
    std::vector<Span> spans;
    Owners owners;

    int partition(int begin,int end){
        int i=int(spans.size());
        spans.push_back(Span{Box{},begin,end});
        Box bounds;
        if(end-begin<=2){
            for(int j=begin;j<end;++j)for(auto ray:packets[j].ray)bounds.add(ray);
        }else{
            int mid=begin+(end-begin)/2;
            int a=partition(begin,mid),b=partition(mid,end);
            spans[i].left=a;spans[i].right=b;
            for(int child:{a,b}){
                bounds.add(spans[child].directions.lo);bounds.add(spans[child].directions.hi);
            }
        }
        spans[i].directions=bounds;
        return i;
    }

    void test(const Primitive& f,int site,int lane){
        ++work.tests;
        auto& packet=packets[site];
        auto& best=owners[site][lane];
        V ray=packet.ray[lane];
        double i=dot(ray,f.edge[0]),k=dot(ray,f.edge[1]),h=dot(ray,f.edge[2]);
        if((i<0||k<0||h<0)&&(i>0||k>0||h>0))return;
        double sum=i+k+h;
        if(sum==0)return;
        double depth=f.numerator/sum;
        if(!(depth>=nearZ&&depth<=farZ))return;
        ++work.hits;
        work.edgeHits+=i==0||k==0||h==0;
        work.ties+=best.face>=0&&depth==best.depth;
        if(best.face>=0&&(depth>best.depth||(depth==best.depth&&f.id>=best.face)))return;
        // If this leaf has already produced the incumbent it was
        // entered once, before the depth update. Never retest it then.
        if(packet.winnerLeaf[lane]!=f.leaf){
            ++work.leafChecks;
            if(!entered(scene.tree[f.leaf].box,eye,ray,best)){++work.blocked;return;}
        }
        packet.winnerLeaf[lane]=f.leaf;
        best={f.id,depth};++work.writes;
    }
    void distribute(const Primitive& f,int at){
        const Span& span=spans[at];
        int state=f.classify(span.directions,work);
        if(!state){++work.rejected;return;}
        if(state==1&&span.left>=0){
            distribute(f,span.left);distribute(f,span.right);
            return;
        }
        ++work.emitted;work.full+=state==2;
        for(int i=span.begin;i<span.end;++i)for(int s=0;s<4;++s)test(f,i,s);
    }
    void visit(int at){
        const auto& node=scene.tree[at];
        if(!possible(node.box,eye,spans[0].directions,work))return;
        if(node.right){visit(at+1);visit(node.right);return;}
        for(int i=node.begin;i<node.end;++i){
            int id=scene.indices[i];
            const auto& t=scene.triangles[id];
            ++work.faces;
            if(dot2(cross(t.b-t.a,t.c-t.a))==0)continue;
            distribute(Primitive(t,eye,id,at),0);
        }
    }
    Search(const Scene& world,const Camera& c,const std::vector<Pixel>& sites,Bill& bill)
        :scene(world),eye(c.eye),work(bill),packets(sites.size()),owners(sites.size()){
        check(!sites.empty()&&sites.size()<=200000,"unsupported pick region");
        ++work.poses;work.sites+=long(sites.size());
        for(size_t i=0;i<sites.size();++i)for(int s=0;s<4;++s)
            packets[i].ray[s]=motion_detail::rayAt(c,sites[i],motion_detail::lanes[s]);
        spans.reserve(2*sites.size());
        partition(0,int(sites.size()));
        work.spanNodes+=long(spans.size());
        work.scratch=std::max(work.scratch,long(packets.capacity()*sizeof(Packet)+spans.capacity()*sizeof(Span)));
        work.output=std::max(work.output,long(owners.capacity()*sizeof(Four)));
        visit(0);
    }
};
} // namespace detail

inline Owners Bill::solve(const World& w,const Camera& c,const std::vector<Pixel>& sites){
    detail::Scene scene{w.triangles,w.indices,w.tree};
    detail::Search picks(scene,c,sites,*this);
    for(size_t i=0;i<sites.size();++i)for(int s=0;s<4;++s){
        auto old=nearest(w,c,motion_detail::rayAt(c,sites[i],motion_detail::lanes[s]),control);
        auto selected=picks.owners[i][s];
        check(old.face==selected.face&&std::bit_cast<std::uint64_t>(old.depth)==
              std::bit_cast<std::uint64_t>(selected.depth),"opening pick differs from original nearest");
        ++matched;sky+=old.face<0;
    }
    return std::move(picks.owners);
}

inline void controls(){
    // Dyadic screen with world z equal to axial depth. Use real standard
    // offsets. The two leaves visit higher IDs before lower IDs.
    Camera c(0);
    c.eye={};c.focal=1;c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};
    const Pixel p{960,540};
    Bill g;
    auto probe=[&](std::vector<Triangle> tris){
        std::vector<int> ids(tris.size());
        std::iota(ids.rbegin(),ids.rend(),0);
        std::vector<Node> nodes(3);
        int n=int(ids.size());
        nodes[0].end=n;nodes[0].right=2;
        nodes[1].end=n/2;nodes[2].begin=n/2;nodes[2].end=n;
        for(auto& node:nodes)for(int j=node.begin;j<node.end;++j){
            auto t=tris[ids[j]];
            node.box.add(t.a);node.box.add(t.b);node.box.add(t.c);
        }
        detail::Scene scene{tris,ids,nodes};
        detail::Search s(scene,c,{{967,540},{968,541},p,{963,540},{960,535}},g);
        return s.owners[2];
    };
    auto plane=[](double z)->Triangle{
        double side=z>16?4096.:4.;
        return {{0,0,z},{side,0,z},{0,side,z},0};
    };
    Triangle back=plane(2);
    // A triangle smaller than the positive-area clipping threshold
    // covers the first query strictly in its interior.
    constexpr double h=0x1p-24,x=.375,y=.125;
    Triangle tiny{{x-h,y-h,1},{x+h,y-h,1},{x,y+h,1},0};
    moments::Geometry unused;
    moments::cone::Face aperture;
    bool kept=moments::cone::Cone(c,p).build(tiny,0,c.eye,aperture,unused);
    auto small=probe({tiny,back});
    check(!kept&&small[0].face==0&&small[0].depth==1&&small[1].face==1,
          "tiny positive-area rejection changed pick");
    // Lane 1 lies on the left side. Reverse winding and duplicate,
    // then move that side strictly past the sample.
    auto edge=[](double a)->Triangle{return {{a,.25,1},{a+.5,.25,1},{a,.75,1},0};};
    auto left=edge(.875),reverse=left;
    std::swap(reverse.a,reverse.b);
    auto tied=probe({left,reverse,back});
    auto gap=probe({edge(.875+0x1p-32),back});
    check(tied[1].face==0&&tied[1].depth==1&&gap[1].face==1&&gap[1].depth==2,
          "closed edge, tie order or subpixel gap");
    Triangle corner{{.125,.625,1},{.25,.625,1},{.125,.75,1},0};
    check(probe({corner,back})[2].face==0,"missed vertex contact");
    auto near=probe({plane(nearZ),plane(.5*nearZ)});
    auto far=probe({plane(farZ),plane(2*farZ)});
    auto sky=probe({plane(.5*nearZ),plane(2*farZ)});
    check(near[0].depth==nearZ&&far[0].depth==farZ&&sky[0].face==-1&&sky[0].depth==0,
          "closed clip slab or empty pick");
    check(g.edgeHits>0&&g.ties>0&&g.rejected>0,"missing pick control path");
    std::cout<<"pickControls tinyArea="<<2*h*h<<" keptByArea="<<kept<<" tinyWinner="<<small[0].face
             <<" edgeWinner="<<tied[1].face<<" gapWinner="<<gap[1].face
             <<" vertex=1 slab=1 sky=1\n";
}
} // namespace room::picks
