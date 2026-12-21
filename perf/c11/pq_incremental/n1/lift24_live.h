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
    d::Image low,high;
    d::Hash labelReceipt;
    std::vector<U> ids;

    static void apply(d::Image& image,const d::Bytes& packet){
        d::Bill bill;
        c::install<Byte>(g,image,packet,bill);
        image.id=d::tail(packet);
        image.done=false;
    }
    void preview(const d::Bytes& rgb,const d::Bytes& labels){
        // Tag 6: initial absolute words. Tag 7: row spans keyed to
        // the preceding verified receipt, not a full rehash per edit.
        d::Bill bill;
        if(ids.empty()){
            const auto raw=d::unpack(g,6,d::Delta,{},labels,bill);
            require(raw.size()==g.count()*sizeof(U),"initial labels");
            ids.resize(g.count());
            std::memcpy(ids.data(),raw.data(),raw.size());
            low.pixels=d::unpack(g,1,d::Pilot,{},rgb,bill);
            low.id=d::tail(rgb);
        }else{
            const auto raw=d::unpack(g,7,d::Delta,labelReceipt,labels,bill);
            owners::walk(raw,[](U,U,U){});
            apply(low,rgb);
            owners::walk(raw,[&](U pos,U n,U owner){std::fill_n(ids.data()+pos,n,owner);});
        }
        labelReceipt=d::tail(labels);
    }
    void finish(const d::Bytes& choose,const d::Bytes& rgb){
        if(high.pixels.empty()){
            require(choose.empty(),"unexpected cold selector");
            high=low;
        }else{
            d::Bill bill;
            seed(high,low,choose,bill);
        }
        apply(high,rgb);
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

struct Live {
    Receipts sent;
    Viewer viewer;
    const pqlift24::Store& store;
    bool waiting=false;
    size_t first=0;
    explicit Live(const pqlift24::Store& s):store(s){}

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
            rgb=d::pack(g,1,d::Pilot,{},raw,colour);
            raw.resize(g.count()*sizeof(U));
            std::memcpy(raw.data(),frame.owners.data(),raw.size());
            ids=d::pack(g,6,d::Delta,{},raw,label);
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
            const auto changes=c::encode<Byte>(g,Selected{map,base},Selected{map,frame.pilot},
                                               false,stats,mask);
            rgb=d::pack(g,1,d::Delta,sent.low,changes,colour);
            owners::Meter spans;
            ids=d::pack(g,7,d::Delta,sent.labels,
                        owners::body(Selected{map,labels},Selected{map,frame.owners},frame.tiles,spans),label);
        }
        viewer.preview(rgb,ids);
        sent.low=d::tail(rgb);sent.labels=d::tail(ids);
        first=rgb.size()+ids.size();
        waiting=true;
        std::cout<<"liftLivePreview arm="<<arm<<" restored="<<reads<<" selected_B="<<selected
                 <<" rgb_B="<<rgb.size()<<" labels_B="<<ids.size()
                 <<" total_B="<<first<<" before_side_raster=1"<<std::endl;
    }

    void finish(const char* arm,const auto& frame){
        require(waiting,"missing live pilot");
        d::Bill colour,selector;
        c::Stats stats;
        d::Bytes choose,rgb;
        const bool cold=sent.high.is_zero();
        if(cold){
            rgb=d::pack(g,1,d::Delta,sent.low,
                        c::encode<Byte>(g,frame.pilot,frame.final,false,stats),colour);
        }else{
            const auto mask=selection(frame.tiles);
            const Lookup map(frame.tiles);
            choose=selectorPacket(sent.high,sent.low,frame.tiles,selector);
            rgb=d::pack(g,1,d::Delta,d::tail(choose),
                        c::encode<Byte>(g,Selected{map,frame.pilot},Selected{map,frame.final},
                                        false,stats,mask),colour);
        }
        viewer.finish(choose,rgb);
        sent.high=d::tail(rgb);
        waiting=false;
        std::cout<<"liftLiveFinal arm="<<arm<<" selector_B="<<choose.size()
                 <<" rgb_B="<<rgb.size()<<" changed="<<stats.changed
                 <<" viewer_copy_B="<<3*(cold?g.count():256*frame.tiles.size())
                 <<" both_B="<<first+choose.size()+rgb.size()
                 <<" viewer_B="<<viewer.bytes()<<" receipts_B="<<sizeof(sent)<<'\n';
    }
};
} // namespace pqlift::transit
