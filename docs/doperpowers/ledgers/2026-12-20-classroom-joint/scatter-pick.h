#pragma once
// Private CPU lane-zero requests after compact.h. Japanese Classroom
// by NovaZeeke via Benedikt Bitterli (CC BY 3.0); retain staged licence.
#include <bit>
#include <numeric>
#include <span>

namespace room::scatter {
namespace scatter_pick_detail {
namespace pd=picks::detail;
struct Bill {
    picks::Bill sign;
    long calls=0,empty=0,packets=0,rankTests=0,boxPoints=0,leafPackets=0;
    long admitted=0,flat=0,candidates=0,pointDots=0,capChecks=0,setups=0;
    size_t peakIndex=0,peakOutput=0;
};

// Hull of the padded, rounded index.h slab tests. At positive depth,
// a strictly positive lower coordinate requires a positive direction;
// the largest direction gives the earliest possible entry. Reflect for
// a negative upper coordinate. An exit bound applies to every ray only
// if all directions on the axis have the same strict sign. Otherwise
// omit it (in particular do not divide by a zero endpoint). Each bound
// divides the original padded value by an actual direction component,
// not an approximate reciprocal. Equality can still win an ordinal tie.
inline bool possible(const Box& box,V eye,const Box& dir,double high,Bill& bill){
    ++bill.sign.boxes;
    double low=nearZ;
    for(int k=0;k<3;++k){
        ++bill.sign.slabAxes;
        const double l=box.lo[k]-eye[k]-1e-9,r=box.hi[k]-eye[k]+1e-9;
        const double a=dir.lo[k],b=dir.hi[k];
        if(l>0){
            if(b<=0)return false;
            low=std::max(low,l/b);
        }else if(r<0){
            if(a>=0)return false;
            low=std::max(low,r/a);
        }
        if(a>0)high=std::min(high,r/a);
        else if(b<0)high=std::min(high,l/b);
        if(low>high)return false;
    }
    return true;
}

struct Packet {
    static constexpr int width=16;
    const pd::Scene& scene;
    const Camera& camera;
    Bill& bill;
    std::array<V,width> rays;
    std::array<Hit,width> best;
    std::array<int,width> active;
    Box directions;
    double high=farZ;
    int n=0;

    // Same determinant order, closed edges and two-sided depth as
    // nearest. The primitive's three crosses and numerator are shared.
    void test(const pd::Primitive& t,int lane){
        auto& b=bill.sign;
        ++b.tests;
        const V v=rays[lane];
        const double i=dot(v,t.edge[0]),k=dot(v,t.edge[1]);
        bill.pointDots+=2;
        if((i<0&&k>0)||(i>0&&k<0))return;
        const double h=dot(v,t.edge[2]);
        ++bill.pointDots;
        if((i<0||k<0||h<0)&&(i>0||k>0||h>0))return;
        const double sum=i+k+h;
        if(sum==0)return;
        const double depth=t.numerator/sum;
        if(!(depth>=nearZ&&depth<=farZ))return;
        ++b.hits;
        b.edgeHits+=i==0||k==0||h==0;
        auto& old=best[lane];
        b.ties+=old.face>=0&&depth==old.depth;
        if(old.face<0||depth<old.depth||(depth==old.depth&&t.id<old.face)){
            old={t.id,depth};
            ++b.writes;
        }
    }

    void visit(int at){
        const auto& node=scene.tree[at];
        const V eye=camera.eye;
        if(!possible(node.box,eye,directions,high,bill))return;
        if(node.right){
            visit(at+1);
            visit(node.right);
            return;
        }

        // Exact per-lane leaf entry before processing *any* face.
        // Ancestors enclose the leaf, and their earlier depth caps were
        // at least as loose. Don't re-test after an intra-leaf update.
        auto& b=bill.sign;
        ++bill.leafPackets;
        Box hull;
        int m=0;
        for(int k=0;k<n;++k){
            ++b.leafChecks;
            if(!pd::entered(node.box,eye,rays[k],best[k]))continue;
            active[m++]=k;
            hull.add(rays[k]);
        }
        if(!m)return;
        bill.admitted+=m;
        const long before=b.writes;
        for(int j=node.begin;j<node.end;++j){
            const int id=scene.indices[j];
            const auto& tri=scene.triangles[id];
            ++b.faces;
            bill.candidates+=m;
            if(dot2(cross(tri.b-tri.a,tri.c-tri.a))==0){bill.flat+=m;continue;}
            ++bill.setups;
            const pd::Primitive t(tri,eye,id,at);
            // Only opposing strict signs over all actual leaf rays
            // permit rejection. Weak agreement is NOT a hit shortcut.
            if(m>=3 && !t.classify(hull,b)){b.rejected+=m;continue;}
            for(int k=0;k<m;++k)test(t,active[k]);
        }
        if(b.writes!=before){
            high=0;
            for(int k=0;k<n;++k){
                ++bill.capChecks;
                if(best[k].face<0){high=farZ;break;}
                high=std::max(high,best[k].depth);
            }
        }
    }
};

inline std::vector<Hit> solve(const pd::Scene& scene,const Camera& c,
                              const std::vector<Pixel>& sites,Bill& bill){
    ++bill.calls;
    if(sites.empty()){++bill.empty;return {};}
    check(sites.size()<=16200,"scatter opening extent");
    for(auto [x,y]:sites)
        check(x>=0&&x<Camera::width&&y>=0&&y<Camera::height,"scatter opening pixel");
    std::vector<Hit> out(sites.size());
    std::vector<int> order(sites.size());
    std::iota(order.begin(),order.end(),0);
    bill.sign.sites+=long(sites.size());
    bill.peakIndex=std::max(bill.peakIndex,order.capacity()*sizeof(int));
    bill.peakOutput=std::max(bill.peakOutput,out.capacity()*sizeof(Hit));

    // A global x-major range spans almost the entire image height on
    // this grid. Partition indices by the wider screen extent instead.
    // Only exact rounded rays, never the split plane, admit geometry.
    auto split=[&](auto&& self,std::span<int> ids)->void {
        if(ids.size()<=Packet::width){
            ++bill.packets;
            Packet q{scene,c,bill,{},{},{},{}};
            for(int i:ids){
                const auto v=motion_detail::rayAt(c,sites[i],motion_detail::lanes[0]);
                q.directions.add(v);
                q.rays[q.n++]=v;
            }
            q.visit(0);
            for(int k=0;k<q.n;++k){
                out[ids[k]]=q.best[k];
                bill.sign.sky+=q.best[k].face<0;
            }
            return;
        }
        int l=Camera::width,t=Camera::height,r=0,b=0;
        for(int i:ids){
            auto [x,y]=sites[i];
            l=std::min(l,x);r=std::max(r,x);
            t=std::min(t,y);b=std::max(b,y);
        }
        bill.boxPoints+=long(ids.size());
        const bool byX=r-l>=b-t;
        const auto mid=ids.size()/2;
        std::nth_element(ids.begin(),ids.begin()+mid,ids.end(),[&](int i,int j){
            ++bill.rankTests;
            const int a=byX?sites[i].first:sites[i].second;
            const int z=byX?sites[j].first:sites[j].second;
            return a==z?i<j:a<z;
        });
        self(self,ids.first(mid));
        self(self,ids.subspan(mid));
    };
    split(split,std::span<int>(order));
    return out;
}
} // namespace scatter_pick_detail

class Open {
    scatter_pick_detail::Bill bill;
public:
    std::vector<Hit> solve(const World& w,int f,const std::vector<Pixel>& p){
        check(f==0||f==1,"scatter opening frame");
        return scatter_pick_detail::solve({w.triangles,w.indices,w.tree},Camera(59+f),p,bill);
    }
    void print(const char* label)const{
        const auto& b=bill.sign;
        check(b.tests+b.rejected+bill.flat==bill.candidates&&b.sky<=b.sites,
              "scatter opening accounting");
        std::cout<<"scatterPick stage="<<label<<" calls="<<bill.calls<<" empty="<<bill.empty
                 <<" rays="<<b.sites<<" sky="<<b.sky<<" packets="<<bill.packets
                 <<" boxes="<<b.boxes+b.leafChecks<<" hullBoxes="<<b.boxes
                 <<" hullAxes="<<b.slabAxes<<" leafPackets="<<bill.leafPackets
                 <<" leafChecks="<<b.leafChecks<<" entered="<<bill.admitted
                 <<" candidates="<<bill.candidates<<" flat="<<bill.flat
                 <<" signRejected="<<b.rejected<<" tests="<<b.tests
                 <<" hits="<<b.hits<<" writes="<<b.writes<<" ties="<<b.ties
                 <<" edges="<<b.edgeHits<<'\n';
        std::cout<<"scatterPickWork stage="<<label<<" partitionPoints="<<bill.boxPoints
                 <<" rankTests="<<bill.rankTests<<" capChecks="<<bill.capChecks
                 <<" faces="<<b.faces<<" faceSetups="<<bill.setups<<" ranges="<<b.ranges
                 <<" signDots="<<b.signDots
                 <<" testDots="<<bill.pointDots<<" peakIndex_B="<<bill.peakIndex
                 <<" packet_B="<<(bill.packets?sizeof(scatter_pick_detail::Packet):0)
                 <<" peakOutput_B="<<bill.peakOutput<<" counters_B="<<sizeof(*this)
                 <<" retainedHits_B=0\n";
    }
};

inline void pickControls(){
    namespace d=scatter_pick_detail;
    Camera c(0);
    c.eye={};c.focal=1;c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};
    const Pixel p{960,540},sky{953,535};
    d::Bill bill;
    auto solve=[&](const std::vector<Triangle>& tris,const std::vector<Pixel>& sites){
        // Two leaves: higher ordinals first, unlike the tie rule.
        std::vector<int> ids(tris.size());
        std::iota(ids.rbegin(),ids.rend(),0);
        std::vector<Node> tree(3);
        const int n=int(ids.size());
        tree[0].end=n;tree[0].right=2;
        tree[1].end=n/2;tree[2].begin=n/2;tree[2].end=n;
        for(auto& node:tree)for(int i=node.begin;i<node.end;++i){
            const auto& t=tris[ids[i]];
            node.box.add(t.a);node.box.add(t.b);node.box.add(t.c);
        }
        return d::solve({tris,ids,tree},c,sites,bill);
    };
    auto plane=[](double z)->Triangle{
        return {{0,0,z},{4,0,z},{0,4,z},0};
    };
    auto edge=[](double x)->Triangle{
        return {{x,0,1},{x+.5,0,1},{x,.25,1},0};
    };
    const auto left=edge(.375);
    auto back=left;
    std::swap(back.b,back.c);
    check(solve({left,back},{}).empty(),"nonempty scatter response");
    std::vector<Pixel> sites;
    for(int j=0;j<47;++j)sites.push_back(j%3 ? p : sky);
    const auto hits=solve({left,back},sites);
    check(hits.size()==sites.size(),"lost scatter request");
    for(size_t j=0;j<hits.size();++j){
        const bool miss=sites[j]==sky;
        check(hits[j].face==(miss?-1:0)&&revision::same(hits[j].depth,miss?0.:1.),
              "scatter order, closed edge, reverse tie or sky");
    }
    check(bill.sign.ties>0&&bill.sign.edgeHits>0,"unexercised scatter tie");
    const auto gap=solve({edge(.375+0x1p-32),plane(2)},{p});
    check(gap[0].face==1&&gap[0].depth==2,"scatter gap");
    // No aperture-area cutoff. A degenerate triangle cannot win.
    constexpr double x=.375,y=.125,h=0x1p-24;
    Triangle tiny{{x-h,y-h,1},{x+h,y-h,1},{x,y+h,1},0};
    Triangle flat{{0,0,.5},{1,1,.5},{2,2,.5},0};
    const auto small=solve({flat,tiny,plane(2)},{p});
    check(small[0].face==1&&small[0].depth==1,"scatter tiny or flat");
    auto remote=[](double z)->Triangle{
        return {{0,0,z},{4096,0,z},{0,4096,z},0};
    };
    check(solve({plane(nearZ),plane(.5*nearZ)},{p})[0].depth==nearZ&&
          solve({remote(farZ),remote(2*farZ)},{p})[0].depth==farZ&&
          solve({plane(.5*nearZ),remote(2*farZ)},{p})[0].face<0,"scatter clip planes");
    // All rays enter both leaf boxes but strictly miss the triangles.
    const auto outside=solve({plane(1),plane(1)},{{963,543},{962,543},{963,542}});
    check(bill.sign.rejected>0&&std::all_of(outside.begin(),outside.end(),
          [](Hit h){return h.face<0&&revision::same(h.depth,0.);}),"scatter sign cull");

    // Exact axis, negative direction, mixed-sign packet, closed depth
    // cap and a single-ULP tighter cap. Compare to scalar leaf entry.
    for(double dx:{-1.,0.,1.})for(double z:{1.,std::nextafter(1.,0.)}){
        const V ray{dx,0,1};
        Box box;
        box.add({dx,0,1.+1e-9});
        box.add({dx,0,2.});
        Box dirs;dirs.add(ray);
        const bool scalar=picks::detail::entered(box,{},ray,Hit{7,z});
        check(d::possible(box,{},dirs,z,bill)==scalar,"scatter singleton slab");
        dirs.add({-dx,.5,1});
        check(!scalar||d::possible(box,{},dirs,z,bill),"scatter interval rejected ray");
    }
    std::cout<<"scatterPickControls empty=1 order=1 duplicate=1 sky=1 edge=1 tie=1 gap=1"
               " tiny=1 clip=1 sign=1 axis=1 depthCap=1\n";
}
} // namespace room::scatter
