#pragma once
// Live CPU trial, one ordered, reliable connection. The viewer is not
// the producer's cache. Only packets and their acknowledgements cross.
#include "lift24_delivery.h"
#include "lift24_store.h"

namespace pqlift::transit {
namespace owners=pqlabels::detail;

// Absolute addresses for the existing codecs, with *no* fallback image.
// An encoder reading even one undemanded position must fail.
struct Lookup {
    std::array<uint16_t,tileCount> rank{};
    explicit Lookup(Tiles tiles){
        for(size_t k=0;k<tiles.size();++k)rank.at(tiles[k])=uint16_t(k+1);
    }
    size_t index(size_t i)const{
        const auto slot=rank.at((i/g.w/4)*(g.w/64)+(i%g.w)/64);
        require(slot,"sender read outside repair");
        return 256*(slot-1)+64*((i/g.w)%4)+i%64;
    }
};
template<class T> struct Selected {
    const Lookup& map;
    const std::vector<T>& data;
    size_t size()const{return g.count();}
    const T& operator[](size_t i)const{return data.at(map.index(i));}
};

struct Receipts {d::Hash low{},high{},labels{};};
struct Viewer {
    const d::Layout layout;
    d::Image low,high;
    d::Hash labelReceipt;
    std::vector<U> ids;
    explicit Viewer(U number=g.frame):layout{number,g.w,g.h}{}

    // Check BOTH routes before touching either plane. This only rejects;
    // d::unpack must still authenticate the frame in the checked bytes.
    struct WrongFrame : std::runtime_error {
        WrongFrame():std::runtime_error("packet for another live frame"){}
    };
    void route(d::View packet)const{
        require(packet.size()>=d::baseHeader+d::digestBytes,"short live packet");
        (void)d::take(packet,4);
        if(d::take(packet,4)!=layout.frame)throw WrongFrame{};
    }
    static void apply(d::Image& image,const d::Bytes& packet,d::Layout target=g){
        d::Bill bill;
        c::install<Byte>(target,image,packet,bill);
        image.id=d::tail(packet);
        image.done=false;
    }
    void preview(const d::Bytes& rgb,const d::Bytes& labels){
        route(rgb);route(labels);
        // Tag 6: initial absolute words. Tag 7: row spans keyed to
        // the preceding verified receipt, not a full rehash per edit.
        d::Bill bill;
        if(ids.empty()){
            const auto raw=d::unpack(layout,6,d::Delta,{},labels,bill);
            require(raw.size()==g.count()*sizeof(U),"initial labels");
            auto pixels=d::unpack(layout,1,d::Pilot,{},rgb,bill);
            ids.resize(g.count());
            std::memcpy(ids.data(),raw.data(),raw.size());
            low.pixels=std::move(pixels);
            low.id=d::tail(rgb);
        }else{
            const auto raw=d::unpack(layout,7,d::Delta,labelReceipt,labels,bill);
            owners::walk(raw,[](U,U,U){});
            apply(low,rgb,layout);
            owners::walk(raw,[&](U pos,U n,U owner){std::fill_n(ids.data()+pos,n,owner);});
        }
        labelReceipt=d::tail(labels);
    }
    void finish(const d::Bytes& choose,const d::Bytes& rgb){
        if(!choose.empty())route(choose);
        route(rgb);
        const bool cold=high.pixels.empty();
        require(choose.empty()==cold,"unexpected selector state");
        // Seeding high is itself a write. Before it, check the final
        // correction's checksum and donor (including the selector receipt).
        // install checks again when decoding; bill this extra hash below.
        constexpr size_t header=d::baseHeader+d::digestBytes;
        const d::View wire=rgb;
        require(wire.size()>=header+d::digestBytes && wire[12]==1 && wire[13]==d::Delta &&
                d::blake3(wire.first(wire.size()-d::digestBytes))==d::tail(wire) &&
                d::tail(wire.first(header))==(cold?low.id:d::tail(choose)),
                "unbound live final");
        if(cold){
            high=low;
        }else{
            d::Bill bill;
            seed(high,low,choose,bill,layout);
        }
        apply(high,rgb,layout);
    }
    size_t bytes()const{
        return sizeof(*this)+low.pixels.capacity()+high.pixels.capacity()+ids.capacity()*sizeof(U);
    }
    void audit(const auto& decoded)const{
        d::verify<Byte>(low.pixels,decoded.pilot);
        d::verify<Byte>(high.pixels,decoded.final);
        require(ids==decoded.owners,"live opening drift");
    }
};

// Exercise the real receiver before each publication. Change only one
// packet's frame, renewing its checksum so this is not a corruption test.
// Only the read-only routing guard may satisfy a refusal; in particular a
// mismatch between a substituted selector's receipt and the RGB donor
// must not give the selector check a false pass.
inline void routeControls(Viewer& viewer,bool final,const d::Bytes& a,const d::Bytes& b){
    const auto held=viewer.bytes();
    const Receipts before{viewer.low.id,viewer.high.id,viewer.labelReceipt};
    size_t copy=0,hashed=0,peak=0,refused=0;
    for(bool second:{false,true}){
        const auto& packet=second?b:a;
        if(packet.empty())continue; // no selector on the first final
        require(packet.size()>=d::baseHeader+d::digestBytes,"short control packet");
        auto other=packet;
        other[4]^=1; // 198 <-> 199, 200 <-> 201, little-endian frame
        const auto body=d::View(other).first(other.size()-d::digestBytes);
        const auto digest=d::blake3(body);
        std::memcpy(other.data()+body.size(),digest.bytes.data(),d::digestBytes);
        copy+=other.size(); hashed+=body.size(); peak=std::max(peak,other.capacity());
        const auto& x=second?a:other;
        const auto& y=second?other:b;
        try{
            if(final)viewer.finish(x,y);
            else viewer.preview(x,y);
            throw std::logic_error("cross-frame dispatch accepted");
        }catch(const Viewer::WrongFrame&){++refused;}
        require(viewer.bytes()==held && viewer.low.id==before.low && viewer.high.id==before.high &&
                viewer.labelReceipt==before.labels && !viewer.low.done && !viewer.high.done,
                "cross-frame dispatch changed viewer");
    }
    std::cout<<"liftLiveControls frame="<<viewer.layout.frame<<" final="<<final
             <<" wrong_frame_refused="<<refused<<" selector="<<(final&&!a.empty())
             <<" test_copy_B="<<copy<<" test_hash_B="<<hashed<<" test_buffer_B="<<peak<<'\n';
}

// A second receiver only sees the incoming packet pair. The already
// decoded viewer is supplied to the separate comparison after that.
struct Observer {
    virtual void receive(bool final,const d::Bytes&,const d::Bytes&)=0;
    virtual void verify(bool final,const Viewer&)const=0;
protected:
    ~Observer()=default;
};

struct Live {
    Observer* observer=nullptr;
    const d::Layout layout;
    Receipts sent;
    Viewer viewer;
    const pqlift24::Store& store;
    bool waiting=false;
    size_t first=0,wire=0;
    explicit Live(const pqlift24::Store& s,U number=g.frame)
        :layout{number,g.w,g.h},viewer(number),store(s){}
    size_t wireBytes()const{return wire;}

    void preview(const char* arm,const d::Hash& prior,const auto& frame){
        require(!waiting&&frame.final.empty(),"late or duplicate preview");
        d::Bill colour,label;
        d::Bytes rgb,ids;
        size_t reads=0,selected=0;
        if(prior.is_zero()){
            require(sent.low.is_zero()&&frame.pilot.size()==g.count()&&frame.owners.size()==g.count(),
                    "missing initial preview");
            d::Bytes raw(3*g.count());
            for(size_t i=0;i<g.count();++i){
                const auto p=d::pixel<Byte>(frame.pilot[i]);
                std::memcpy(raw.data()+3*i,p.data(),3);
            }
            rgb=d::pack(layout,1,d::Pilot,{},raw,colour);
            raw.resize(g.count()*sizeof(U));
            std::memcpy(raw.data(),frame.owners.data(),raw.size());
            ids=d::pack(layout,6,d::Delta,{},raw,label);
        }else{
            const auto mask=selection(frame.tiles);
            const Lookup map(frame.tiles);
            std::vector<d::RGB> base(frame.pilot.size());
            std::vector<U> labels(frame.owners.size());
            store.selected(prior,frame.tiles,[&](U i,const d::RGB& pilot,U owner){
                require(i==reads++,"unordered donor read");
                base.at(i)=pilot;labels.at(i)=owner;
            });
            require(reads==base.size()&&reads==labels.size(),"missing donor");
            selected=base.capacity()*sizeof(d::RGB)+labels.capacity()*sizeof(U);
            c::Stats stats;
            const auto changes=c::encode<Byte>(layout,Selected{map,base},Selected{map,frame.pilot},
                                               false,stats,mask);
            rgb=d::pack(layout,1,d::Delta,sent.low,changes,colour);
            owners::Meter spans;
            ids=d::pack(layout,7,d::Delta,sent.labels,
                        owners::body(Selected{map,labels},Selected{map,frame.owners},frame.tiles,spans),label);
        }
        routeControls(viewer,false,rgb,ids);
        if(observer)observer->receive(false,rgb,ids);
        viewer.preview(rgb,ids);
        if(observer)observer->verify(false,viewer);
        sent.low=d::tail(rgb);sent.labels=d::tail(ids);
        first=rgb.size()+ids.size();
        wire+=first;
        waiting=true;
        std::cout<<"liftLivePreview arm="<<arm<<" restored="<<reads<<" selected_B="<<selected
                 <<" rgb_B="<<rgb.size()<<" labels_B="<<ids.size()
                 <<" total_B="<<first<<" frame="<<layout.frame<<" cumulative_B="<<wire
                 <<" before_side_raster=1"<<std::endl;
    }

    void finish(const char* arm,const auto& frame){
        require(waiting,"missing live pilot");
        d::Bill colour,selector;
        c::Stats stats;
        d::Bytes choose,rgb;
        const bool cold=sent.high.is_zero();
        if(cold){
            rgb=d::pack(layout,1,d::Delta,sent.low,
                        c::encode<Byte>(layout,frame.pilot,frame.final,false,stats),colour);
        }else{
            const auto mask=selection(frame.tiles);
            const Lookup map(frame.tiles);
            choose=selectorPacket(sent.high,sent.low,frame.tiles,selector,layout);
            rgb=d::pack(layout,1,d::Delta,d::tail(choose),
                        c::encode<Byte>(layout,Selected{map,frame.pilot},Selected{map,frame.final},
                                        false,stats,mask),colour);
        }
        routeControls(viewer,true,choose,rgb);
        if(observer)observer->receive(true,choose,rgb);
        viewer.finish(choose,rgb);
        if(observer)observer->verify(true,viewer);
        sent.high=d::tail(rgb);
        wire+=choose.size()+rgb.size();
        waiting=false;
        std::cout<<"liftLiveFinal arm="<<arm<<" selector_B="<<choose.size()
                 <<" rgb_B="<<rgb.size()<<" changed="<<stats.changed
                 <<" viewer_copy_B="<<3*(cold?g.count():256*frame.tiles.size())
                 <<" both_B="<<first+choose.size()+rgb.size()
                 <<" frame="<<layout.frame<<" cumulative_B="<<wire
                 <<" preflight_hash_B="<<rgb.size()-d::digestBytes
                 <<" viewer_B="<<viewer.bytes()<<" receipts_B="<<sizeof(sent)<<'\n';
    }
};
} // namespace pqlift::transit
