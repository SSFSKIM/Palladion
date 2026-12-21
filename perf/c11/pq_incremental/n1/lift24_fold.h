#pragma once
// Private ordered receiver. Accept exactly the existing live RGB8,
// opening and selector envelopes. Only inspect materializes a picture.
// Independent of the producer, damage planner and the oracle viewer.
#include "lift24_fold_tiles.h"

namespace pqlift::transit {
namespace fold_packet_detail {
constexpr size_t pixels=1920*1080,raster=3*pixels,labelExtent=sizeof(U)*pixels;
constexpr size_t maxBody=raster+5*(pixels/16),limit=96u<<20,tileLimit=48u<<20;
template<class T> size_t storage(const std::vector<T>& v){return v.capacity()*sizeof(T);}

// Live sends the byte-plane arm. Consume its ordered gap stream twice:
// first find the masks, then expand only occupied lanes. Never construct
// a full raster or even the dense per-cell mask used by the live oracle.
inline std::vector<FoldRGB> changes(d::View raw,std::vector<U>* cold=nullptr){
    if(raw.empty())return {};
    const U tag=d::take(raw,3),cells=tag&(c::bitMode-1);
    require(tag==(c::marker|cells) && cells && cells<=g.cells(),"fold correction tag");
    auto gaps=raw;
    U next=0;
    for(U i=0;i<cells;++i){
        const U skip=c::readGap(raw);
        require(skip<g.cells()-next,"fold correction outside raster");
        next+=skip+1;
    }
    auto masks=raw;
    size_t n=0;
    for(U i=0;i<cells;++i){
        const U mask=d::take(raw,2);
        require(mask,"empty fold mask");
        n+=std::popcount(mask);
    }
    require(raw.size()==3*n && (cold || n<=owners::maxWrites),"fold correction extent");
    std::vector<FoldRGB> out;
    out.reserve(n);
    next=0;
    for(U i=0;i<cells;++i){
        const U cell=next+c::readGap(gaps);
        next=cell+1;
        if(cold && (cold->empty() || cold->back()!=cell/16))cold->push_back(cell/16);
        for(U mask=d::take(masks,2);mask;mask&=mask-1){
            const auto j=out.size();
            // Restoring onto zero yields the modular RGB8 addition,
            // independent of the actual (still compressed) donor pixel.
            c::Pixel<Byte> delta{};
            c::restore<Byte>(delta.data(),{raw[j],raw[n+j],raw[2*n+j]});
            out.push_back({U(g.address(cell,std::countr_zero(mask))),delta});
        }
    }
    return out;
}

inline std::vector<U> selection(d::View data,const d::Hash& preview){
    require(data.size()==d::digestBytes+mapBytes && !(data.back()&0xf0) &&
            std::equal(preview.bytes.begin(),preview.bytes.end(),data.begin()),
            "wrong folded preview or selector");
    std::vector<U> ids;
    ids.reserve(owners::maxTiles);
    for(U t=0;t<tileCount;++t)if(data[d::digestBytes+t/8]&(1u<<(t%8))){
        require(ids.size()<owners::maxTiles,"non-local fold selector");
        ids.push_back(t);
    }
    return ids;
}

// Costs include retained storage, named working objects, codec workspace
// and the live vector capacities at each phase. Borrowed packet buffers
// are reported separately; Inspect reads packets already in the Fold.
struct Cost {
    size_t peak=0,decoded=0,hashed=0,codec=0,calls=0;
    void charge(size_t n){
        require(n<=limit,"fold peak");
        peak=std::max(peak,n);
    }
    d::Bytes read(d::Layout frame,Byte tag,d::Kind kind,const d::Hash& prior,
                  const d::Bytes& packet,size_t bound,size_t live){
        require(packet.size()>=d::baseHeader+d::digestBytes && packet.size()<=bound+84 &&
                live+bound+c::codecReserve<=limit,"fold input budget");
        auto length=d::View(packet).subspan(16,4);
        require(d::take(length,4)<=bound,"fold expansion bound");
        d::Bill bill;
        auto raw=d::unpack(frame,tag,kind,prior,packet,bill);
        charge(live+raw.capacity()+bill.dec);
        decoded+=raw.size();
        hashed+=packet.size()-d::digestBytes;
        codec=std::max(codec,bill.dec);
        ++calls;
        return raw;
    }
    void report()const{
        std::cout<<" unpack_calls="<<calls<<" decoded_B="<<decoded<<" packet_hash_B="<<hashed
                 <<" decoder_peak_B="<<codec<<" phase_peak_B="<<peak<<'\n';
    }
};
} // namespace fold_packet_detail

class Fold {
    using Bytes=d::Bytes;
    using Cost=fold_packet_detail::Cost;
    enum class Phase { blank, opening, complete, pending };
    const d::Layout layout;
    Phase phase=Phase::blank;
    Receipts current;
    Bytes baseRGB,baseIDs;
    FoldTiles tiles;
    size_t wire=0;
    mutable size_t peak=0;
    friend void foldControls();

    static constexpr size_t fixed=sizeof(Cost)+sizeof(d::Bill)+2*sizeof(Bytes)+
        sizeof(std::vector<FoldRGB>)+sizeof(std::vector<FoldLabel>)+sizeof(std::vector<U>);
    size_t shell()const{return sizeof(*this)-sizeof(tiles)+baseRGB.capacity()+baseIDs.capacity();}
    void tileWork(Cost& cost,size_t extra,auto op)const{
        const auto live=shell()+fixed+extra;
        require(live+fold_packet_detail::tileLimit<=fold_packet_detail::limit,"fold tile admission");
        op();
        cost.charge(live+tiles.peakBytes());
    }
    void initial(const Bytes& rgb,const Bytes& ids,Cost& cost){
        using namespace fold_packet_detail;
        const size_t live=bytes()+fixed;
        // Validate both absolute packets once. Discard each raw body
        // immediately. Do not retain the sender's compressBound reserves.
        require(cost.read(layout,1,d::Pilot,{},rgb,raster,live).size()==raster,"cold fold pilot");
        require(cost.read(layout,6,d::Delta,{},ids,labelExtent,live).size()==labelExtent,"cold fold owners");
        Bytes a(rgb.begin(),rgb.end()),b(ids.begin(),ids.end());
        cost.charge(live+a.capacity()+b.capacity());
        baseRGB.swap(a);baseIDs.swap(b);
    }

public:
    explicit Fold(U frame):layout{frame,g.w,g.h}{}
    size_t bytes()const{return shell()+tiles.bytes();}
    size_t peakBytes()const{return peak;}
    size_t wireBytes()const{return wire;}

    void preview(const Bytes& rgb,const Bytes& ids){
        using namespace fold_packet_detail;
        const bool cold=phase==Phase::blank;
        require(cold || phase==Phase::complete,"duplicate fold preview");
        const size_t before=bytes();
        Cost cost;
        size_t changed=0,spans=0,writes=0,events=0;
        if(cold)initial(rgb,ids,cost);
        else{
            const size_t live=before+fixed;
            std::vector<FoldRGB> edits;
            {
                const auto raw=cost.read(layout,1,d::Delta,current.low,rgb,maxBody,live);
                edits=changes(raw);
                changed=edits.size();
                cost.charge(live+raw.capacity()+storage(edits));
            }
            std::vector<FoldLabel> runs;
            {
                const auto raw=cost.read(layout,7,d::Delta,current.labels,ids,
                                         owners::maxBody,live+storage(edits));
                writes=owners::walk(raw,[&](U,U,U){++spans;});
                runs.reserve(spans);
                owners::walk(raw,[&](U pos,U n,U value){runs.push_back({pos,n,value});});
                events=storage(edits)+storage(runs);
                cost.charge(live+raw.capacity()+events+sizeof(owners::Row));
            }
            tileWork(cost,events,[&]{tiles.preview(edits,runs);});
        }
        current.low=d::tail(rgb);
        current.labels=d::tail(ids);
        phase=cold?Phase::opening:Phase::pending;
        wire+=rgb.size()+ids.size();
        peak=cost.peak;
        std::cout<<"liftFoldPreview frame="<<layout.frame<<" cold="<<cold
                 <<" wire_B="<<rgb.size()+ids.size()<<" external_B="<<rgb.capacity()+ids.capacity()
                 <<" cumulative_B="<<wire<<" anchor_copy_B="<<(cold?rgb.size()+ids.size():0)
                 <<" changed="<<changed<<" spans="<<spans<<" owner_writes="<<writes
                 <<" event_B="<<events<<" before_B="<<before<<" retained_B="<<bytes();
        cost.report();
    }

    void finish(const Bytes& choose,const Bytes& rgb){
        using namespace fold_packet_detail;
        const bool cold=phase==Phase::opening;
        require((cold || phase==Phase::pending) && choose.empty()==cold,"wrong folded final phase");
        Cost cost;
        const size_t before=bytes(),live=before+fixed;
        std::vector<U> selected;
        if(cold)selected.reserve(tileCount);
        else{
            // The envelope binds the preceding final. Its body binds
            // this preview. The final packet in turn names the selector.
            const auto raw=cost.read(layout,3,d::Delta,current.high,choose,d::digestBytes+mapBytes,live);
            selected=fold_packet_detail::selection(raw,current.low);
            cost.charge(live+raw.capacity()+storage(selected));
        }
        std::vector<FoldRGB> edits;
        {
            const auto raw=cost.read(layout,1,d::Delta,cold?current.low:d::tail(choose),
                                     rgb,maxBody,live+storage(selected));
            edits=changes(raw,cold?&selected:nullptr);
            cost.charge(live+storage(selected)+raw.capacity()+storage(edits));
        }
        // FoldTiles verifies that preview edits (including labels) and
        // all final corrections are covered before resetting WHOLE tiles.
        // On cold start there is nothing outside the corrections to clear.
        const size_t events=storage(selected)+storage(edits);
        tileWork(cost,events,[&]{tiles.finish(selected,edits);});
        current.high=d::tail(rgb);
        phase=Phase::complete;
        wire+=choose.size()+rgb.size();
        peak=cost.peak;
        std::cout<<"liftFoldFinal frame="<<layout.frame<<" cold="<<cold
                 <<" wire_B="<<choose.size()+rgb.size()<<" external_B="<<choose.capacity()+rgb.capacity()
                 <<" cumulative_B="<<wire<<" selected="<<selected.size()<<" changed="<<edits.size()
                 <<" event_B="<<events<<" before_B="<<before<<" retained_B="<<bytes()
                 <<" anchor_B="<<baseRGB.capacity()+baseIDs.capacity()<<" tiles_B="<<tiles.bytes();
        cost.report();
    }

    void inspect(Viewer& v)const{
        using namespace fold_packet_detail;
        require(phase!=Phase::blank && v.layout.frame==layout.frame && !v.low.done && !v.high.done &&
                v.ids.empty() && v.low.pixels.empty() && v.high.pixels.empty(),"wrong fold destination");
        const bool complete=phase==Phase::complete;
        Cost cost;
        Viewer out(layout.frame);
        const auto live=[&]{return bytes()+fixed+v.bytes()+out.bytes();};
        {
            const auto raw=cost.read(layout,6,d::Delta,{},baseIDs,labelExtent,live());
            require(raw.size()==labelExtent,"inspect labels");
            out.ids.resize(pixels);
            std::memcpy(out.ids.data(),raw.data(),labelExtent);
            cost.charge(live()+raw.capacity());
        }
        out.low.pixels=cost.read(layout,1,d::Pilot,{},baseRGB,raster,live());
        if(complete)out.high.pixels.resize(raster);
        tileWork(cost,v.bytes()+out.bytes(),[&]{tiles.apply(out);});
        v.low.pixels.swap(out.low.pixels);
        v.high.pixels.swap(out.high.pixels);
        v.ids.swap(out.ids);
        v.low.id=current.low;
        v.labelReceipt=current.labels;
        v.high.id=complete?current.high:d::Hash{};
        peak=cost.peak;
        std::cout<<"liftFoldInspect frame="<<layout.frame<<" final="<<complete
                 <<" read_B="<<baseRGB.size()+baseIDs.size()<<" label_copy_B="<<labelExtent
                 <<" viewer_B="<<v.bytes()<<" retained_B="<<bytes()<<" cumulative_B="<<wire;
        cost.report();
    }
};

// These post-seal controls exercise the normal dispatch methods, not the
// producer or the live oracle. No cold images are required for rejection:
// install only a predecessor's receipt tuple and the expected protocol phase.
inline void foldControls(){
    foldTileControls();
    Fold f(200);
    f.phase=Fold::Phase::complete;
    f.current.low.bytes[0]=1;
    f.current.high.bytes[0]=2;
    f.current.labels.bytes[0]=3;
    const auto before=f.current;
    const auto size=f.bytes();
    const auto here=f.layout;
    const d::Layout away{201,g.w,g.h};
    d::Bill bill;
    size_t refused=0;
    // Require rejection by the intended check, not by a later tile
    // operation on the deliberately unpopulated fixture.
    const char* frame="wrong frame or transfer type";
    const char* donor="wrong pilot";
    const char* malformed="short delivery";
    auto reject=[&](const char* why,auto call){
        const auto phase=f.phase;
        try{call();throw std::logic_error("invalid folded dispatch accepted");}
        catch(const std::runtime_error& e){
            if(std::strcmp(e.what(),why))throw;
            ++refused;
        }
        require(f.phase==phase && f.bytes()==size && !f.wireBytes() && !f.peakBytes() &&
                f.current.low==before.low && f.current.high==before.high &&
                f.current.labels==before.labels,"fold refusal changed state");
    };
    const auto low=d::pack(here,1,d::Delta,before.low,{},bill);
    const auto ids=d::pack(here,7,d::Delta,before.labels,{},bill);
    reject(frame,[&]{f.preview(d::pack(away,1,d::Delta,before.low,{},bill),ids);});
    reject(frame,[&]{f.preview(low,d::pack(away,7,d::Delta,before.labels,{},bill));});
    reject(donor,[&]{f.preview(d::pack(here,1,d::Delta,before.high,{},bill),ids);});
    reject(donor,[&]{f.preview(low,d::pack(here,7,d::Delta,before.low,{},bill));});
    reject(malformed,[&]{f.preview(low,d::pack(here,7,d::Delta,before.labels,{1},bill));});
    reject("wrong folded final phase",[&]{f.finish({},low);});
    f.phase=Fold::Phase::pending;
    reject("duplicate fold preview",[&]{f.preview(low,ids);});
    // Give each wrong selector a correctly chained final packet so a
    // mismatched tail cannot accidentally satisfy the rejection.
    auto badSelector=[&](const char* why,d::Layout layout,d::Hash high,d::Hash pilot){
        const auto pick=selectorPacket(high,pilot,{},bill,layout);
        const auto edit=d::pack(here,1,d::Delta,d::tail(pick),{},bill);
        reject(why,[&]{f.finish(pick,edit);});
    };
    badSelector(frame,away,before.high,before.low);
    badSelector(donor,here,before.labels,before.low);
    badSelector("wrong folded preview or selector",here,before.high,before.labels);
    const auto pick=selectorPacket(before.high,before.low,{},bill,here);
    reject(frame,[&]{f.finish(pick,d::pack(away,1,d::Delta,d::tail(pick),{},bill));});
    reject(donor,[&]{f.finish(pick,low);});
    reject(malformed,[&]{f.finish(pick,d::pack(here,1,d::Delta,d::tail(pick),{1},bill));});
    // Two changed sites in distinct wide tiles, plane-major green and
    // green-relative channels. Include -1, +1 and the modular half range.
    d::Bytes raw;
    d::put(raw,c::marker|2,3);
    c::gap(raw,0);c::gap(raw,15);
    d::put(raw,1,2);d::put(raw,0x8000,2);
    raw.insert(raw.end(),{1,2,4,255,2,1});
    std::vector<U> selected;
    const auto events=fold_packet_detail::changes(raw,&selected);
    require(events.size()==2 && events[0].pos==0 && events[1].pos==3*g.w+67 &&
            events[0].delta==std::array<Byte,3>{1,255,0} &&
            events[1].delta==std::array<Byte,3>{129,1,0} &&
            selected==std::vector<U>{0,1},"fold modular residual or cell order");
    std::cout<<"liftFoldControls refusals="<<refused
             <<" wrong_frame=4 selector_donors=2 malformed=2 modular=2\n";
}
} // namespace pqlift::transit
