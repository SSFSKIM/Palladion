#pragma once
// Standalone private CPU trial, after parallax-soft.h. The viewer gets
// only stock RGB8 and tagged opening picks, never the soft comparison.
#include "parallax-pick.h"
#include "parallax-display.h"
#include "parallax-update.h"

namespace room::refine {
namespace switch_detail {
namespace d=display::d;
using d::Byte;
using d::Bytes;
using d::Hash;
using update_detail::colours;
constexpr size_t total=colours+update_detail::labels;

struct Choice {
    bool delta=false;
    size_t temporal=0,direct=0,reads=0;
};

// A fixed proxy, NOT a best-of-compressed-sizes choice. In an absolute
// preview estimate novelty against the left neighbour within each row,
// separately for RGB and tags. A direct 24-minus-8 correction already
// predicts zero. Prefer the previous version only if it leaves fewer
// nonzero bytes. On ties prefer the direct body. No version or lift hint.
inline Choice choose(const Bytes& now,const Bytes& old,bool final){
    check(now.size()==(final?colours:total),"switch shape");
    Choice c;
    if(old.empty())return c;
    check(now.size()==old.size(),"switch donor shape");
    c.reads=2*now.size();
    if(final){
        for(size_t i=0;i<colours;++i){
            c.temporal+=now[i]!=old[i];
            c.direct+=now[i]!=0;
        }
    }else{
        auto plane=[&](size_t start,size_t stride){
            const size_t row=stride*sweep::width;
            for(int y=0;y<sweep::height;++y,start+=row){
                for(size_t j=0;j<row;++j){
                    const size_t i=start+j;
                    c.temporal+=now[i]!=old[i];
                    c.direct+=now[i]!=(j<stride?0:now[i-stride]);
                }
            }
            c.reads+=sweep::height*(row-stride);
        };
        plane(0,3);
        plane(colours,5);
    }
    c.delta=c.temporal<c.direct;
    return c;
}

// One packet per publication. The checked one-byte type in the existing
// 84-byte Delta envelope carries both stage and selector. 3/1 preserve
// the old update bodies. 4/2 replace them with absolute pilot+tags or
// the current 24-minus-8 difference. Even direct bodies name the prior
// receipt: a full replacement is NOT permission to replay an older edit.
inline Bytes encode(d::Layout layout,const Hash& prior,const Bytes& now,const Bytes& old,
                    bool final,bool delta){
    d::Bill bill;
    if(!delta)return d::pack(layout,final?2:4,d::Delta,prior,now,bill);
    check(old.size()==now.size(),"missing switch donor");
    Bytes diff(now.size());
    for(size_t i=0;i<now.size();++i)
        diff[i]=i<colours?Byte(now[i]-old[i]):Byte(now[i]^old[i]);
    return d::pack(layout,final?1:3,d::Delta,prior,diff,bill);
}

struct Sink {
    update_detail::Receiver state;
    explicit Sink(int f):state(f){}
    void receive(Bytes packet){
        auto& v=state.view;
        const bool start=v.pixels.empty(),final=!start&&!v.done;
        check(packet.size()>=84,"short switch packet");
        const Byte type=packet[12]; // routing only; unpack verifies before any write
        if(type==(final?1:3)){
            check(!state.correction.empty(),"missing switch predecessor");
            if(final)state.finish(packet);
            else state.preview({std::move(packet),{}});
            return;
        }
        d::Bill bill;
        auto raw=d::unpack(v.layout,final?2:4,d::Delta,v.receipt,packet,bill);
        check(raw.size()==(final?colours:total),"bad switch extent");
        if(final){
            state.correction.swap(raw);
            for(size_t i=0;i<colours;++i)v.pixels[i]=Byte(v.pixels[i]+state.correction[i]);
        }else{
            for(size_t i=colours;i<total;i+=5)check(raw[i]<=1,"invalid switch namespace");
            Bytes rgb(raw.begin(),raw.begin()+colours),tags(raw.begin()+colours,raw.end());
            v.pixels.swap(rgb);
            v.tags.swap(tags);
            // Keep the preceding correction even on a full preview:
            // the next independent choice may still use it.
        }
        v.receipt=d::tail(packet);
        v.done=final;
    }
};

struct Prices {
    size_t wire,full,delta,cold;
};
} // namespace switch_detail

class Switch {
    const int frame;
    const display::d::Layout layout;
    switch_detail::Sink sink;
    display::Bytes pilot,correction;
    display::Hash receipt{};
    int next=0;
    bool waiting=false;
    switch_detail::Prices first{}; // comparison counters only

    void publish(int r,const Image& image,const auto& picks,bool final){
        using namespace switch_detail;
        check(r==next && r<6 && final==waiting,"wrong switch publication order");
        auto now=display::rgb(image);
        if(final){
            // The previous preview is gone. Subtract this version's
            // own rounded pilot, never a future exposure or a float cast.
            for(size_t i=0;i<colours;++i)now[i]=Byte(now[i]-pilot[i]);
        }else{
            now.resize(total);
            for(int i=0;i<sweep::count;++i){
                const auto pick=picks.at(i,frame);
                const auto j=colours+5*display::address(i);
                now[j]=Byte(pick.screen);
                for(int k=0;k<4;++k)now[j+1+k]=Byte(pick.id>>(8*k));
            }
        }
        auto& old=final?correction:pilot;
        const auto choice=choose(now,old,final);
        const auto prior=receipt;
        auto packet=encode(layout,prior,now,old,final,choice.delta);
        const auto n=packet.size();
        const auto ack=d::tail(packet);
        sink.receive(std::move(packet));
        check(sink.state.view.done==final && sink.state.view.receipt==ack,"switch acknowledgment");
        sink.state.audit(image,picks,frame);
        receipt=ack;
        waiting=!final;
        if(final)++next;

        // Measurement only, AFTER acceptance and audit. The other arm
        // needs one encode, not a second viewer: d::pack compresses only
        // the body; predecessor digest values cannot affect wire size.
        // Both policies start with the same direct packet on revision 0.
        Prices price{n,n,n,n};
        if(r){
            const auto other=encode(layout,prior,now,old,final,!choice.delta).size();
            (choice.delta?price.full:price.delta)=other;
        }
        if(final)price.cold=price.full; // identical body and 84-byte envelope
        else price.cold=update_detail::cold(layout,Bytes(now.begin(),now.begin()+colours),
                                          Bytes(now.begin()+colours,now.end())).bytes();
        old.swap(now);
        if(!final)first=price;
        const auto viewer=sink.state.bytes();
        std::cout<<(final?"switchFinal":"switchPilot")<<" frame="<<layout.frame<<" r="<<r
                 <<" delta="<<choice.delta<<" wire_B="<<price.wire
                 <<" full_B="<<price.full<<" delta_B="<<price.delta<<" legacyCold_B="<<price.cold
                 <<" selector_in_header_B=1 header_B=84 raw_B="<<old.size()
                 <<" selector_read_B="<<choice.reads<<" selector_state_B="<<sizeof(choice)
                 <<" scoreFull="<<choice.direct
                 <<" scoreDelta="<<choice.temporal<<" live_encodes=1 comparison_encodes="
                 <<(int(r!=0)+(final?0:2))<<" verified="<<sweep::count
                 <<" viewer_B="<<viewer<<" sender_B="<<bytes()-viewer-sizeof(first)
                 <<" comparison_B="<<sizeof(first)<<" retained_B="<<bytes();
        if(final)std::cout<<" both_B="<<first.wire+n<<" fullBoth_B="<<first.full+price.full
                          <<" deltaBoth_B="<<first.delta+price.delta
                          <<" legacyColdBoth_B="<<first.cold+price.cold;
        std::cout<<std::endl;
    }
public:
    explicit Switch(int f):frame(f),layout{uint32_t(200+f),sweep::width,sweep::height},sink(f){
        check(f==0 || f==1,"unknown switch position");
    }
    size_t bytes()const{
        return sizeof(*this)-sizeof(sink.state)+sink.state.bytes()+pilot.capacity()+correction.capacity();
    }
    void preview(int r,const Image& img,const auto& picks){publish(r,img,picks,false);}
    void finish(int r,const Image& img,const auto& picks){publish(r,img,picks,true);}
};

// Post-seal. Force both modes independently, including the crossovers.
// A full publication MUST NOT reset the receipt chain when A returns.
inline void switchControls(){
    using namespace switch_detail;
    const d::Layout here{200,sweep::width,sweep::height},away{201,sweep::width,sweep::height};
    Sink sink(0);
    auto& v=sink.state.view;
    Bytes a(total),b,da(colours,2),db;
    std::fill_n(a.begin(),colours,Byte(255));
    a[colours+1]=9;
    b=a;b[0]=0;b[colours]=1; // same numeric ID, different namespace
    db=da;db[0]=0;
    check(choose(b,a,false).delta && choose(db,da,true).delta &&
          !choose(a,Bytes(total),false).delta && !choose(Bytes(colours),da,true).delta,
          "panel switch policy");
    size_t refused=0;
    auto reject=[&](const Bytes& packet){
        const auto old=sink.state;
        try{sink.receive(packet);throw std::logic_error("accepted invalid switch");}
        catch(const std::runtime_error&){++refused;}
        check(v.pixels==old.view.pixels && v.tags==old.view.tags &&
              sink.state.correction==old.correction && v.receipt==old.view.receipt &&
              v.done==old.view.done,"partial switch");
    };
    reject(encode(away,{},a,{},false,false));
    reject(encode(here,{},a,b,false,true));
    const auto initial=encode(here,{},a,{},false,false);
    sink.receive(initial);
    const auto first=encode(here,v.receipt,da,{},true,false);
    sink.receive(first);
    check(v.pixels==Bytes(colours,1),"switch wrap");
    const auto id=v.receipt;
    const auto ab=encode(here,id,b,a,false,true);
    const auto fullB=encode(here,id,b,{},false,false);
    reject(encode(away,id,b,a,false,true));
    auto bad=b;bad[total-5]=2;
    reject(encode(here,id,bad,{},false,false));
    reject(encode(here,id,bad,a,false,true));
    sink.receive(ab);
    check(v.pixels[0]==0 && v.tags[0]==1 && v.tags[1]==9,"pilot or namespace drift");
    reject(encode(here,v.receipt,b,{},false,false));
    reject(first);
    const auto oldFinal=encode(here,v.receipt,db,da,true,true);
    sink.receive(oldFinal);
    check(v.pixels[0]==0 && v.pixels[1]==1,"changed refinement");
    sink.receive(encode(here,v.receipt,a,{},false,false));
    reject(first);
    sink.receive(encode(here,v.receipt,da,db,true,true));
    check(v.pixels==Bytes(colours,1) && v.receipt!=id && v.tags[0]==0 &&
          sink.state.correction==da,"return to A lost identity");
    reject(initial);reject(ab);reject(fullB);
    sink.receive(encode(here,v.receipt,b,a,false,true));
    reject(oldFinal);
    sink.receive(encode(here,v.receipt,Bytes(colours),{},true,false));
    check(v.pixels[0]==0 && v.pixels[1]==255,"stale correction survived full final");
    std::cout<<"switchControls refused="<<refused
             <<" fullABA=1 deltaABA=1 bothCrossovers=1 namespace=1 wrap=1 lateTag=1\n";
}
} // namespace room::refine
