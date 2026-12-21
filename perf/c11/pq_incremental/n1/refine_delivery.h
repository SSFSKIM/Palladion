#pragma once
// Private post-seal colour delivery. One exposure, one verified pilot,
// one refinement. Neither opening labels nor the refinement policy are
// inputs to the recipient. The two precision trials are independent.
#include "palladion/ir/hash.h"
#include <zstd.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace pqrefine::delivery {
namespace detail {
using Byte=std::uint8_t;
using U=std::uint32_t;
using Bits=std::uint64_t;
using Bytes=std::vector<Byte>;
using View=std::span<const Byte>;
using RGB=std::array<double,3>;
using Frame=std::span<const RGB>;
using palladion::ir::Hash;
using palladion::ir::blake3;
static_assert(std::endian::native==std::endian::little && sizeof(float)==4 && sizeof(double)==8);

inline void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
struct Layout {
    U frame,w,h;
    size_t count()const{return size_t(w)*h;}
    size_t cells()const{return count()/16;}
    size_t address(U cell,U bit)const{
        return (4*(cell/(w/4))+bit/4)*w+4*(cell%(w/4))+bit%4;
    }
};
enum Kind : Byte { Pilot=1, Mixed=2, Delta=3 };
constexpr size_t baseHeader=20,digestBytes=32;
struct Bill {
    size_t wire=0,raw=0,body=0,zstd=0,enc=0,dec=0,send=0,receive=0;
};
struct Image {
    Bytes pixels;
    Hash id;
    bool done=false;
};
inline void put(Bytes& out,U v,int n){
    for(int i=0;i<n;++i)out.push_back(Byte(v>>(8*i)));
}
inline U take(View& v,int n){
    require(v.size()>=size_t(n),"short delivery");
    U x=0;
    for(int i=0;i<n;++i)x|=U(v[i])<<(8*i);
    v=v.subspan(n);
    return x;
}
inline Hash tail(View v){
    require(v.size()>=digestBytes,"short receipt");
    Hash h;
    std::memcpy(h.bytes.data(),v.last(digestBytes).data(),digestBytes);
    return h;
}

// Same lossless Zstd1-or-literal choice on all three arms. The checksum
// covers framing and payload; the patch names the exact pilot receipt.
inline Bytes pack(Layout g,Byte width,Kind kind,const Hash& donor,const Bytes& raw,Bill& m){
    const size_t header=baseHeader+(kind==Delta ? digestBytes : 0);
    const auto bound=raw.empty()?0:ZSTD_compressBound(raw.size());
    Bytes wire;
    wire.reserve(header+bound+digestBytes);
    put(wire,0x31445250,4); put(wire,g.frame,4); put(wire,g.w,2); put(wire,g.h,2);
    put(wire,width,1); put(wire,kind,1); put(wire,0,2); put(wire,U(raw.size()),4);
    if(kind==Delta)wire.insert(wire.end(),donor.bytes.begin(),donor.bytes.end());
    require(wire.size()==header,"delivery framing");
    m.raw=raw.size();
    if(!raw.empty()){
        wire.resize(header+bound);
        std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> z(ZSTD_createCCtx(),ZSTD_freeCCtx);
        require(bool(z),"delivery encoder");
        const auto n=ZSTD_compressCCtx(z.get(),wire.data()+header,bound,raw.data(),raw.size(),1);
        require(!ZSTD_isError(n),"delivery compression");
        m.enc=ZSTD_sizeof_CCtx(z.get());
        m.zstd=n;
        wire[14]=Byte(n<raw.size());
        if(n>=raw.size())std::memcpy(wire.data()+header,raw.data(),raw.size());
        wire.resize(header+std::min(n,raw.size()));
    }
    m.body=wire.size()-header;
    const auto digest=blake3(wire);
    wire.insert(wire.end(),digest.bytes.begin(),digest.bytes.end());
    m.wire=wire.size();
    m.send=raw.capacity()+wire.capacity()+m.enc;
    return wire;
}

inline Bytes unpack(Layout g,Byte width,Kind kind,const Hash& donor,const Bytes& wire,Bill& m){
    View data=wire;
    require(data.size()>=baseHeader+digestBytes,"short image");
    data=data.first(data.size()-digestBytes);
    require(blake3(data)==tail(wire),"delivery checksum");
    require(take(data,4)==0x31445250 && take(data,4)==g.frame &&
            take(data,2)==g.w && take(data,2)==g.h && take(data,1)==width &&
            take(data,1)==kind,"wrong frame or transfer type");
    const auto codec=take(data,2),n=take(data,4);
    const size_t raster=g.count()*3*width;
    if(kind==Delta){
        require(data.size()>=digestBytes && n<=raster+5*g.cells() &&
                std::equal(donor.bytes.begin(),donor.bytes.end(),data.begin()),"wrong pilot");
        data=data.subspan(digestBytes);
    }else require(n==raster,"wrong full size");
    Bytes out(n);
    if(codec==0){
        require(data.size()==n,"literal size");
        std::copy(data.begin(),data.end(),out.begin());
    }else{
        require(codec==1 && n && !data.empty() && data.size()<n &&
                ZSTD_findFrameCompressedSize(data.data(),data.size())==data.size() &&
                ZSTD_getFrameContentSize(data.data(),data.size())==n,"delivery zstd extent");
        std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> z(ZSTD_createDCtx(),ZSTD_freeDCtx);
        require(z && ZSTD_decompressDCtx(z.get(),out.data(),n,data.data(),data.size())==n,
                "delivery decompress");
        m.dec=ZSTD_sizeof_DCtx(z.get());
    }
    m.receive=wire.capacity()+out.capacity()+m.dec;
    return out;
}

struct Wider {};
template<class T> using Pixel=std::array<T,3>;
template<class T> Pixel<T> pixel(const RGB& rgb){
    Pixel<T> p{};
    for(int c=0;c<3;++c){
        const double v=rgb[c];
        require(v>=0 && v<=255,"bad delivery colour");
        if constexpr(sizeof(T)==1)p[c]=Byte(std::floor(float(v)+.5f));
        else if constexpr(sizeof(T)==4){
            if(std::bit_cast<Bits>(double(float(v)))!=std::bit_cast<Bits>(v))throw Wider{};
            p[c]=std::bit_cast<U>(float(v));
        }else p[c]=std::bit_cast<Bits>(v);
    }
    return p;
}
template<class T> void verify(View image,Frame expected){
    constexpr auto stride=sizeof(Pixel<T>);
    require(image.size()==stride*expected.size(),"short reconstructed raster");
    for(const auto& v:expected){
        const auto p=pixel<T>(v);
        require(!std::memcmp(image.data(),p.data(),stride),"reconstructed pixel mismatch");
        image=image.subspan(stride);
    }
}
template<class T> Image full(Layout g,Frame source,Kind kind,Bill& m){
    static_assert(sizeof(Pixel<T>)==3*sizeof(T));
    constexpr auto stride=sizeof(Pixel<T>);
    Bytes wire;
    {
        Bytes raw(source.size()*stride);
        for(size_t i=0;i<source.size();++i){
            const auto p=pixel<T>(source[i]);
            std::memcpy(raw.data()+i*stride,p.data(),stride);
        }
        wire=pack(g,sizeof(T),kind,{},raw,m);
    }
    Image image{unpack(g,sizeof(T),kind,{},wire,m),tail(wire)};
    verify<T>(image.pixels,source);
    return image;
}

// One sorted absolute 24-bit cell ID and 16-bit changed-pixel mask per
// touched cell. Pixel residuals are bitwise XOR, not colour arithmetic.
// The receiver has neither the selector bitmap nor a pristine mixed frame.
struct Counts { size_t selected=0,cells=0,changed=0,channels=0; };
template<class T> Bytes delta(Layout g,Frame pilot,Frame mixed,View flags,Counts& n){
    constexpr size_t stride=sizeof(Pixel<T>);
    for(auto f:flags){require(f<=1,"delivery mask"); n.selected+=f;}
    Bytes out;
    out.reserve(n.selected*(5+16*stride));
    for(U id=0;id<flags.size();++id)if(flags[id]){
        U bits=0;
        size_t start=0;
        for(U k=0;k<16;++k){
            const auto at=g.address(id,k);
            const auto a=pixel<T>(pilot[at]),b=pixel<T>(mixed[at]);
            if(a==b)continue;
            if(!bits){
                ++n.cells;
                put(out,id,3);
                start=out.size();
                put(out,0,2);
            }
            bits|=1u<<k;
            ++n.changed;
            Pixel<T> d;
            for(int c=0;c<3;++c){d[c]=a[c]^b[c]; n.channels+=d[c]!=0;}
            const auto v=std::bit_cast<std::array<Byte,stride>>(d);
            out.insert(out.end(),v.begin(),v.end());
        }
        if(bits){out[start]=Byte(bits); out[start+1]=Byte(bits>>8);}
    }
    require(out.size()==n.cells*5+n.changed*stride,"sparse accounting");
    return out;
}

template<class T> size_t apply(Layout g,Image& pilot,const Bytes& wire,Bill& m){
    constexpr size_t stride=sizeof(Pixel<T>);
    require(!pilot.done && pilot.pixels.size()==g.count()*stride,"not a live pilot");
    const auto raw=unpack(g,sizeof(T),Delta,pilot.id,wire,m);
    // First walk the addresses and lengths only. Malformed tails cannot
    // leave a partially published preview; no second full raster needed.
    View cursor=raw;
    U next=0;
    while(!cursor.empty()){
        const auto id=take(cursor,3),bits=take(cursor,2);
        const auto n=stride*std::popcount(bits);
        require(id>=next && id<g.cells() && bits && cursor.size()>=n,"bad delivery cell");
        cursor=cursor.subspan(n);
        next=id+1;
    }
    cursor=raw;
    size_t writes=0;
    while(!cursor.empty()){
        const auto id=take(cursor,3);
        for(U bits=take(cursor,2);bits;bits&=bits-1){
            const auto at=stride*g.address(id,std::countr_zero(bits));
            for(size_t j=0;j<stride;++j)pilot.pixels[at+j]^=cursor[j];
            cursor=cursor.subspan(stride);
            ++writes;
        }
    }
    pilot.done=true;
    return writes;
}

template<class T> Counts trial(Layout g,Frame a,Frame b,View flags,bool log){
    constexpr auto stride=sizeof(Pixel<T>);
    require(g.w && g.h && g.w<=1920 && g.h<=1080 && g.w%4==0 && g.h%4==0 &&
            a.size()==g.count() && b.size()==a.size() && flags.size()==g.cells(),"delivery size");
    Bill first,again,patch;
    auto resident=full<T>(g,a,Pilot,first);
    // Independent full baseline: no dictionary, donor, selection or patch.
    (void)full<T>(g,b,Mixed,again);
    Counts n;
    const auto wire=pack(g,sizeof(T),Delta,resident.id,delta<T>(g,a,b,flags,n),patch);
    const auto writes=apply<T>(g,resident,wire,patch);
    require(writes==n.changed && patch.wire==84+patch.body && first.wire==52+first.body &&
            again.wire==52+again.body,"delivery ledger");
    verify<T>(resident.pixels,b); // also proves unchanged outside selection
    if(log){
        const auto held=sizeof(Image)+resident.pixels.capacity();
        std::cout<<"refineDelivery frame="<<g.frame<<" bytes_per_channel="<<sizeof(T)
                 <<" selected4="<<n.selected<<" compared="<<16*n.selected
                 <<" changed4="<<n.cells<<" changed="<<n.changed<<" channels="<<n.channels
                 <<" verified="<<g.count()<<" writes="<<writes<<" label_B=0"
                 <<" full_raw_B="<<first.raw<<" delta_raw_B="<<patch.raw
                 <<" address_B="<<5*n.cells<<" xor_B="<<stride*n.changed
                 <<" pilot_z1_B="<<first.zstd<<" full_z1_B="<<again.zstd<<" delta_z1_B="<<patch.zstd
                 <<" pilot_B="<<first.wire<<" full_B="<<again.wire<<" delta_B="<<patch.wire
                 <<" progressive_B="<<first.wire+patch.wire<<" replace_B="<<first.wire+again.wire
                 <<" mask_read_B="<<2*flags.size()<<" delta_source_B="<<32*n.selected*sizeof(RGB)
                 <<" pixel_update_B="<<stride*writes<<" address_read_B="<<10*n.cells
                 <<" resident_B="<<held
                 <<" full_send_parts_B="<<std::max(first.send,again.send)
                 <<" full_receive_parts_B="<<std::max(first.receive,again.receive)
                 <<" delta_send_parts_B="<<patch.send<<" delta_receive_parts_B="<<patch.receive
                 <<" delta_encoder_B="<<patch.enc<<" delta_decoder_B="<<patch.dec
                 <<" delta_hash_input_B="<<patch.wire-digestBytes
                 <<" pilot_id="<<resident.id.hex()<<" delta_id="<<tail(wire).hex()<<'\n';
    }
    return n;
}

// Synthetic, separate from measured images. A plausible address prefix
// followed by a bad suffix must not change even the first pixel.
inline void fixtures(){
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid delivery accepted");
    };
    const Layout grid{17,8,4};
    std::array<RGB,32> a{},b{};
    std::array<Byte,2> mask{1,1};
    b[0]={-0.,0,0};
    b[1]={0,.25,0};
    b[31]={0,128.5,255};
    const auto c=trial<std::uint32_t>(grid,a,b,mask,false);
    const auto r=trial<Byte>(grid,a,b,mask,false);
    require(c.changed==3 && c.cells==2 && r.changed==1 && r.cells==1,"delivery precision");
    const auto tiny=std::nextafter(1.,0.);
    b[13][0]=tiny;
    bool widened=false;
    try{(void)pixel<U>(b[13]);}catch(const Wider&){widened=true;}
    require(widened && trial<Bits>(grid,a,b,mask,false).changed==4,"widened delivery");
    b[13]={};
    mask={0,0};
    require(!trial<Byte>(grid,a,a,mask,false).changed,"empty mask");
    reject([&]{trial<Byte>(grid,a,b,mask,false);});
    mask={1,1};
    require(!trial<std::uint32_t>(grid,a,a,mask,false).changed,"selected unchanged");
    Bill tmp;
    auto donor=full<Byte>(grid,a,Pilot,tmp);
    const auto prior=donor.pixels;
    auto test=[&](Bytes raw,Hash base,Layout shape){
        auto wire=pack(shape,1,Delta,base,raw,tmp);
        reject([&]{apply<Byte>(grid,donor,wire,tmp);});
        require(prior==donor.pixels && !donor.done,"premature patch");
    };
    Bytes raw{0,0,0,1,0,42,0,0};
    auto wrong=donor.id; wrong.bytes[0]^=1;
    test(raw,wrong,grid);
    test(raw,donor.id,{18,8,4});
    auto doubled=raw;
    doubled.insert(doubled.end(),raw.begin(),raw.end());
    test(doubled,donor.id,grid); // repeated absolute ID
    doubled[8]=2;
    test(doubled,donor.id,grid); // outside raster
    doubled[8]=1; doubled.pop_back();
    test(doubled,donor.id,grid); // correct digest but short last XOR
    auto wire=pack(grid,1,Delta,donor.id,raw,tmp);
    auto damaged=wire;
    damaged.back()^=1;
    reject([&]{apply<Byte>(grid,donor,damaged,tmp);});
    damaged.pop_back();
    reject([&]{apply<Byte>(grid,donor,damaged,tmp);});
    apply<Byte>(grid,donor,wire,tmp);
    require(donor.pixels.front()==42,"patch not applied");
    reject([&]{apply<Byte>(grid,donor,wire,tmp);});
    require(donor.pixels.front()==42,"XOR replay");
    std::cout<<"refineDeliveryControls empty=1 unchanged=1 signedZero=1 precision=1"
             <<" outside=1 donor=1 frame=1 duplicate=1 range=1 truncated=1 corrupt=1 replay=1\n";
}
} // namespace detail

inline void controls(){detail::fixtures();}
inline void check(int frame,detail::Frame pilot,detail::Frame mixed,detail::View selected){
    detail::require(frame>=0,"bad delivery frame");
    const detail::Layout g{std::uint32_t(frame),1920,1080};
    // The stock fold widens float codes to double. Verify reversibility,
    // including signed zero, rather than silently reducing precision.
    try{
        detail::trial<detail::U>(g,pilot,mixed,selected,true);
    }catch(const detail::Wider&){
        std::cout<<"refineDeliveryRetry frame="<<frame<<" non_float_code=1 restart_bytes_per_channel=8\n";
        detail::trial<detail::Bits>(g,pilot,mixed,selected,true);
    }
    detail::trial<detail::Byte>(g,pilot,mixed,selected,true);
}
} // namespace pqrefine::delivery
