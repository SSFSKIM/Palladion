#pragma once
// Private after parallax-geometry.h. NovaZeeke's Japanese Classroom,
// Mitsuba adaptation by Benedikt Bitterli, CC BY 3.0. Keep the licence.
// Opening labels and true start ticks only; no film, support or sensor
// correspondence. This result is shared by the two colour publications.
namespace room::parallax {
namespace pick_detail {
namespace detail=picks::detail;
using Tick=std::int64_t;
constexpr Tick epoch=200*sweep::duration;
inline bool valid(Tick tick,int f) {
    return (f==0||f==1)&&tick==epoch+f*sweep::duration;
}
struct Selection {
    std::uint32_t id;
    bool screen;
    bool operator==(const Selection&) const=default;
};
inline Selection chooseTag(std::uint32_t label,Hit hit) {
    if(label)return {label,true};
    return {std::uint32_t(hit.face+1),false};
}

// One sparse packet per eye. Bound actual lane-zero rays, not shutter
// cells, and never share a triangle plane or incumbent across eyes.
struct Packet {
    struct Query { V ray; int index; int leaf=-1; Hit hit{}; };
    std::vector<Query> requests;
    std::vector<detail::Span> spans;
    picks::Bill work;

    int split(int l,int r) {
        const int i=int(spans.size());
        spans.push_back({Box{},l,r});
        Box hull;
        if(r-l<=4) {
            for(int k=l;k<r;++k)hull.add(requests[k].ray);
        } else {
            const int m=(l+r)/2;
            const int a=split(l,m),b=split(m,r);
            spans[i].left=a;spans[i].right=b;
            for(int j:{a,b}) {
                hull.add(spans[j].directions.lo);
                hull.add(spans[j].directions.hi);
            }
        }
        spans[i].directions=hull;
        return i;
    }

    // Match the closed edge, inclusive slab and ordinal rules of
    // index.h:nearest. Only a potential winning hit needs its leaf
    // entry test; the incumbent can only get closer. A leaf that
    // produced the incumbent already passed at entry.
    void test(const Box& box,V eye,const detail::Primitive& tri,Query& q) {
        ++work.tests;
        const double i=dot(q.ray,tri.edge[0]),k=dot(q.ray,tri.edge[1]),h=dot(q.ray,tri.edge[2]);
        if((i<0||k<0||h<0)&&(i>0||k>0||h>0))return;
        const double sum=i+k+h;
        if(sum==0)return;
        const double depth=tri.numerator/sum;
        if(!(depth>=nearZ&&depth<=farZ))return;
        ++work.hits;
        work.edgeHits+=i==0||k==0||h==0;
        work.ties+=q.hit.face>=0&&depth==q.hit.depth;
        if(q.hit.face>=0&&(depth>q.hit.depth||(depth==q.hit.depth&&tri.id>=q.hit.face)))return;
        if(q.leaf!=tri.leaf) {
            ++work.leafChecks;
            if(!detail::entered(box,eye,q.ray,q.hit)){++work.blocked;return;}
        }
        q.hit={tri.id,depth};q.leaf=tri.leaf;++work.writes;
    }
    void distribute(int i,const Box& box,V eye,const detail::Primitive& tri) {
        const auto& s=spans[i];
        int state=tri.classify(s.directions,work);
        if(!state){++work.rejected;return;}
        if(state==1&&s.left>=0) {
            distribute(s.left,box,eye,tri);distribute(s.right,box,eye,tri);
            return;
        }
        ++work.emitted;work.full+=state==2;
        for(int j=s.begin;j<s.end;++j)test(box,eye,tri,requests[j]);
    }
    void solve(const World& w,V eye) {
        if(requests.empty())return;
        spans.reserve(2*requests.size());
        split(0,int(requests.size()));
        auto visit=[&](auto&& self,int at)->void {
            const auto& node=w.tree[at];
            if(!detail::possible(node.box,eye,spans[0].directions,work))return;
            if(node.right){self(self,at+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j) {
                ++work.faces;
                const int id=w.indices[j];
                const auto& t=w.triangles[id];
                if(dot2(cross(t.b-t.a,t.c-t.a))==0)continue;
                distribute(0,node.box,eye,detail::Primitive(t,eye,id,at));
            }
        };
        visit(visit,0);
    }
    size_t bytes() const {
        return sizeof(*this)+requests.capacity()*sizeof(Query)+spans.capacity()*sizeof(detail::Span);
    }
};

inline void controls() {
    check(valid(epoch,0)&&valid(epoch+sweep::duration,1)&&!valid(epoch+1,0)&&
          !valid(epoch,1)&&!valid(epoch+sweep::duration/16,0),"opening clock guard");
    check(chooseTag(0,{})==Selection{0,false}&&chooseTag(7,{6,1})==Selection{7,true}&&
          chooseTag(0,{6,1})==Selection{7,false},"sky or tag collision");
    Packet packet;
    Packet::Query q{{.375,.125,1},0};
    Triangle a{{.375,0,1},{.625,0,1},{.375,.25,1},0};
    Box box;box.add(a.a);box.add(a.b);box.add(a.c);
    packet.test(box,{},detail::Primitive(a,{},9,1),q);
    std::swap(a.b,a.c);
    packet.test(box,{},detail::Primitive(a,{},4,2),q);
    check(q.hit.face==4&&q.hit.depth==1&&packet.work.ties==1&&packet.work.edgeHits==2,
          "lost opening tie or edge");
    std::cout<<"pickTapControls sky=1 tagCollision=1 edge=1 reversedTie=1 wrongTime=1\n";
}
} // namespace pick_detail

class OpeningPicks {
public:
    using Selection=pick_detail::Selection;
private:
    using Frame=std::array<Selection,sweep::count>;
    std::array<Frame,2> selected{};
    // Write-only until verification. Never consulted for selection.
    std::array<std::array<double,sweep::count>,2> depths{};
public:
    size_t bytes() const {return sizeof(selected);}
    size_t auditBytes() const {return sizeof(depths);}
    const Selection& at(size_t i,int f) const {return selected.at(f).at(i);}

    OpeningPicks(const World& w,const auto& opening) {
        for(int f=0;f<2;++f) {
            const auto t=opening.opening(f);
            check(pick_detail::valid(t,f),"not the SDK opening");
            const auto c=parallax::pose(w,t,pick_detail::epoch);
            pick_detail::Packet packet;
            packet.requests.reserve(sweep::count);
            long screen=0,sky=0;
            for(int i=0;i<sweep::count;++i) {
                const auto stock=opening.label(i,f);
                if(stock) {
                    ++screen;
                    selected[f][i]={stock,true};
                } else {
                    const auto ray=motion_detail::rayAt(c,sweep::pixel(i),motion_detail::lanes[0]);
                    packet.requests.push_back({ray,i});
                }
            }
            packet.solve(w,c.eye);
            for(const auto& q:packet.requests) {
                selected[f][q.index]=pick_detail::chooseTag(0,q.hit);
                depths[f][q.index]=q.hit.depth;
                sky+=q.hit.face<0;
            }
            const auto& b=packet.work;
            check(screen+long(packet.requests.size())==sweep::count,"opening pick accounting");
            std::cout<<"pickTap frame="<<200+f<<" tick="<<t<<" labels="<<sweep::count
                     <<" screen="<<screen<<" rays="<<packet.requests.size()<<" sky="<<sky
                     <<" spanNodes="<<packet.spans.size()<<" boxes="<<b.boxes<<" axes="<<b.slabAxes
                     <<" faces="<<b.faces<<" ranges="<<b.ranges<<" signDots="<<b.signDots
                     <<" rejected="<<b.rejected<<" emitted="<<b.emitted<<" tests="<<b.tests
                     <<" hits="<<b.hits<<" leafChecks="<<b.leafChecks<<" blocked="<<b.blocked
                     <<" writes="<<b.writes<<" ties="<<b.ties<<" edgeHits="<<b.edgeHits
                     <<" scratch_B="<<packet.bytes()<<'\n';
        }
        std::cout<<"pickPublished tags="<<2*sweep::count<<" published_B="<<bytes()
                 <<" auditDepth_B="<<auditBytes()<<" retainedHiddenHits_B=0"<<std::endl;
    }

    // Audit only, after BOTH publications. The driver separately
    // binds all opening labels against the actual dense CLOCK48 input.
    void verify(const World& w,const auto& opening,const pqbeam::time::ClockReader<8>& centres) const {
        using namespace pick_detail;
        pick_detail::controls();
        std::vector<Pixel> sites;
        for(int i=0;i<sweep::count;++i)sites.push_back(sweep::pixel(i));
        picks::Bill exact,late;
        RayBill direct;
        long screen=0,sky=0,under=0,wrongScreen=0,wrongEye=0,wrongBoth=0;
        long lost=0,gained=0,retagged=0,depthOnly=0,firstWitness=-1;
        for(int f=0;f<2;++f) {
            const Tick t=opening.opening(f),u=centres.tick(f,0);
            check(valid(t,f)&&u==t+sweep::duration/16&&!valid(u,f),"wrong pick control time");
            const auto c=parallax::pose(w,t,epoch),d=parallax::pose(w,u,epoch);
            check(!camera_detail::bits(c.eye,d.eye)&&camera_detail::optics(c,d)&&c.cx==d.cx,
                  "first centre did not move the pinhole");
            // All sites, even those with nonzero Screen labels. The
            // four-lane solver checks each lane against scalar nearest.
            const auto base=exact.solve(w,c,sites);
            const auto shifted=late.solve(w,d,sites);
            for(int i=0;i<sweep::count;++i) {
                const auto id=opening.label(i,f),proxy=centres.at(i,f,0).owner;
                const auto a=base[i][0],b=shifted[i][0];
                if(!id) {
                    // Price the stronger reference too: no hidden
                    // queries and no extra lanes, but ordinary BVH.
                    const auto h=nearest(w,c,motion_detail::rayAt(c,sites[i],motion_detail::lanes[0]),direct);
                    check(h.face==a.face&&camera_detail::bits(h.depth,a.depth),"pick reference drift");
                }
                const Selection truth=id?Selection{id,true}:Selection{std::uint32_t(a.face+1),false};
                const bool depthOK=id||camera_detail::bits(depths[f][i],a.depth);
                if(at(i,f)!=truth||!depthOK) {
                    std::cerr<<"pickMismatch frame="<<200+f<<" xy="<<sites[i].first<<","<<sites[i].second
                             <<" tag="<<at(i,f).screen<<":"<<at(i,f).id<<" expected="
                             <<truth.screen<<":"<<truth.id<<" depthOK="<<depthOK<<std::endl;
                    throw std::runtime_error("moving opening mismatch");
                }
                screen+=id!=0;under+=!id;sky+=!id&&a.face<0;
                lost+=id&&!proxy;gained+=!id&&proxy;retagged+=id&&proxy&&id!=proxy;
                const bool s=chooseTag(proxy,a)!=truth,e=chooseTag(id,b)!=truth;
                wrongScreen+=s;wrongEye+=e;wrongBoth+=chooseTag(proxy,b)!=truth;
                depthOnly+=!id&&a.face==b.face&&!camera_detail::bits(a.depth,b.depth);
                if(firstWitness<0&&e) {
                    firstWitness=i;
                    std::cout<<"pickEyeWitness frame="<<200+f<<" xy="<<sites[i].first<<","<<sites[i].second
                             <<" start="<<t<<" centre="<<u<<" face="<<a.face<<" laterFace="<<b.face
                             <<" depth="<<a.depth<<" laterDepth="<<b.depth<<'\n';
                }
            }
        }
        check(screen+under==2*sweep::count&&direct.rays==under&&
              exact.matched==8*sweep::count&&late.matched==exact.matched,
              "incomplete moving opening census");
        std::cout<<"pickWrongTime screenOnly="<<wrongScreen<<" lost="<<lost<<" gained="<<gained
                 <<" retagged="<<retagged<<" poseOnly="<<wrongEye
                 <<" poseSameIDChangedDepth="<<depthOnly<<" both="<<wrongBoth
                 <<" firstMidLanes="<<late.matched<<std::endl;
        check(wrongScreen==lost+gained+retagged&&wrongScreen&&wrongEye&&wrongBoth,
              "vacuous first-midpoint controls");
        direct.print("pickLabelFirstControl");
        exact.print();late.print();
        std::cout<<"pickExact tags="<<screen+under<<" screen="<<screen<<" underlyingOrSky="<<under
                 <<" sky="<<sky<<" depthChecked="<<under<<" fullLanes="<<exact.matched
                 <<" mismatches=0"<<std::endl;
    }
};
} // namespace room::parallax
