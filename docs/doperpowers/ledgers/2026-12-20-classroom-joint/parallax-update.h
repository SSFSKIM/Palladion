#pragma once
// Private CPU experiment after parallax-display.h. Fixed panel, two
// independent ordered connections. A receipt commits the preceding
// packet, not just the current image bytes, even on a return to A.
// With L=preview, H=final, retain D=H-L in RGB8 arithmetic. The viewer
// can recover old L from visible H-D. Once new L is visible, just D
// survives from the old generation until the change in D arrives.
namespace room::refine {
namespace update_detail {
namespace d=display::d;
using d::Bytes;
using d::Byte;
using d::Hash;
constexpr size_t colours=3*sweep::count,labels=5*sweep::count;

struct Pilot {
    Bytes image,picks;
    size_t bytes()const{return image.size()+picks.size();}
    Hash receipt()const{return d::tail(picks.empty()?image:picks);}
};

// Exactly the existing cold viewer packets. This also prices a fresh
// connection on every revision, independently of the live codec.
inline Pilot cold(d::Layout layout,const Bytes& rgb,const Bytes& tags){
    d::Bill bill;
    auto low=d::pack(layout,1,d::Pilot,{},rgb,bill);
    auto ids=d::pack(layout,2,d::Delta,d::tail(low),tags,bill);
    return {std::move(low),std::move(ids)};
}

// One envelope and receipt for both changes. Type 3 denotes the
// concatenated row-major RGB8 difference and five-byte tag XOR.
// Namespace, id and even an explicit clear are data, not control bits.
inline Pilot revise(d::Layout layout,const Hash& prior,const Bytes& old,const Bytes& ids,
                    const Bytes& low,const Bytes& tags){
    check(old.size()==colours && ids.size()==labels && low.size()==colours &&
          tags.size()==labels,"panel donor extent");
    Bytes delta(colours+labels);
    for(size_t i=0;i<colours;++i)delta[i]=Byte(low[i]-old[i]);
    for(size_t i=0;i<labels;++i)delta[colours+i]=Byte(tags[i]^ids[i]);
    d::Bill bill;
    return {d::pack(layout,3,d::Delta,prior,delta,bill),{}};
}

struct Receiver {
    display::Viewer view;
    Bytes correction; // 24 minus 8, modulo 256, for this position only
    explicit Receiver(int f):view(f){}
    void preview(const Pilot& p){
        if(view.pixels.empty()){
            view.preview(p.image,p.picks);
            return;
        }
        check(view.done && p.picks.empty(),"duplicate or cold panel update");
        d::Bill bill;
        const auto raw=d::unpack(view.layout,3,d::Delta,view.receipt,p.image,bill);
        check(raw.size()==colours+labels,"panel update extent");
        // Check the entire tag stream before changing a single channel.
        for(size_t i=0;i<labels;i+=5)
            check((view.tags[i]^raw[colours+i])<=1,"invalid updated namespace");
        for(size_t i=0;i<colours;++i)
            view.pixels[i]=Byte(view.pixels[i]-correction[i]+raw[i]);
        for(size_t i=0;i<labels;++i)view.tags[i]^=raw[colours+i];
        view.receipt=p.receipt();
        view.done=false;
    }
    void finish(const Bytes& packet){
        check(!view.pixels.empty() && !view.done,"missing or spent updated pilot");
        d::Bill bill;
        auto change=d::unpack(view.layout,1,d::Delta,view.receipt,packet,bill);
        check(change.size()==colours,"updated final extent");
        if(!correction.empty())
            for(size_t i=0;i<colours;++i)change[i]=Byte(change[i]+correction[i]);
        correction.swap(change);
        for(size_t i=0;i<colours;++i)view.pixels[i]=Byte(view.pixels[i]+correction[i]);
        view.receipt=d::tail(packet);
        view.done=true;
    }
    size_t bytes()const{return sizeof(*this)-sizeof(view)+view.bytes()+correction.capacity();}

    // Audit only. Address through absolute pixels, independent of the
    // sender's x-major to row-major permutation. Picks need not change
    // with colour, and the same checks apply after the final.
    void audit(const Image& img,const auto& picks,int f)const{
        for(int i=0;i<sweep::count;++i){
            const auto [x,y]=sweep::pixel(i);
            const size_t pos=(y-344)*16+x-918;
            const auto rgb=img.signal(i).bytes;
            for(int k=0;k<3;++k)check(view.pixels.at(3*pos+k)==rgb[k],"updated RGB drift");
            const auto pick=picks.at(i,f);
            auto tag=d::View(view.tags).subspan(5*pos,5);
            check(d::take(tag,1)==pick.screen && d::take(tag,4)==pick.id,"updated tag drift");
        }
    }
};
} // namespace update_detail

class Update {
    const int frame;
    const display::d::Layout layout;
    update_detail::Receiver receiver;
    display::Bytes pilot,tags,correction;
    display::Hash receipt{};
    int next=0;
    bool waiting=false;
    // Measurement only. Never use the fresh transfer to choose a codec.
    struct Comparison {display::Hash coldReceipt;size_t first=0,fresh=0;} bill;

public:
    explicit Update(int f):frame(f),layout{uint32_t(200+f),sweep::width,sweep::height},receiver(f){
        check(f==0 || f==1,"unknown update position");
    }
    size_t bytes()const{
        return sizeof(*this)-sizeof(receiver)+receiver.bytes()+
               pilot.capacity()+tags.capacity()+correction.capacity();
    }

    void preview(int r,const Image& img,const auto& picks){
        using namespace update_detail;
        check(!waiting && r==next && r<3,"out-of-order update preview");
        auto low=display::rgb(img);
        Bytes ids(labels);
        size_t changed=0,tagged=0,only=0;
        for(int i=0;i<sweep::count;++i){
            const size_t pos=display::address(i);
            const auto p=picks.at(i,frame);
            ids[5*pos]=Byte(p.screen);
            for(int k=0;k<4;++k)ids[5*pos+1+k]=Byte(p.id>>(8*k));
            if(r){
                const bool colour=std::memcmp(pilot.data()+3*pos,low.data()+3*pos,3)!=0;
                const bool pick=std::memcmp(tags.data()+5*pos,ids.data()+5*pos,5)!=0;
                changed+=colour;tagged+=pick;only+=pick&&!colour;
            }
        }
        const auto packet=r?revise(layout,receipt,pilot,tags,low,ids):cold(layout,low,ids);
        receiver.preview(packet);
        receipt=packet.receipt();
        waiting=true;
        pilot.swap(low);tags.swap(ids);
        receiver.audit(img,picks,frame);
        check(receiver.view.receipt==receipt,"wrong preview acknowledgement");
        bill={receipt,packet.bytes(),packet.bytes()};
        if(r){
            const auto fresh=cold(layout,pilot,tags);
            bill.fresh=fresh.bytes();
            bill.coldReceipt=fresh.receipt();
        }
        std::cout<<"updatePilot frame="<<layout.frame<<" r="<<r<<" wire_B="<<bill.first
                 <<" cold_B="<<bill.fresh<<" raw_B="<<colours+labels
                 <<" changedPixels="<<changed<<" changedTags="<<tagged<<" tagsOnly="<<only
                 <<" verified="<<sweep::count<<" viewer_B="<<receiver.bytes()
                 <<" sender_B="<<bytes()-receiver.bytes()-sizeof(bill)
                 <<" comparison_B="<<sizeof(bill)<<" retained_B="<<bytes()<<std::endl;
    }

    void finish(int r,const Image& img,const auto& picks){
        using namespace update_detail;
        check(waiting && r==next,"out-of-order update final");
        auto residual=display::rgb(img);
        Bytes change(colours);
        size_t changed=0,refined=0;
        for(size_t i=0;i<colours;++i){
            residual[i]=Byte(residual[i]-pilot[i]);
            change[i]=Byte(residual[i]-(r?correction[i]:0));
            refined+=residual[i]!=0;
            changed+=change[i]!=0;
        }
        d::Bill codec;
        const auto packet=d::pack(layout,1,d::Delta,receipt,change,codec);
        receiver.finish(packet);
        receipt=d::tail(packet);
        correction.swap(residual);
        waiting=false;
        ++next;
        receiver.audit(img,picks,frame);
        check(receiver.view.receipt==receipt,"wrong final acknowledgement");
        const size_t fresh=r?d::pack(layout,1,d::Delta,bill.coldReceipt,correction,codec).size()
                            :packet.size();
        std::cout<<"updateFinal frame="<<layout.frame<<" r="<<r<<" wire_B="<<packet.size()
                 <<" cold_B="<<fresh<<" both_B="<<bill.first+packet.size()
                 <<" coldBoth_B="<<bill.fresh+fresh<<" raw_B="<<colours
                 <<" changedCorrectionChannels="<<changed<<" refinedChannels="<<refined
                 <<" verified="<<sweep::count<<" viewer_B="<<receiver.bytes()
                 <<" sender_B="<<bytes()-receiver.bytes()-sizeof(bill)
                 <<" comparison_B="<<sizeof(bill)<<" retained_B="<<bytes()<<std::endl;
    }
};

// Run once after the real publications. Re-enter A with identical RGB,
// tags and final correction: the old A->B packet must still be stale.
inline void updateControls(){
    using namespace update_detail;
    const d::Layout here{200,sweep::width,sweep::height},other{201,sweep::width,sweep::height};
    Receiver v(0);
    Bytes a(colours,255),ids(labels),patch(colours,2);
    ids[1]=9; // 3D id 9; changing just the namespace is a real edit.
    d::Bill bill;
    const auto start=cold(here,a,ids);
    size_t refused=0;
    auto reject=[&](auto run){
        const auto before=v;
        try{run();throw std::logic_error("invalid update accepted");}
        catch(const std::runtime_error&){++refused;}
        check(v.view.pixels==before.view.pixels && v.view.tags==before.view.tags &&
              v.correction==before.correction && v.view.receipt==before.view.receipt &&
              v.view.done==before.view.done,"partial panel update");
    };
    reject([&]{v.preview(cold(other,a,ids));});
    v.preview(start);
    const auto finalA=d::pack(here,1,d::Delta,v.view.receipt,patch,bill);
    v.finish(finalA);
    check(v.view.pixels==Bytes(colours,1),"cold RGB wrap");
    reject([&]{v.finish(finalA);});
    const auto first=v.view.receipt;
    auto b=a,tags=ids;
    b[3]=0;tags[0]=1;tags[6]=7;
    const auto ab=revise(here,first,a,ids,b,tags);
    reject([&]{v.preview(revise(other,first,a,ids,b,tags));});
    auto bad=tags;bad[labels-5]=2;
    reject([&]{v.preview(revise(here,first,a,ids,b,bad));});
    v.preview(ab);
    check(v.view.pixels==b && v.view.tags==tags,"panel tag namespace or pilot drift");
    reject([&]{v.preview(ab);});
    reject([&]{v.finish(finalA);});
    Bytes change(colours,254); // B has no final correction, even at a changed site.
    reject([&]{v.finish(d::pack(other,1,d::Delta,v.view.receipt,change,bill));});
    v.finish(d::pack(here,1,d::Delta,v.view.receipt,change,bill));
    check(v.view.pixels==b,"old final survived");
    v.preview(revise(here,v.view.receipt,b,tags,a,ids));
    reject([&]{v.finish(finalA);});
    v.finish(d::pack(here,1,d::Delta,v.view.receipt,patch,bill));
    check(v.view.pixels==Bytes(colours,1) && v.view.tags==ids &&
          v.correction==patch && v.view.receipt!=first,"lost ABA history binding");
    reject([&]{v.preview(ab);});
    reject([&]{v.preview(start);});
    std::cout<<"updateControls refused="<<refused
             <<" sameFrameABA=1 foreign=1 lateTag=1 namespace=1 wrap=1 clear=1\n";
}
} // namespace room::refine
