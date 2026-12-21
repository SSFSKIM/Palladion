#pragma once
// Private CPU study after parallax-display.h. NovaZeeke's Japanese
// Classroom via Benedikt Bitterli (CC BY 3.0); retain the staged licence.
namespace room::parallax {
namespace retag_detail {
using Selection=OpeningPicks::Selection;
using Frame=std::array<Selection,sweep::count>;

// A new Screen label wins without even reading the donor. Only the
// previous published namespace can prove an underlying ID available.
struct Queue {
    static_assert(sweep::count<=UINT16_MAX);
    std::array<std::uint16_t,sweep::count> pending;
    int size=0,screen=0,reused=0,sky=0;

    Queue(const auto& label,const Frame* prior,Frame& out) {
        for(int i=0;i<sweep::count;++i) {
            if(const auto id=label(i)) {
                out[i]={id,true};
                ++screen;
            } else if(prior&&!(*prior)[i].screen) {
                out[i]=(*prior)[i];
                ++reused;
                sky+=out[i].id==0;
            } else pending[size++]=std::uint16_t(i);
        }
    }
};

inline void build(const World& w,const pqbeam::OpeningStream& open,int f,
                  const Frame* prior,Frame& out,const char* role) {
    const auto t=open.opening(f);
    check(pick_detail::valid(t,f),"retag requires actual shot opening");
    const Queue q([&](int i){return open.label(i,f);},prior,out);
    pick_detail::Packet packet;
    int sky=q.sky;
    if(q.size) {
        const auto c=parallax::pose(w,t,pick_detail::epoch);
        packet.requests.reserve(q.size);
        for(int j=0;j<q.size;++j) {
            const int i=q.pending[j];
            const auto ray=motion_detail::rayAt(c,sweep::pixel(i),motion_detail::lanes[0]);
            packet.requests.push_back({ray,i});
        }
        packet.solve(w,c.eye);
        for(const auto& r:packet.requests) {
            out[r.index]=pick_detail::chooseTag(0,r.hit);
            sky+=r.hit.face<0;
        }
    }
    const auto& b=packet.work;
    const int clear=sweep::count-q.screen;
    check(q.reused+int(packet.requests.size())==clear,"retag census");
    std::cout<<"retagTap role="<<role<<" frame="<<200+f<<" tick="<<t
             <<" labels="<<sweep::count<<" screen="<<q.screen<<" underlyingOrSky="<<clear
             <<" sky="<<sky<<" priorTagReads="<<(prior?clear:0)<<" reused="<<q.reused
             <<" reveals="<<(prior?q.size:0)<<" rays="<<q.size<<" poses="<<(q.size!=0)
             <<" spanNodes="<<packet.spans.size()<<" boxes="<<b.boxes<<" axes="<<b.slabAxes
             <<" faces="<<b.faces<<" ranges="<<b.ranges<<" signDots="<<b.signDots
             <<" rejected="<<b.rejected<<" emitted="<<b.emitted<<" tests="<<b.tests
             <<" hits="<<b.hits<<" leafChecks="<<b.leafChecks<<" blocked="<<b.blocked
             <<" writes="<<b.writes<<" ties="<<b.ties<<" edgeHits="<<b.edgeHits
             <<" label_B="<<sweep::count*sizeof(std::uint32_t)<<" output_B="<<sizeof(out)
             <<" priorSlot_B="<<(prior?clear*sizeof(Selection):0)
             <<" queued_B="<<q.size*sizeof(q.pending[0])<<" scratch_B="<<sizeof(q)+packet.bytes()<<'\n';
}

// Post-seal. A clear sky is a reusable result, not a missing entry.
// An intervening cover must erase the right to reuse even when the
// Screen entity is numerically identical to the old triangle ID.
inline void controls() {
    Frame a{},b{},c{};
    a[0]={7,false}; a[1]={0,false}; a[2]={12,true}; a[3]={41,true}; a.back()={99,false};
    Queue cover([](int i)->std::uint32_t {
        return i==0?7:i==2?99:i==3?UINT32_MAX:0;
    },&a,b);
    check(!cover.size&&b[0]==Selection{7,true}&&b[1]==Selection{0,false}&&
          b[2]==Selection{99,true}&&b[3]==Selection{UINT32_MAX,true},"retag cover or sky");
    Queue clear([](int){return 0u;},&b,c);
    check(clear.size==3&&clear.pending[0]==0&&clear.pending[1]==2&&clear.pending[2]==3&&
          c[1]==Selection{0,false}&&c.back()==Selection{99,false},"retag stale reveal");
    Queue cold([](int){return 0u;},nullptr,c);
    check(cold.size==sweep::count&&cold.pending.back()==sweep::count-1,"retag cold clear");
    std::cout<<"retagControls sky=1 collision=1 max=1 reveals=3 cold="<<cold.size<<'\n';
}
} // namespace retag_detail

// A single immutable World outlives the whole Screen-only edit chain.
// The two eyes differ, but each frame's opening, optics and lane are
// fixed across revisions. No donor link or hidden depth survives.
class Retag {
    const World* world;
    std::array<retag_detail::Frame,2> selected;
public:
    using Selection=OpeningPicks::Selection;
    const Selection& at(size_t i,int f) const {return selected.at(f).at(i);}
    size_t bytes() const {return sizeof(*this);}

    Retag(const World& w,const pqbeam::OpeningStream& open,const Retag* prior):world(&w) {
        check(!prior||prior->world==world,"retag donor from another world");
        const char* role=prior?"update":"cold";
        for(int f=0;f<2;++f)
            retag_detail::build(w,open,f,prior?&prior->selected[f]:nullptr,selected[f],role);
        std::cout<<"retagPublished role="<<role<<" tags="<<2*sweep::count
                 <<" held_B="<<bytes()<<" prior_B="<<(prior?prior->bytes():0)
                 <<" retainedHiddenHits_B=0"<<std::endl;
    }

    // Only after both publications. Compare against both a fresh sparse
    // packet (like-for-like bill) and scalar BVH selection, never consulting
    // the prior for either. CLOCK48 independently binds the Screen input.
    void verify(const World& w,const pqbeam::OpeningStream& open) const {
        check(world==&w,"retag audit world");
        retag_detail::controls();
        RayBill scalar;
        long screen=0,sky=0;
        for(int f=0;f<2;++f) {
            retag_detail::Frame fresh;
            retag_detail::build(w,open,f,nullptr,fresh,"auditCold");
            const auto camera=parallax::pose(w,(200+f)*sweep::duration,200*sweep::duration);
            for(int i=0;i<sweep::count;++i) {
                const auto label=open.label(i,f);
                Selection expected{label,label!=0};
                if(label)++screen;
                else {
                    const auto ray=camera.ray(918+i/90+.375,344+i%90+.125);
                    const auto hit=nearest(w,camera,ray,scalar);
                    expected.id=std::uint32_t(hit.face+1);
                    sky+=hit.face<0;
                }
                const auto got=at(i,f);
                if(got!=expected||fresh[i]!=expected) {
                    std::cerr<<"retagMismatch frame="<<200+f<<" site="<<i<<" expected="
                             <<expected.screen<<':'<<expected.id<<" paid="<<got.screen<<':'<<got.id
                             <<" cold="<<fresh[i].screen<<':'<<fresh[i].id<<std::endl;
                    throw std::runtime_error("opening repair mismatch");
                }
            }
        }
        check(screen+scalar.rays==2*sweep::count,"retag audit incomplete");
        scalar.print("retagScalar");
        std::cout<<"retagExact tags="<<2*sweep::count<<" screen="<<screen<<" sky="<<sky
                 <<" underlyingOrSky="<<scalar.rays<<" mismatches=0"<<std::endl;
    }
};
} // namespace room::parallax
