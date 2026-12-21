#pragma once
// Private fixed frame. Reuse the lift packet framing, BLAKE3 checksum
// and Zstd1-or-literal choice. Type 5 is reserved for opening spans.
#include "refine_delivery.h"

namespace pqlabels {
namespace detail {
namespace d=pqrefine::delivery::detail;
using d::Byte;
using d::Bytes;
using d::U;
using d::View;
using Words=std::span<const U>;
inline constexpr U W=1920,H=1080,columns=W/64;
inline constexpr d::Layout g{200,W,H};
inline constexpr Byte tag=5;
inline constexpr size_t limit=64u<<20,maxTiles=2048,maxWrites=256*maxTiles;
// Per nonempty row: two 2-byte fields at most. Per changed run:
// two 2-byte geometry fields and a potentially full 5-byte owner.
inline constexpr size_t maxBody=4+4*H+9*maxWrites;
inline void ensure(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
inline d::Hash identity(Words plane){
    return d::blake3({reinterpret_cast<const Byte*>(plane.data()),plane.size_bytes()});
}
struct Span {U x,length,owner;};
using Row=std::array<Span,W>;
struct Meter {
    d::Bill codec;
    size_t cells=0,rows=0,spans=0,predicted=0,copied=0,changed=0,zero=0;
    size_t geometry=0,labels=0,assembly=0,validated=0;
};

inline void var(Bytes& out,U v){
    while(v>=128){out.push_back(Byte(v|128));v>>=7;}
    out.push_back(Byte(v));
}
inline U get(View& src){
    U v=0;
    for(U n=0;n<=28;n+=7){
        const U b=d::take(src,1);
        ensure(n<28 || b<16,"owner overflow");
        v|=(b&127)<<n;
        if(b<128){ensure(!n || b,"non-minimal varint");return v;}
    }
    throw std::runtime_error("long owner");
}
inline U residual(U value,U predicted){
    return value>=predicted ? 2*(value-predicted) : 2*(predicted-value)-1;
}
inline U restore(U v,U base){
    ensure(v<=2*W,"owner residual");
    const U half=v/2;
    if(!(v&1))return base+half;
    ensure(base>half,"owner span underflow");
    return base-half-1;
}

// Scan only selected 64x4s, in actual raster order. No row wraps,
// no merge across an unchanged site, no special empty-owner sentinel.
// If consecutive nonempty rows have the same run count, predict start,
// length and owner by rank in the preceding row. No mode bits or tile
// table are required by the recipient.
inline Bytes body(const auto& old,const auto& revised,Words tiles,Meter& m){
    ensure(old.size()==g.count() && revised.size()==g.count() && tiles.size()<=maxTiles,
           "opening delivery extent");
    std::array<U,H/4> cover{};
    U next=0;
    for(U id:tiles){
        ensure(id>=next && id<columns*(H/4),"unordered opening tile");
        next=id+1;
        cover[id/columns]|=1u<<(id%columns);
    }
    m.cells=tiles.size();
    Bytes geometry,owners;
    const auto sites=tiles.size()*256;
    geometry.reserve(4+4*H+9*sites);
    owners.reserve(5*sites);
    d::put(geometry,0,4);
    std::array<Row,2> history;
    U nextY=0,previous=0;
    for(U band=0;band<H/4;++band)if(cover[band]){
        for(U y=4*band;y<4*band+4;++y){
            auto& row=history[y&1];
            const auto& above=history[(y&1)^1];
            U n=0;
            for(U bits=cover[band];bits;bits&=bits-1){
                const U left=64*std::countr_zero(bits);
                for(U x=left;x<left+64;++x){
                    const U i=W*y+x,value=revised[i];
                    if(value==old[i])continue;
                    ++m.changed;
                    m.zero+=!value;
                    if(n && row[n-1].owner==value && row[n-1].x+row[n-1].length==x)
                        ++row[n-1].length;
                    else row[n++]={x,1,value};
                }
            }
            if(!n)continue;
            ++m.rows; m.spans+=n;
            const bool aligned=nextY==y && previous==n;
            if(aligned)m.predicted+=n;
            var(geometry,y-nextY); var(geometry,n);
            U right=0;
            for(U k=0;k<n;++k){
                const auto& run=row[k];
                if(aligned){
                    var(geometry,residual(run.x,above[k].x));
                    var(geometry,residual(run.length,above[k].length));
                    var(owners,run.owner^above[k].owner);
                    m.copied+=run.owner==above[k].owner;
                }else{
                    var(geometry,run.x-right);
                    var(geometry,run.length-1);
                    var(owners,run.owner);
                }
                right=run.x+run.length;
            }
            nextY=y+1;
            previous=n;
        }
    }
    m.assembly=sizeof(cover)+sizeof(history)+geometry.capacity()+owners.capacity();
    if(!m.changed)return {};
    m.geometry=geometry.size();
    m.labels=owners.size();
    ensure(m.geometry+m.labels<=maxBody,"opening body budget");
    const U directory=U(m.geometry-4);
    std::memcpy(geometry.data(),&directory,4);
    geometry.insert(geometry.end(),owners.begin(),owners.end());
    return geometry;
}
inline Bytes encode(Words old,const auto& revised,Words tiles,Meter& m){
    const auto raw=body(old,revised,tiles,m);
    return d::pack(g,tag,d::Delta,identity(old),raw,m.codec);
}

// Parse the complete payload before mutation. Header lengths, row
// and column order, residuals, and owner consumption are all checked
// without access to the sender's mask, revised plane or scan state.
inline size_t walk(View raw,auto visit){
    if(raw.empty())return 0;
    const auto size=d::take(raw,4);
    ensure(size && size<raw.size(),"owner directory extent");
    View geometry=raw.first(size),owners=raw.subspan(size);
    Row above;
    U nextY=0,previous=0;
    size_t writes=0;
    while(!geometry.empty()){
        const U skip=get(geometry),n=get(geometry);
        ensure(skip<H-nextY && n && n<=W,"invalid owner row");
        const U y=nextY+skip;
        const bool aligned=!skip && n==previous;
        U right=0;
        for(U k=0;k<n;++k){
            const U a=get(geometry),b=get(geometry),v=get(owners);
            ensure(a<=2*W && b<=2*W,"owner geometry overflow");
            const U x=aligned?restore(a,above[k].x):right+a;
            const U length=aligned?restore(b,above[k].length):b+1;
            const U owner=aligned?v^above[k].owner:v;
            ensure(x>=right && x<W && length && length<=W-x,"invalid owner run");
            ensure(!k || x!=right || above[k-1].owner!=owner,"split owner run");
            writes+=length;
            ensure(writes<=maxWrites,"excess owner sites");
            visit(y*W+x,length,owner);
            above[k]={x,length,owner};
            right=x+length;
        }
        nextY=y+1;
        previous=n;
    }
    ensure(owners.empty(),"extra owner fields");
    return writes;
}
inline size_t receive(std::span<U> live,const Bytes& packet,Meter& m){
    ensure(live.size()==g.count() && packet.size()>=84 && packet.size()<=84+maxBody,
           "opening packet extent");
    auto length=View(packet).subspan(16,4);
    ensure(d::take(length,4)<=maxBody,"opening expansion budget");
    const auto raw=d::unpack(g,tag,d::Delta,identity(live),packet,m.codec);
    m.validated=walk(raw,[](U,U,U){});
    return walk(raw,[&](U at,U n,U owner){std::fill_n(live.data()+at,n,owner);});
}

} // namespace detail

inline size_t check(std::span<const std::uint32_t> old,const auto& revised,
                    std::span<const std::uint32_t> tiles){
    namespace q=detail;
    // Stage bounds exclude the caller's planes. No decoder sideband.
    // Allow one mutable donor, bounded raw body and wire, row arrays,
    // and generous headroom for the same Zstd1 contexts as the baseline.
    q::ensure(old.size()==q::g.count() && old.size_bytes()+q::maxBody+
              ZSTD_compressBound(q::maxBody)+84+2*sizeof(q::Row)+(8u<<20)<q::limit,
              "opening stage budget");
    q::Meter m;
    const auto wire=q::encode(old,revised,tiles,m);
    std::vector<q::U> live(old.begin(),old.end());
    const auto writes=q::receive(live,wire,m);
    q::ensure(m.changed==writes && writes==m.validated && m.geometry+m.labels==m.codec.raw &&
              m.codec.body+84==wire.size(),"compact label accounting");
    for(size_t i=0;i<live.size();++i)
        q::ensure(live[i]==revised[i],"compact label mismatch");
    const auto held=live.capacity()*sizeof(q::U);
    const auto send=std::max(m.assembly,m.codec.send);
    const auto receive=held+m.codec.receive+sizeof(q::Row);
    q::ensure(std::max(send,receive)<q::limit,"opening capacity");
    std::cout<<"liftCompactLabels compared="<<256*m.cells<<" changed="<<writes
             <<" verified="<<live.size()<<" zero="<<m.zero<<" tiles="<<m.cells
             <<" rows="<<m.rows<<" spans="<<m.spans<<" predicted="<<m.predicted
             <<" owner_hits="<<m.copied<<" geometry_B="<<m.geometry<<" values_B="<<m.labels
             <<" raw_B="<<m.codec.raw<<" zstd1_B="<<m.codec.zstd<<" update_B="<<wire.size()
             <<" tile_read_B="<<tiles.size_bytes()<<" compared_B="<<2*256*m.cells*sizeof(q::U)
             <<" prior_B="<<held<<" donor_copy_B="<<old.size_bytes()
             <<" donor_hash_each_B="<<old.size_bytes()<<" packet_hash_each_B="<<wire.size()-32
             <<" parse_B="<<2*m.codec.raw<<" writes_B="<<writes*sizeof(q::U)
             <<" audit_read_B="<<2*old.size_bytes()<<" send_B="<<send
             <<" receive_with_plane_B="<<receive<<" encoder_B="<<m.codec.enc
             <<" decoder_B="<<m.codec.dec<<" receipt="<<q::d::tail(wire).hex()<<'\n';
    return wire.size();
}

namespace detail {

inline void fixtures(){
    auto refuse=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid compact label transfer accepted");
    };
    std::vector<U> a(g.count(),7),b=a;
    const std::array<U,6> tiles{0,1,3,29,30,8099};
    auto paint=[&](U y,U x,U count,U owner){
        std::fill_n(b.begin()+y*W+x,count,owner);
    };
    paint(0,0,128,0);                 // crosses a wide tile
    paint(0,192,7,UINT32_MAX);        // after a skipped tile
    paint(1,2,126,UINT32_MAX);        // positive start, shorter run
    paint(1,192,9,0);
    paint(2,1,127,0);                 // negative start, longer run
    paint(2,192,8,UINT32_MAX);
    paint(3,W-1,1,0); paint(4,0,1,0); // adjacent addresses, different rows
    paint(H-1,W-1,1,UINT32_MAX);
    Meter m;
    const auto wire=encode(a,b,tiles,m);
    ensure(m.cells==6 && m.rows==6 && m.spans==9 && m.predicted==5 &&
           m.changed==408 && m.zero==266,"span fixture counts");
    auto live=a;
    receive(live,wire,m);
    ensure(live==b,"label fixture reconstruction");
    refuse([&]{receive(live,wire,m);}); // no longer the named donor
    ensure(live==b,"replay changed receiver");
    live=a; live[140]=6;               // donor mismatch OUTSIDE edits
    refuse([&]{receive(live,wire,m);});
    live=a;
    auto reject=[&](const Bytes& packet){
        refuse([&]{receive(live,packet,m);});
        ensure(live==a,"partial owner install");
    };
    auto corrupt=wire;
    corrupt.back()^=1;
    reject(corrupt);
    corrupt.pop_back();
    reject(corrupt);
    const auto base=identity(a);
    d::Bill bill;
    // Recompute checksums so the address reader, not the envelope,
    // has to reject these. First span is valid in each bad directory.
    auto bad=[&](const Bytes& body){
        reject(d::pack(g,tag,d::Delta,base,body,bill));
    };
    bad({6,0,0,0, 0,2,0,0,0,0, 9});          // missing last owner
    bad({7,0,0,0, 0,2,0,0,255,14,0, 9,8});   // second x=1920
    bad({6,0,0,0, 0,2,0,0,0,0, 9,9});        // split maximal span
    bad({8,0,0,0, 0,1,0,0,0,1,1,0, 9,0});   // predicted x=-1
    bad({4,0,0,0, 0,1,0,0, 9,1});            // trailing value
    bad({4,0,0,0, 0,1,0,0, 255,255,255,255,16});
    reject(d::pack(g,2,d::Delta,base,{},bill)); // old literal packet type
    Meter empty;
    const auto nop=encode(a,a,{},empty);
    ensure(nop.size()==84 && receive(live,nop,empty)==0 && live==a,"empty update");
    const std::array<U,2> dup{1,1},order{3,2},outside{0,8100};
    for(const auto& badTiles:{dup,order,outside})refuse([&]{
        Meter scratch;
        (void)encode(a,b,badTiles,scratch);
    });
    std::cout<<"liftLabelControls zero=1 max=1 adjacent=1 wrap=1 prediction=1 empty=1"
             <<" stale=1 order=1 type=1 checksum=1 malformed=1 atomic=1\n";
}
} // namespace detail
inline void controls(){detail::fixtures();}
} // namespace pqlabels
