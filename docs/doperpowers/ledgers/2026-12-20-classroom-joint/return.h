#pragma once
// Private, in-process history for a single editor and one keyboard
// cursor. Two adjacent edits only. Failure after a store commit kills
// this invocation, not a transaction spanning the entire renderer.
#include "return-light.h"
#include "return-order.h"
#include "return-pick.h"
#include "return-view.h"
#ifdef PQ_SCRUB
#include "return-seek.h"
#endif
#include <bitset>

namespace room::scatter {
namespace history {
using Store=pqbeam::Store;
struct Edge {
    Store::EdgeLog source;
    OrderLog order;
    LightLog light;
    PickLog picks;
    ViewLog view;

    size_t bytes()const{
        return sizeof(*this)+source.bytes()-sizeof(source)+order.bytes()-sizeof(order)
             +light.bytes()-sizeof(light)+picks.bytes()-sizeof(picks)+view.bytes()-sizeof(view);
    }
    void report(const char* label)const{
        source.print(label);
        order.print(label);
        light.print(label);
        picks.print(label);
        view.print(label);
        cout<<"returnEdge edge="<<label<<" count="<<order.size()
            <<" source_B="<<source.bytes()<<" order_B="<<order.bytes()
            <<" light_B="<<light.bytes()<<" pick_B="<<picks.bytes()
            <<" view_B="<<view.bytes()<<" edge_B="<<bytes()<<'\n';
    }

    // The recipient owns only its displayed bytes and tags. It
    // consumes the same toggle on first delivery, undo and redo,
    // never reading the linear log, picture, source or fresh files.
    void deliver(Viewer& viewer){
        order.reset();view.reset();
        for(size_t j=0;j<order.size();++j){
            const auto k=order.next();
            viewer.accept(k,view.flip(viewer.display.at(k)));
        }
        order.finish();view.finish();
    }
    void apply(Store& store,Picture& picture,Viewer& viewer){
        store.flip(source);
        order.reset();light.reset();picks.reset();
        for(size_t j=0;j<order.size();++j){
            const auto addr=order.next();
            const size_t slot=addr/2;
            const int f=addr%2;
            const auto [linear,selected]=picture.current(slot,f);
            const auto next=light.flip(linear);
            const auto tag=picks.flip(selected);
            picture.putLinear(slot,f,next,tag);
        }
        order.finish();light.finish();picks.finish();
        deliver(viewer);
    }
};

struct Recorder {
    Picture& picture;
    Edge& edge;
    std::bitset<32400> seen{};
    void putLinear(size_t i,int f,const ink::Value& next,rv::Pick tag){
        check(i<16200&&(f==0||f==1),"invalid history address");
        const auto addr=uint16_t(2*i+f);
        check(!seen.test(addr),"history captured a second write");
        seen.set(addr);
        edge.order.append(addr);
        const auto [linear,selected]=picture.current(i,f);
        edge.light.append(linear,next);
        edge.picks.append(selected,tag);
        const auto before=picture.display(i,f);
        picture.putLinear(i,f,next,tag);
        edge.view.append(before,picture.display(i,f));
    }
    void seal(){
        edge.order.seal();edge.light.seal();edge.picks.seal();edge.view.seal();
        check(seen.count()==edge.order.size(),"history order length");
    }
};

// A command names both the observed state and publication. Returning
// to B does not make an old command from the first B valid again.
class Book {
    std::array<Edge,2> edges;
    unsigned current=0,built=0;
    size_t serial=0;
public:
    struct Move {size_t serial; unsigned from,to;};
    Move request(unsigned to)const{return {serial,current,to};}
    Edge& begin(unsigned to){
        check(current==built&&to==built+1&&to<=edges.size(),"not a new adjacent edit");
        return edges[current];
    }
    void commit(Viewer& viewer){
        check(current==built&&built<edges.size(),"invalid forward publication");
        edges[current].deliver(viewer);
        ++built;++current;++serial;
    }
    bool move(Move m,Store& store,Picture& picture,Viewer& viewer){
        if(m.serial!=serial||m.from!=current||m.to>built||
           !(m.to+1==current||m.to==current+1))return false;
        edges[std::min(m.to,current)].apply(store,picture,viewer);
        current=m.to;++serial;
        return true;
    }
    size_t bytes()const{
        return sizeof(*this)-sizeof(edges)+edges[0].bytes()+edges[1].bytes();
    }
    void report(const Store& store,const Picture& picture,const Viewer& viewer)const{
        const size_t sink=sizeof(viewer)+viewer.display.capacity()*sizeof(Viewer::Sample);
        cout<<"returnSealed publication="<<serial<<" version="<<current
            <<" built="<<built<<" book_B="<<bytes()<<" residentSource_B="<<store.bytes()
            <<" sourceWithHistory_B="<<store.bytes()+edges[0].source.bytes()+edges[1].source.bytes()
            <<" picture_B="<<picture.bytes()<<" viewer_B="<<sink<<" delivered="<<viewer.delivered
            <<" total_B="<<bytes()+store.bytes()+picture.bytes()+sink
            <<" recorderScratch_B="<<sizeof(Recorder)<<'\n';
        for(unsigned i=0;i<built;++i){
            const auto& edge=edges[i];
            cout<<"returnSides publication="<<serial<<" edge="<<i
                <<" source_B="<<edge.source.bytes()<<" light_B="<<edge.light.bytes()
                <<" total_B="<<edge.bytes()<<'\n';
        }
    }
#ifdef PQ_SCRUB
    // An optional temporary scrub on the already published
    // C recipient. No write access to the live picture or source.
    // A cursor here names the preview only; on exit it must be back at C.
    void scrub(Viewer& viewer,auto&& inspect){
        check(current==2&&serial==6&&built==2,"unexpected preview origin");
        const size_t before=bytes();
        SeekLog direct;
        direct.build(edges[0].order,edges[0].view,edges[1].order,edges[1].view);
        check(before==bytes(),"composition retained input scratch");
        size_t generation=0;
        unsigned showing=current;
        auto seek=[&](size_t ticket,unsigned to){
            if(ticket!=generation||to!=2-showing)return false;
            direct.apply(viewer.display);
            showing=to;++generation;
            return true;
        };
        check(!seek(0,1)&&seek(0,0)&&!seek(0,2),"stale preview accepted");
        inspect(0);
        check(seek(1,2)&&!seek(0,0)&&showing==current,"preview round trip");
        inspect(2);
        direct.print("AC");
        cout<<"scrubExact previews="<<generation<<" examined="<<generation*viewer.display.size()
            <<" direct_B="<<direct.bytes()<<" book_B="<<before<<" stale=1"
            <<" inputViewPassesAdded=2 inputOrderPassesAdded=2\n";
    }
#endif
    void finish(const Viewer& viewer)const{
        check(current==2&&built==2&&serial==6,"incomplete history");
        check(viewer.delivered==viewer.display.size()+3*(edges[0].order.size()+edges[1].order.size()),
              "missing recipient writes");
        edges[0].report("AB");
        edges[1].report("BC");
    }
};

inline void verifyReturn(const Audit& ref,const Store& store,const Picture& picture,const Viewer& viewer){
    check(store.size()==ref.full.size(),"history size");
    for(size_t i=0;i<store.size();++i){
        check(!chain::difference(store.at(i),ref.full[i]),"wrong return source");
        for(int f=0;f<2;++f)
            check(chain::equal(picture.snapshot(i,f),ref.picture[i][f]),"wrong return endpoint");
    }
    viewer.verify(ref.picture);
}

inline void run(const World& w,char** files){
    orderLogControls();lightLogControls();pickLogControls();viewLogControls();
#ifdef PQ_SCRUB
    seekLogControls();
#endif
    int first=-1;
    Store store(files[0],first);
    check(first==200&&store.size()==16200,"wrong history root");
    Picture picture(store.size());
    Viewer viewer(store.size());
    Book book;
    // These are audit-only frozen copies. No Book, Recorder or Viewer
    // update can read a snapshot, and no reference file opens before
    // the last restoration.
    std::array<Audit,3> audit;
    constexpr std::array labels{"A","B","C"};
    Book::Move original{};
    for(unsigned r=0;r<3;++r){
        auto& a=audit[r];
        const char* label=labels[r];
        cout<<"scatterStage label="<<label<<std::endl;
        {
            Render work;
            if(!r){
                a.input.cold(store);
                work.play(w,label,a.input,picture,true,a.openings.queried,picture);
                viewer.publish(a.input,picture,label,true);
                original=book.request(1);
                check(!book.move(original,store,picture,viewer),"unrecorded edge accepted");
            }else{
                auto& edge=book.begin(r);
                a.input=store.record<Source>(files[r],edge.source);
                Recorder capture{picture,edge};
                work.play(w,label,a.input,picture,false,a.openings.queried,capture);
                capture.seal();
                book.commit(viewer);
            }
        }
        a.input.print(label);
        store.report(label);
        book.report(store,picture,viewer);
        a.freeze(picture,store);
        viewer.verify(a.picture);
        picture.print(label);
    }
    // A compressed log may hold a different side after a flip.
    // Compare retained sizes at the same cursor after a round trip,
    // not the A and C payloads as if their encoded sizes must agree.
    auto weight=[&]{return book.bytes()+store.bytes();};
    std::array<size_t,3> observed{0,0,weight()};
    check(!book.move(book.request(0),store,picture,viewer),"accepted jump");
    for(unsigned to:{1u,0u,1u,2u}){
        const auto move=book.request(to);
        check(book.move(move,store,picture,viewer),"refused adjacent return");
        check(!book.move(move,store,picture,viewer),"accepted duplicate");
        if(!to)check(!book.move(original,store,picture,viewer),"accepted stale command after round trip");
        if(!observed[to])observed[to]=weight();
        check(weight()==observed[to],"history grew on a round trip");
#ifndef PQ_ARCHIVE
        check(weight()==observed[2],"slot exchange changed total bytes");
#endif
        const auto label=labels[to];
        book.report(store,picture,viewer);
        store.report(label);
        verifyReturn(audit[to],store,picture,viewer);
        picture.print(label);
        cout<<"returnExact version="<<to<<" endpoints="<<2*store.size()
            <<" steps="<<16*store.size()<<" linear=1 codes=1 picks=1 viewer=1\n";
    }
    book.finish(viewer);
#ifdef PQ_SCRUB
    // Independent post-publication census: it never chooses a record
    // or dictates the order in which either side is decoded.
    book.scrub(viewer,[&](unsigned v){viewer.verify(audit[v].picture);});
    size_t net=0,tagOnly=0,both=0,returned=0;
    auto sameRGB=[](V x,V y){
        const auto a=motion_detail::rounded(x),b=motion_detail::rounded(y);
        return a.x==b.x&&a.y==b.y&&a.z==b.z;
    };
    for(size_t i=0;i<store.size();++i)for(int f=0;f<2;++f){
        const auto& a=audit[0].picture[i][f];
        const auto& b=audit[1].picture[i][f];
        const auto& c=audit[2].picture[i][f];
        auto colour=[&](const auto& x,const auto& y){
            return !sameRGB(x.codes.base,y.codes.base)||!sameRGB(x.codes.edit,y.codes.edit);
        };
        bool changed=colour(a,c),tag=a.selected!=c.selected;
        net+=changed||tag;
        tagOnly+=!changed&&tag;
        both+=changed&&tag;
        returned+=!(changed||tag)&&(colour(a,b)||a.selected!=b.selected);
    }
    cout<<"scrubAuditOnly net="<<net<<" tagOnly="<<tagOnly<<" both="<<both
        <<" changedThenRestored="<<returned<<'\n';
#endif
    cout<<"returnControls missing=1 jump=1 duplicate=1 stale=1 stable=1\n";
    cout<<"scatterAudit snapshots=3"<<std::endl;
    for(int r=0;r<3;++r)
        audit[r].verify(w,files[r?2+r:0],labels[r],r?&audit[r-1]:nullptr);
    cout<<"PASS return publications=7 renders=3 flips=4\n";
}
} // namespace history
} // namespace room::scatter
