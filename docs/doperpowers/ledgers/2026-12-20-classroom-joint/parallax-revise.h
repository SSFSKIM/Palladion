#pragma once
// Private, single-shot, synchronous CPU probe. Input is three or six ordered
// Screen-only changes on one immutable room and the same two eye paths.
#include "parallax-bank.h"
#include "parallax-deps.h"
#include "parallax-retag.h"
#include "parallax-switch.h"
#include "parallax-edit-score.h"
#include <bitset>
#include <memory>

namespace room::refine {
namespace revision {
using Packet=pqbeam::repair::Bytes;
using Row=vector<pqbeam::Record>;

// Restore the original stream one slab at a time. A pose's address is
// its position in the FINAL chronology, not its order of arrival.
template<int N> struct Cursor {
    pqbeam::tape::Reader wire;
    Row rows=Row(sweep::count);
    int used=0;
    // Maximum completed slab capacity. Replacing an edge vector can
    // temporarily keep both allocations live inside restore().
    size_t peak=0;
    explicit Cursor(const Packet& p):wire{p,{}}{
        pqbeam::time::detail::header<N>(wire);
    }
    const Row& read(int f,int j){
        const int q=N==8?j/3:2*(j/3)+(j%3==2);
        check(j>=0&&j<24&&(j%3==1)==(N==8)&&used==f*N+q,"revision stream order");
        if(!q)for(auto& r:rows)r={};
        const auto tick=pqbeam::time::detail::restore(wire,f,q,rows);
        check(tick==(200+f)*duration+(2*j+1)*(duration/48),"revision donor tick");
        size_t cap=sizeof(*this)+sizeof(pqbeam::Record)*rows.capacity();
        for(const auto& r:rows)cap+=r.edges.capacity()*sizeof(pqbeam::Edge);
        peak=max(peak,cap);
        ++used;
        return rows;
    }
    void finish()const{
        check(used==2*N&&wire.data.empty(),"incomplete revision packet");
    }
};

template<class Link> struct Frame {
    array<Bank,24> light;
    Pair images;
    Link link;
    explicit Frame(int f):link(f){}
    size_t banks()const{
        size_t n=0;
        for(const auto& b:light)n+=b.bytes();
        return n;
    }
    size_t bytes()const{
        return sizeof(*this)-sizeof(light)-sizeof(link)+banks()+link.bytes()+
               sizeof(Image::Site)*(images.preview.data.capacity()+images.final.data.capacity());
    }
};

struct Damage {
    bitset<sweep::count> dirty;
    unsigned visited=0;
    long visible=0,reused=0;
    Dependencies deps;
    parallax::Geometry geometry;
    parallax::ExactLight shader;
    boundary::Integrator calc;

    void pose(const World& w,int f,int j,const Row& now,const Row* old,Bank& bank){
        check(!(visited&(1u<<j)),"repeated revision pose");
        visited|=1u<<j;
        vector<Pixel> sites;
        vector<joint::Input> rows;
        vector<bool> hard;
        bitset<sweep::count> hits,misses;
        for(int i=0;i<sweep::count;++i){
            const auto& r=now[i];
            const auto x=sweep::read(r);
            const double a=x.screen.a;
            check(a>=0&&a<=1&&(a==1||r.type!=pqbeam::Type::Zero),"invalid revision alpha");
            // The film also depends on packed paint and point alpha.
            // Owner-only changes do not alter either colour output.
            if(!old||(*old)[i].raw!=r.raw)dirty.set(i);
            if(a==1)continue;
            ++visible;
            if(old&&deps.reuse((*old)[i],r)){
                hits.set(i);++reused;
            }else{
                misses.set(i);dirty.set(i);
                sites.push_back(pixel(i));
                rows.push_back(x);
                hard.push_back(r.type==pqbeam::Type::Boundary);
            }
        }

        // A change of paint alone can require film but no bank rewrite.
        // A new cover must erase the old value, even with zero misses.
        if(old&&sites.empty()){
            bool covered=false;
            for(int i=0;i<sweep::count;++i)
                if(!hits[i]&&sweep::read((*old)[i]).screen.a<1){covered=true;break;}
            if(!covered)return;
        }
        const auto tick=(200+f)*duration+(2*j+1)*(duration/48);
        const auto c=parallax::pose(w,tick,200*duration);
        auto cells=geometry.solve(w,c,sites,rows,hard);
        Bank replacement;
        size_t k=0;
        for(int i=0;i<sweep::count;++i){
            Light x;
            if(hits[i])x=bank.get(i);
            if(misses[i]){
                auto& cell=cells.at(k);
                boundary::Mass m{};
                if(hard[k])m=calc.solve(sweep::edges(now[i]),cell.pieces);
                x=shader.shade(w,c,sites[k],cell.cut.whole,hard[k]?&m:nullptr);
                ++k;
            }
            replacement.put(i,x);
        }
        check(k==sites.size(),"unused primary hits");
        replacement.seal();
        bank=std::move(replacement);
    }
};

template<class Link,int Count> struct Shot {
    World world{cin};
    int version=0;
    array<Frame<Link>,2> frames{Frame<Link>(0),Frame<Link>(1)};
    unique_ptr<parallax::Retag> picks;
    Packet centres,sides;

    template<int N>
    void repair(Packet& prior,const char* path,array<Damage,2>& work){
        Packet packet=pqbeam::repairPacket(path);
        check(prior.empty()==(version==0),"missing revision donor");
        optional<Cursor<N>> prev;
        if(version)prev.emplace(prior);
        Cursor<N> next(packet);
        for(int f=0;f<2;++f)for(int j=0;j<24;++j)if((j%3==1)==(N==8)){
            const auto& rows=next.read(f,j);
            work[f].pose(world,f,j,rows,prev?&prev->read(f,j):nullptr,frames[f].light[j]);
        }
        next.finish();
        if(prev)prev->finish();
        cout<<"revisionSource r="<<version<<" group="<<N<<" now_B="<<packet.size()
            <<" prior_B="<<prior.size()<<" nowSlab_B="<<next.peak
            <<" priorSlab_B="<<(prev?prev->peak:0)<<'\n';
        prior.swap(packet);
    }

    // Re-read current packets rather than retaining every expanded row.
    // A one-step difference can split or join maximal runs anywhere:
    // restart that site's entire exposure from the original light values.
    void publish(bool final,const array<Damage,2>& work){
        Cursor<8> pilot(centres);
        optional<Cursor<16>> side;
        if(final)side.emplace(sides);
        const int n=final?24:8;
        for(int f=0;f<2;++f){
            const auto& d=work[f];
            auto& frame=frames[f];
            auto& image=final?frame.images.final:frame.images.preview;
            check(d.visited==(final?0xffffffu:0x492492u),"incomplete revision schedule");
            vector<int> ids;
            for(int i=0;i<sweep::count;++i)if(d.dirty[i])ids.push_back(i);
            vector<ink::TimeRuns> runs(ids.size(),ink::TimeRuns(n));
            ink::TimeBill bill;
            Tiny<16> view;
            for(int a=0;a<n;++a){
                const int j=final?a:3*a+1;
                const auto& rows=j%3==1?pilot.read(f,j):side->read(f,j);
                for(size_t k=0;k<ids.size();++k){
                    const int i=ids[k];
                    const auto state=sweep::read(rows[i]).screen;
                    runs[k].add(state,state.a<1?frame.light[j].get(i):Light{},bill,view);
                }
            }
            for(size_t k=0;k<ids.size();++k){
                auto& run=runs[k];
                image.data[ids[k]]={run.finish(bill,view),run.closedBase,run.closedEdit};
            }
            view.report(version,f,n,bill,"stream");
            bill.print(final?"updated24":"updated8");
            if(final)frame.link.finish(version,image,*picks);
            else frame.link.preview(version,image,*picks);
            check(d.visible==d.reused+d.shader.poses&&d.shader.poses==d.geometry.visible&&
                  d.reused==long(d.deps.hits)&&!d.geometry.bypass,"revision work mismatch");
            cout<<"revisionFilm r="<<version<<" frame="<<200+f<<" n="<<n
                <<" dirty="<<ids.size()<<" filmSteps="<<bill.steps<<" views="<<bill.views
                <<" visible="<<d.visible<<" reused="<<d.reused<<" fresh="<<d.shader.poses
                <<" owners="<<d.shader.owners<<" lit="<<d.shader.lit<<" bank_B="<<frame.banks()
                <<" resolve_B="<<runs.capacity()*sizeof(ink::TimeRuns)+ids.capacity()*sizeof(int)
                <<" link_B="<<frame.link.bytes()<<endl;
        }
        pilot.finish();
        if(side)side->finish();
        cout<<"revisionReplay r="<<version<<" n="<<n
            <<" read_B="<<centres.size()+(final?sides.size():0)
            <<" pilotSlab_B="<<pilot.peak<<" sideSlab_B="<<(side?side->peak:0)<<endl;
    }

    void stage(int r,const char* first,const char* extra,const function<void(bool)>& emit){
        check(version==r&&r<Count,"wrong revision");
        // Scratch for the edit-quality audit only; never consulted on
        // the update path. The paid pictures are replaced in place.
        optional<array<Pair,2>> before;
        if(r)before.emplace(array<Pair,2>{frames[0].images,frames[1].images});
        emit(false);
        const pqbeam::OpeningStream open(string(first)+".open");
        picks=make_unique<parallax::Retag>(world,open,picks.get());
        array<Damage,2> work;
        repair<8>(centres,first,work);
        publish(false,work);
        check(!filesystem::exists(extra),"premature revision side samples");
        cout<<"revisionReady r="<<r<<" frames=2 picks="<<2*sweep::count<<" newSides=0"<<endl;
        emit(true);
        repair<16>(sides,extra,work);
        publish(true,work);
        const size_t held=sizeof(*this)-sizeof(frames)-sizeof(world)+centres.capacity()+
                          sides.capacity()+picks->bytes()+frames[0].bytes()+frames[1].bytes();
        cout<<"revisionSealed r="<<r<<" banks_B="<<frames[0].banks()+frames[1].banks()
            <<" packets_B="<<centres.capacity()+sides.capacity()<<" tags_B="<<picks->bytes()
            <<" heldExWorld_B="<<held<<endl;

        // Independent full decode, cold stock geometry, fresh All lighting,
        // maximal chronological film and scalar picks. Compare even the
        // auxiliary lanes, replacements hidden by RGB8 and every bank slot.
        picks->verify(world,open);
        Split all(first);
        all.sides.emplace(extra);
        vector<Pixel> sites;
        for(int i=0;i<sweep::count;++i)sites.push_back(pixel(i));
        for(int f=0;f<2;++f){
            const auto& d=work[f];
            d.deps.print(r,f);
            d.geometry.print();
            d.shader.print("revision",200+f);
            const auto& frame=frames[f];
            frame.images.preview.compare(fresh(world,all,sites,f,8,"audit8"));
            frame.images.final.compare(fresh(world,all,sites,f,24,"audit24",
                [&](int j,int i,const Light& ref){
                    check(parallax::sameLight(frame.light[j].get(i),ref),"retained response drift");
                }));
            if(before)editScore(r,f,(*before)[f],frame.images);
        }
        cout<<"revisionExact r="<<r<<" lights="<<2*24*sweep::count
            <<" sitesPerRate="<<2*sweep::count<<" rates=8,24 channels=12 mismatches=0"<<endl;
        ++version;
    }
};
} // namespace revision
} // namespace room::refine

using RevisionStage=std::function<void(int,const char*,const char*,const std::function<void(bool)>&)>;
template<class Link,int Count>
static void sequence(const std::function<void(int,const RevisionStage&)>& next){
    room::refine::revision::Shot<Link,Count> shot;
    const RevisionStage stage=[&](int r,const char* a,const char* b,const auto& emit){
        shot.stage(r,a,b,emit);
    };
    for(int r=0;r<Count;++r)next(r,stage);
    room::check(shot.version==Count,"missing publication");
}
void revisionPlayback(int count,const std::function<void(int,const RevisionStage&)>& next){
    using namespace room::refine;
    if(count==6){
        sequence<Switch,6>(next);
        switchControls();
    }else{
        room::check(count==3,"wrong revision count");
        sequence<Update,3>(next);
    }
    dependencyControls();
    bankControls();
    tinyControls();
    updateControls();
}
