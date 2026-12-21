#pragma once
// A thin viewer gets row-major RGB8 and tagged opening IDs, not the
// relightable Screen packet. One ordered connection, fixed panel and
// current shot; use the mixed film's double rounding, not a float cast.
#include "../../../../perf/c11/pq_incremental/n1/refine_delivery.h"

namespace room::refine::display {
namespace d=pqrefine::delivery::detail;
using d::Bytes;
using d::Byte;
using d::Hash;

inline size_t address(int i){
    return size_t(i%sweep::height)*sweep::width+i/sweep::height;
}
inline Bytes rgb(const Image& image){
    Bytes raw(3*sweep::count);
    for(int i=0;i<sweep::count;++i){
        auto codes=motion_detail::rounded(image.data[i].codes.base);
        for(int k=0;k<3;++k){
            check(codes[k]>=0&&codes[k]<=255,"display code outside RGB8");
            raw[3*address(i)+k]=Byte(codes[k]);
        }
    }
    return raw;
}

struct Viewer {
    d::Layout layout;
    Bytes pixels,tags;
    Hash receipt{};
    bool done=false;
    explicit Viewer(int f):layout{uint32_t(200+f),sweep::width,sweep::height}{}
    void preview(const Bytes& pilot,const Bytes& labels){
        check(pixels.empty(),"duplicate panel preview");
        d::Bill a,b;
        auto image=d::unpack(layout,1,d::Pilot,{},pilot,a);
        auto picks=d::unpack(layout,2,d::Delta,d::tail(pilot),labels,b);
        check(picks.size()==5*layout.count(),"missing panel tags");
        for(size_t i=0;i<layout.count();++i)check(picks[5*i]<=1,"unknown panel namespace");
        pixels.swap(image);tags.swap(picks);receipt=d::tail(labels);
    }
    void finish(const Bytes& patch){
        check(!pixels.empty()&&!done,"missing or spent panel donor");
        d::Bill bill;
        auto delta=d::unpack(layout,1,d::Delta,receipt,patch,bill);
        check(delta.size()==pixels.size(),"short panel correction");
        for(size_t i=0;i<pixels.size();++i)pixels[i]=Byte(pixels[i]+delta[i]);
        done=true;
    }
    size_t bytes()const{return sizeof(*this)+pixels.capacity()+tags.capacity();}
    void audit(const Image& image,const parallax::OpeningPicks& opening,int f)const{
        for(int i=0;i<sweep::count;++i){
            auto code=image.signal(i).bytes;
            const auto pick=opening.at(i,f);
            const auto [x,y]=sweep::pixel(i);
            const size_t pos=(y-344)*16+x-918;
            for(int k=0;k<3;++k)check(pixels.at(3*pos+k)==code[k],"panel RGB8 drift");
            auto tag=d::View(tags).subspan(5*pos,5);
            check(d::take(tag,1)==pick.screen&&d::take(tag,4)==pick.id,"panel pick drift");
        }
    }
};

struct Delivery {
    Viewer viewer;
    Bytes donor;
    Hash id{};
    explicit Delivery(int f):viewer(f){}
    void preview(const Image& image,const parallax::OpeningPicks& picks,int f){
        const auto layout=viewer.layout;
        donor=rgb(image);
        Bytes tags(5*layout.count());
        for(int i=0;i<sweep::count;++i){
            const auto p=picks.at(i,f);
            const auto off=5*address(i);
            tags[off]=Byte(p.screen);
            for(int k=0;k<4;++k)tags[off+1+k]=Byte(p.id>>(8*k));
        }
        d::Bill a,b;
        auto low=d::pack(layout,1,d::Pilot,{},donor,a);
        auto labels=d::pack(layout,2,d::Delta,d::tail(low),tags,b);
        id=d::tail(labels);
        // Receiver must reject another frame before either plane is visible.
        Viewer foreign(1-f);
        bool refused=false;
        try{foreign.preview(low,labels);}catch(const std::runtime_error&){refused=true;}
        check(refused&&foreign.pixels.empty()&&foreign.tags.empty(),"foreign preview accepted");
        viewer.preview(low,labels);
        viewer.audit(image,picks,f);
        cout<<"displayPilot frame="<<layout.frame<<" rgb_B="<<low.size()<<" picks_B="<<labels.size()
            <<" wire_B="<<low.size()+labels.size()<<" raw_B="<<donor.size()+tags.size()
            <<" viewer_B="<<viewer.bytes()<<" senderDonor_B="<<donor.capacity()+sizeof(id)
            <<" verified="<<layout.count()<<" auditForeignRefused=1"<<endl;
    }
    void finish(const Image& image,const parallax::OpeningPicks& picks,int f){
        auto raw=rgb(image);
        check(raw.size()==donor.size(),"missing display pilot");
        size_t changed=0;
        for(size_t i=0;i<raw.size();++i){
            changed+=raw[i]!=donor[i];
            raw[i]=Byte(raw[i]-donor[i]);
        }
        d::Bill bill;
        auto patch=d::pack(viewer.layout,1,d::Delta,id,raw,bill);
        // A same-position correction against a stale pick/pilot receipt
        // cannot be applied, even with a valid payload checksum.
        Viewer stale=viewer;
        stale.receipt.bytes[0]^=1;
        bool refused=false;
        try{stale.finish(patch);}catch(const std::runtime_error&){refused=true;}
        check(refused&&!stale.done&&stale.pixels==viewer.pixels&&stale.tags==viewer.tags,
              "stale display donor accepted");
        viewer.finish(patch);
        viewer.audit(image,picks,f);
        cout<<"displayFinal frame="<<viewer.layout.frame<<" wire_B="<<patch.size()
            <<" raw_B="<<raw.size()<<" changedChannels="<<changed
            <<" viewer_B="<<viewer.bytes()<<" verified="<<viewer.layout.count()<<" auditStaleRefused=1"<<endl;
        Bytes().swap(donor);
    }
};
} // namespace room::refine::display
