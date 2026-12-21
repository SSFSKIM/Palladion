#pragma once
// Single frame, trusted process. Reconstruct the two edited RGB8 publications
// and one opening label plane from actual wire bytes. The receiver sees only
// serialized selectors, never the planner. It has one or two old pictures.
#include "correction_delivery.h"
#include "lift24_labels.h"

namespace pqlift::transit {
namespace d=pqrefine::delivery::detail;
namespace c=pqcorrect::impl;
using d::require;
using d::Byte;
using d::U;
constexpr d::Layout g{200,1920,1080};
using Tiles=std::span<const U>;
using Labels=std::span<const U>;

inline d::Bytes selection(Tiles tiles){
    require(tiles.size()<=g.count()/512,"expected local repair");
    d::Bytes mask(g.cells());
    U next=0;
    for(U tile:tiles){
        require(tile>=next&&tile<g.count()/256,"invalid lift tile");
        next=tile+1;
        std::fill_n(mask.begin()+16*tile,16,Byte(1));
    }
    return mask;
}

// The third lane is a point query, not RGB alpha. Use a distinct packet
// type (2, reserved here; no 16-bit colour) and name the live plane by
// its exact bytes. Receiver validates the complete order before writes.
inline size_t labels(Labels old,const auto& revised,d::View selected){
    require(old.size()==g.count()&&revised.size()==g.count(),"label shape");
    std::vector<U> live(old.begin(),old.end());
    const auto hash=d::blake3({reinterpret_cast<const Byte*>(live.data()),old.size_bytes()});
    d::Bill bill;
    d::Bytes raw;
    size_t compared=0;
    for(U cell=0;cell<g.cells();++cell)if(selected[cell]){
        for(U k=0;k<16;++k){
            const auto p=g.address(cell,k);
            ++compared;
            if(old[p]==revised[p])continue;
            d::put(raw,16*cell+k,3);
            d::put(raw,revised[p],4);
        }
    }
    const auto wire=d::pack(g,2,d::Delta,hash,raw,bill);
    const auto send=bill.send;
    d::Bytes().swap(raw);
    const auto body=d::unpack(g,2,d::Delta,hash,wire,bill);
    d::View in=body;
    U next=0;
    while(!in.empty()){
        const U p=d::take(in,3);
        require(p>=next&&p<g.count(),"label order");
        next=p+1;
        (void)d::take(in,4);
    }
    in=body;
    while(!in.empty()){
        const U p=d::take(in,3);
        live[g.address(p/16,p%16)]=d::take(in,4);
    }
    for(size_t p=0;p<live.size();++p)require(live[p]==revised[p],"stale opening label");
    std::cout<<"liftLabels compared="<<compared<<" changed="<<body.size()/7
             <<" verified="<<live.size()<<" raw_B="<<body.size()<<" update_B="<<wire.size()
             <<" prior_B="<<old.size_bytes()<<" donor_hash_B="<<old.size_bytes()
             <<" send_B="<<send<<" receive_B="<<bill.receive<<'\n';
    return wire.size();
}

inline size_t correct(const char* name,d::Image& live,const auto& a,const auto& b,d::View mask={}){
    c::admit<Byte>(g,a,b);
    c::Stats stats;
    d::Bill bill;
    // Fixed byte planes. Do not choose a layout after observing size.
    const auto wire=d::pack(g,1,d::Delta,live.id,c::encode<Byte>(g,a,b,false,stats,mask),bill);
    const auto writes=c::install<Byte>(g,live,wire,bill);
    require(writes==stats.changed,"lift correction writes");
    for(size_t p=0;p<g.count();++p){
        const auto expected=d::pixel<Byte>(b[p]);
        require(!std::memcmp(live.pixels.data()+3*p,expected.data(),3),"wrong edited RGB8");
    }
    // The verified packet binds the previous receipt. Use it as the
    // next base, not a new full encoding of the revised image.
    live.id=d::tail(wire);
    live.done=false;
    const size_t compared=mask.empty()?g.count():16*std::count(mask.begin(),mask.end(),Byte(1));
    std::cout<<"liftPacket transition="<<name<<" compared="<<compared
             <<" mask_B="<<mask.size()<<" changed="<<writes<<" verified="<<g.count()
             <<" source_B="<<2*(compared+writes)*sizeof(d::RGB)
             <<" raw_B="<<bill.raw<<" update_B="<<wire.size()
             <<" send_B="<<std::max(stats.assemble,bill.send)
             <<" receive_B="<<bill.receive+2*g.cells()+sizeof(c::Octet<Byte>)<<'\n';
    return wire.size();
}

inline void stale(const d::Image& live,const d::Hash& previous){
    d::Bill bill;
    auto test=live;
    const auto old=d::pack(g,1,d::Delta,previous,{},bill);
    bool refused=false;
    try{(void)c::install<Byte>(g,test,old,bill);}
    catch(const std::runtime_error&){refused=true;}
    require(refused&&!test.done&&test.pixels==live.pixels,"late packet not rejected");
}

// The viewer already has a revised preview everywhere, and the previous
// final. Reuse the latter outside damage and refine the former inside.
// Send the actual selector; never use the verifier's tile list at decode.
constexpr size_t tileCount=1920*1080/256,mapBytes=(tileCount+7)/8;
inline size_t seed(d::Image& prior,const d::Image& preview,const d::Bytes& wire,d::Bill& bill,
                   d::Layout layout=g){
    require(layout.w==g.w&&layout.h==g.h&&!prior.done&&!preview.done&&prior.pixels.size()==g.count()*3&&
            preview.pixels.size()==prior.pixels.size(),"two-source donor shape");
    // Type 3 is reserved for a two-source selector in this private trial.
    const auto data=d::unpack(layout,3,d::Delta,prior.id,wire,bill);
    require(data.size()==d::digestBytes+mapBytes&&
            std::equal(preview.id.bytes.begin(),preview.id.bytes.end(),data.begin())&&
            !(data.back()&0xf0),"two-source preview or selector");
    size_t tiles=0;
    for(size_t t=0;t<tileCount;++t)if(data[d::digestBytes+t/8]&(1u<<(t%8))){
        ++tiles;
        for(int row=0;row<4;++row){
            const auto pos=3*layout.address(16*t,4*row);
            std::memcpy(prior.pixels.data()+pos,preview.pixels.data()+pos,64*3);
        }
    }
    prior.id=d::tail(wire);
    return tiles;
}

inline d::Bytes selectorPacket(d::Hash prior,d::Hash preview,Tiles tiles,d::Bill& bill,
                               d::Layout layout=g){
    require(layout.w==g.w&&layout.h==g.h,"two-source selector shape");
    d::Bytes body(preview.bytes.begin(),preview.bytes.end());
    body.resize(d::digestBytes+mapBytes);
    for(U t:tiles)body.at(d::digestBytes+t/8)|=Byte(1u<<(t%8));
    return d::pack(layout,3,d::Delta,prior,body,bill);
}

inline size_t combine(d::Image& prior,const d::Image& preview,const auto& low,const auto& high,
                      d::View mask,Tiles tiles){
    d::Bill bill;
    const auto wire=selectorPacket(prior.id,preview.id,tiles,bill);
    // Each of the two donor checks must independently precede writes.
    for(bool wrongPreview:{false,true}){
        auto test=prior;
        auto other=preview;
        (wrongPreview?other:test).id.bytes[0]^=1;
        bool rejected=false;
        d::Bill ignored;
        try{(void)seed(test,other,wire,ignored);}
        catch(const std::runtime_error&){rejected=true;}
        require(rejected&&test.pixels==prior.pixels,"unbound two-source reconstruction");
    }
    require(seed(prior,preview,wire,bill)==tiles.size(),"lost selector tile");
    // The colour encoder reads low only where prior was replaced by
    // preview bytes. Exact verification covers the whole receiver plane.
    const auto edit=correct("B8inside+A24outside-B24",prior,low,high,mask);
    std::cout<<"liftSelector wire_B="<<wire.size()<<" raw_B="<<bill.raw
             <<" changed_tiles="<<tiles.size()<<" copy_B="<<tiles.size()*256*3
             <<" refinement_B="<<edit<<" total_B="<<wire.size()+edit
             <<" oldRejected=1 previewRejected=1\n";
    return wire.size()+edit;
}

inline void compare(const auto& a,const auto& b){
    const auto mask=selection(b.tiles);
    const size_t literal=labels(a.owners,b.owners,mask);
    pqlabels::controls();
    const size_t owners=pqlabels::check(a.owners,b.owners,b.tiles);
    // A24 is common. In the two-picture trial, retain A8 as well:
    // outside the proof domain B8 inherits A8 and B24 inherits A24.
    // With just A24, both rate transitions need a global comparison.
    d::Bill pilot,prior;
    const auto final=d::full<Byte>(g,a.final,d::Pilot,prior);
    // A receiver short on memory can instead store a lossless inverse
    // correction. Exercise the full A24 -> A8 -> B8 chain: a decoded
    // inverse has a different receipt from a standalone pilot packet.
    size_t inverseStorage,inversePreview,composite;
    {
        auto restored=final;
        inverseStorage=correct("A24-A8",restored,a.final,a.pilot);
        inversePreview=correct("restoredA8-B8",restored,a.pilot,b.pilot,mask);
        auto target=final;
        composite=combine(target,restored,b.pilot,b.final,mask,b.tiles);
    }
    size_t twoPreview,twoFinal,onePreview,oneFinal;
    {
        auto low=d::full<Byte>(g,a.pilot,d::Pilot,pilot);
        auto high=final;
        twoPreview=correct("A8-B8",low,a.pilot,b.pilot,mask);
        twoFinal=correct("A24-B24",high,a.final,b.final,mask);
    }
    {
        auto only=final;
        onePreview=correct("A24-B8",only,a.final,b.pilot);
        stale(only,final.id);
        oneFinal=correct("B8-B24",only,b.pilot,b.final);
    }
    std::cout<<"liftDelivery tiles="<<b.tiles.size()<<" oldRGB8_B="<<g.count()*3
             <<" literalLabels_B="<<literal<<" spanLabels_B="<<owners
             <<" oldLabels_B="<<g.count()*sizeof(U)<<" extraDonor_B="<<g.count()*3
             <<" standaloneA8_B="<<pilot.wire<<" standaloneA24_B="<<prior.wire
             <<" inverseStorage_B="<<inverseStorage<<" restoredTemp_B="<<final.pixels.size()
             <<" restoredCopy_B="<<final.pixels.size()<<" selectorWorkingCopy_B="<<final.pixels.size()
             <<" restoredBoth_B="<<inversePreview+twoFinal+owners
             <<" compositeBoth_B="<<inversePreview+composite+owners
             <<" onePreview_B="<<onePreview+owners<<" oneBoth_B="<<onePreview+oneFinal+owners
             <<" twoPreview_B="<<twoPreview+owners<<" twoBoth_B="<<twoPreview+twoFinal+owners
             <<" finalOnly_B="<<twoFinal+owners<<" lateRejected=1\n";
}
} // namespace pqlift::transit

namespace pqlift {
inline void delivery(const auto& a,const auto& b){transit::compare(a,b);}
} // namespace pqlift
