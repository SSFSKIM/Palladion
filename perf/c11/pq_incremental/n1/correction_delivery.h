#pragma once
// Post-seal Screen delivery. Reuse the exact pilot, envelope, Zstd1
// policy and verification from refine_delivery. Two fixed layouts,
// run independently; never select a winner with a reference image.
#include "refine_delivery.h"

namespace pqcorrect {
namespace impl {
namespace d=pqrefine::delivery::detail;
using d::Bits;
using d::Byte;
using d::Bytes;
using d::Frame;
using d::Layout;
using d::Pixel;
using d::U;
using d::View;
using d::require;
using Map=std::vector<std::uint16_t>;
constexpr U marker=0xc00000,bitMode=0x020000;
constexpr size_t allowance=192u<<20,codecReserve=8u<<20;

template<class T> void admit(Layout g,const auto& a,const auto& b){
    require(g.w && g.h && g.w<=1920 && g.h<=1080 && !(g.w%4) && !(g.h%4) &&
            g.cells()>=2 && g.count()==a.size() && g.count()==b.size(),"correction domain");
    // Peak includes the decoded pilot, one raw body, its compressed
    // allocation, a dense mask and a separate allowance for Zstd state.
    const auto raster=g.count()*sizeof(Pixel<T>),body=raster+5*g.cells();
    require(sizeof(d::Image)+raster+body+84+ZSTD_compressBound(body)+
            2*g.cells()+codecReserve<allowance,"correction budget");
}

// Fold the sign of a modular difference (including the half-range
// residue) without a signed cast. On continuous codes the words are
// IEEE bits, not numerical differences. No rounding in the inverse.
template<class T> T fold(T x){
    return T(T(x<<1)^T(0-(x>>(8*sizeof(T)-1))));
}
template<class T> T unfold(T v){return T((v>>1)^T(0-(v&1)));}
template<class T> Pixel<T> predict(Pixel<T> a,Pixel<T> b){
    const T green=T(b[1]-a[1]);
    return {fold(green),fold(T(b[0]-a[0]-green)),fold(T(b[2]-a[2]-green))};
}
template<class T> void restore(Byte* dst,Pixel<T> code){
    const T green=unfold(code[0]);
    Pixel<T> p;
    std::memcpy(p.data(),dst,sizeof(p));
    p[0]=T(p[0]+green+unfold(code[1]));
    p[1]=T(p[1]+green);
    p[2]=T(p[2]+green+unfold(code[2]));
    std::memcpy(dst,p.data(),sizeof(p));
}

inline Bits transpose(Bits x){
    // Exchange the three pairs of row/column index bits in an 8x8
    // bit matrix. Each permutation is its own inverse.
    auto swap=[&](int n,Bits mask){
        const auto diff=(x^(x>>n))&mask;
        x^=diff^(diff<<n);
    };
    swap(7,0x00aa00aa00aa00aaULL);
    swap(14,0x0000cccc0000ccccULL);
    swap(28,0x00000000f0f0f0f0ULL);
    return x;
}

inline void gap(Bytes& out,U v){
    while(v>=128){out.push_back(Byte(v|128));v>>=7;}
    out.push_back(Byte(v));
}
inline U readGap(View& in){
    U v=0;
    for(U shift=0;shift<=14;shift+=7){
        const U b=d::take(in,1);
        v|=(b&127)<<shift;
        if(b<128){require(!shift || b,"noncanonical gap");return v;}
    }
    throw std::runtime_error("oversized cell gap");
}

struct Stats {
    size_t cells=0,changed=0,channels=0,gaps=0,assemble=0;
};
inline size_t population(const Map& masks){
    size_t n=0;
    for(auto mask:masks)n+=std::popcount(mask);
    return n;
}

// The address map is traversed in cell order, then row-major within
// the cell. Eight changed pixels may come from eight different cells.
inline void groups(Layout g,const Map& masks,auto visit){
    std::array<size_t,8> pos{};
    size_t used=0,start=0;
    for(U id=0;id<masks.size();++id)for(U m=masks[id];m;m&=m-1){
        pos[used++]=g.address(id,std::countr_zero(m));
        if(used==8){visit(start,pos,used);start+=8;used=0;}
    }
    if(used)visit(start,pos,used);
}

// One plane per byte significance per transformed channel. For the
// bit arm, regroup full octets by bit significance too. The last
// partial octet is left byte-wise to avoid padding even tiny updates.
template<class T> using Octet=std::array<Pixel<T>,8>;
template<bool writing,class T,class Buffer>
void planeGroup(Buffer plane,bool bits,size_t n,size_t start,size_t used,Octet<T>& group){
    static_assert(sizeof(Pixel<T>)==3*sizeof(T));
    const bool flip=bits && used==8;
    for(size_t j=0;j<sizeof(Pixel<T>);++j){
        std::array<Byte,8> v{};
        const auto at=[&](size_t k){return j*n+(flip ? k*(n/8)+start/8 : start+k);};
        for(size_t k=0;k<used;++k){
            if constexpr(writing)v[k]=reinterpret_cast<const Byte*>(&group[k])[j];
            else v[k]=plane[at(k)];
        }
        if(flip)v=std::bit_cast<decltype(v)>(transpose(std::bit_cast<Bits>(v)));
        for(size_t k=0;k<used;++k){
            if constexpr(writing)plane[at(k)]=v[k];
            else reinterpret_cast<Byte*>(&group[k])[j]=v[k];
        }
    }
}

// A proved repair footprint may restrict comparisons, never decoding.
template<class T> Bytes encode(Layout g,const auto& a,const auto& b,bool bits,Stats& s,View selected={}){
    require(selected.empty()||selected.size()==g.cells(),"correction selection extent");
    Map masks(g.cells());
    U next=0;
    for(U id=0;id<masks.size();++id){
        if(!selected.empty()&&!selected[id])continue;
        for(U k=0;k<16;++k){
            const auto i=g.address(id,k);
            const auto old=d::pixel<T>(a[i]),now=d::pixel<T>(b[i]);
            if(old==now)continue;
            masks[id]|=std::uint16_t(1u<<k);
            ++s.changed;
            for(int c=0;c<3;++c)s.channels+=old[c]!=now[c];
        }
        if(masks[id]){
            const auto skip=id-next;
            s.gaps+=1+(skip>=128)+(skip>=16384);
            next=id+1;
            ++s.cells;
        }
    }
    s.assemble=masks.capacity()*sizeof(masks[0]);
    if(!s.changed)return {};
    // The high marker cannot be a valid XOR cell address. Count and
    // layout are IN the compressed body; no free side information.
    // Extra gap bytes consume at least 128 skipped cells apiece.
    const size_t head=3+s.gaps+2*s.cells;
    require(head<=5*g.cells(),"address space");
    Bytes raw;
    raw.reserve(head+sizeof(Pixel<T>)*s.changed);
    d::put(raw,marker|(bits?bitMode:0)|U(s.cells),3);
    next=0;
    for(U id=0;id<masks.size();++id)if(masks[id]){
        gap(raw,id-next);
        next=id+1;
    }
    for(auto m:masks)if(m)d::put(raw,m,2);
    require(raw.size()==head,"correction directory");
    raw.resize(head+sizeof(Pixel<T>)*s.changed);
    s.assemble+=raw.capacity()+sizeof(Octet<T>);
    auto values=std::span<Byte>(raw).subspan(head);
    groups(g,masks,[&](size_t start,const auto& pos,size_t used){
        Octet<T> group{};
        for(size_t k=0;k<used;++k){
            const auto i=pos[k];
            group[k]=predict(d::pixel<T>(a[i]),d::pixel<T>(b[i]));
        }
        planeGroup<true,T>(values,bits,s.changed,start,used,group);
    });
    return raw;
}

template<class T> size_t install(Layout g,d::Image& image,const Bytes& wire,d::Bill& m){
    constexpr auto stride=sizeof(Pixel<T>);
    require(!image.done && image.pixels.size()==stride*g.count(),"inactive correction pilot");
    const auto raw=d::unpack(g,sizeof(T),d::Delta,image.id,wire,m);
    if(raw.empty()){image.done=true;return 0;}
    View cursor=raw;
    const U tag=d::take(cursor,3),cells=tag&(bitMode-1);
    const bool bits=tag&bitMode;
    require((tag&0xfc0000u)==marker && cells && cells<=g.cells(),"wrong correction tag");
    Map masks(g.cells());
    U next=0;
    for(U i=0;i<cells;++i){
        const U skip=readGap(cursor);
        require(skip<g.cells()-next,"correction outside raster");
        masks[next+skip]=1;
        next+=skip+1;
    }
    for(auto& mask:masks)if(mask){
        mask=std::uint16_t(d::take(cursor,2));
        require(mask!=0,"empty correction cell");
    }
    const size_t n=population(masks);
    require(cursor.size()==n*stride,"correction plane extent");
    // All structural checks before in-place application. Only the
    // validated packet and the live decoded pilot reach this point.
    groups(g,masks,[&](size_t start,const auto& pos,size_t used){
        Octet<T> group{};
        planeGroup<false,T>(cursor,bits,n,start,used,group);
        for(size_t k=0;k<used;++k)restore(image.pixels.data()+pos[k]*stride,group[k]);
    });
    image.done=true;
    return n;
}

template<class T> size_t trial(Layout g,Frame a,Frame b,bool bits,bool log){
    admit<T>(g,a,b);
    d::Bill first,patch;
    auto live=d::full<T>(g,a,d::Pilot,first);
    Stats s;
    const auto wire=d::pack(g,sizeof(T),d::Delta,live.id,encode<T>(g,a,b,bits,s),patch);
    const auto writes=install<T>(g,live,wire,patch);
    require(writes==s.changed && patch.wire==84+patch.body && first.wire==52+first.body,
            "correction accounting");
    d::verify<T>(live.pixels,b);
    const auto held=sizeof(live)+live.pixels.capacity();
    const auto send=std::max(s.assemble,patch.send);
    const auto receive=patch.receive+(writes ? 2*g.cells()+sizeof(Octet<T>) : 0);
    const auto high=std::max({first.send,first.receive,held+send,held+receive});
    require(high<allowance,"correction capacity");
    if(log){
        const size_t pixelBytes=sizeof(Pixel<T>)*s.changed;
        std::cout<<"correctionDelivery frame="<<g.frame<<" bytes_per_channel="<<sizeof(T)
                 <<" layout="<<(bits?"bits":"bytes")<<" compared="<<g.count()
                 <<" changed4="<<s.cells<<" changed="<<s.changed<<" channels="<<s.channels
                 <<" verified="<<g.count()<<" writes="<<writes<<" label_B=0"
                 <<" address_B="<<patch.raw-pixelBytes<<" gap_B="<<s.gaps<<" values_B="<<pixelBytes
                 <<" delta_raw_B="<<patch.raw<<" delta_z1_B="<<patch.zstd
                 <<" pilot_B="<<first.wire<<" delta_B="<<patch.wire
                 <<" progressive_B="<<first.wire+patch.wire
                 <<" pilot_source_B="<<a.size_bytes()<<" compare_B="<<2*a.size_bytes()
                 <<" reread_B="<<2*s.changed*sizeof(d::RGB)
                 <<" delta_source_B="<<2*(g.count()+s.changed)*sizeof(d::RGB)
                 <<" audit_source_B="<<a.size_bytes()+b.size_bytes()
                 <<" map_B="<<2*g.cells()<<" extra_map_scans="<<(writes?6:0)
                 <<" transposes_each_way="<<(bits?(s.changed/8)*sizeof(Pixel<T>):0)
                 <<" pixel_read_B="<<pixelBytes<<" pixel_update_B="<<pixelBytes
                 <<" resident_B="<<held<<" assemble_parts_B="<<s.assemble
                 <<" delta_send_parts_B="<<send<<" delta_receive_parts_B="<<receive
                 <<" delta_encoder_B="<<patch.enc<<" delta_decoder_B="<<patch.dec
                 <<" named_high_B="<<high<<" pilot_hash_input_B="<<first.wire-d::digestBytes
                 <<" delta_hash_input_B="<<patch.wire-d::digestBytes
                 <<" pilot_id="<<live.id.hex()<<" delta_id="<<d::tail(wire).hex()<<'\n';
    }
    return writes;
}

// Post-seal fixtures. Exercise the high bit, wraparound, a partial
// transpose group and a region that changes only below RGB8.
inline void fixtures(){
    for(U i=0;i<256;++i)require(unfold(fold(Byte(i)))==i,"byte correction");
    for(U i=0;i<64;++i){
        const auto bit=Bits(1)<<i;
        require(transpose(bit)==(Bits(1)<<((i%8)*8+i/8)),"bit transpose");
        require(unfold(fold(bit))==bit,"wide correction");
    }
    Bytes stream;
    for(U v:{0u,127u,128u,16383u,16384u,129599u})gap(stream,v);
    View cursor=stream;
    for(U v:{0u,127u,128u,16383u,16384u,129599u})require(readGap(cursor)==v,"cell gaps");
    require(cursor.empty(),"gap suffix");

    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid correction accepted");
    };
    const Layout g{73,16,8};
    std::array<d::RGB,128> a{},b{};
    for(U i=0;i<25;++i){
        a[i]={255.,double(i),0.};
        b[i]={0.,double(255-i),i==8?128.:255.};
    }
    b[65]={-0.,0.,0.};
    b[127]={.25,0.,0.};
    for(bool bits:{false,true}){
        require(trial<Byte>(g,a,b,bits,false)==25 && trial<U>(g,a,b,bits,false)==27,
                "delivery precision");
        require(!trial<Byte>(g,a,a,bits,false),"no change");
        b[95][2]=std::nextafter(1.,0.);
        require(trial<Bits>(g,a,b,bits,false)==28,"double correction");
        b[95]={};
    }

    d::Bill bill;
    auto donor=d::full<Byte>(g,a,d::Pilot,bill);
    const auto prior=donor.pixels;
    auto bad=[&](Bytes raw,d::Hash id){
        auto packet=d::pack(g,1,d::Delta,id,raw,bill);
        reject([&]{install<Byte>(g,donor,packet,bill);});
        require(!donor.done && donor.pixels==prior,"failed patch changed pilot");
    };
    Stats s;
    auto raw=encode<Byte>(g,a,b,true,s);
    auto wrong=donor.id; wrong.bytes[0]^=1;
    bad(raw,wrong);
    bad({0,0,0,1,0,42,0,0},donor.id); // legacy XOR cell
    auto corrupt=raw; corrupt.at(3)=8; // first gap outside raster
    bad(corrupt,donor.id);
    corrupt=raw; corrupt.pop_back(); // valid checksum, incomplete final value
    bad(corrupt,donor.id);
    auto packet=d::pack(g,1,d::Delta,donor.id,raw,bill);
    packet.back()^=1;
    reject([&]{install<Byte>(g,donor,packet,bill);});
    packet.back()^=1;
    install<Byte>(g,donor,packet,bill);
    d::verify<Byte>(donor.pixels,b);
    reject([&]{install<Byte>(g,donor,packet,bill);});
    d::verify<Byte>(donor.pixels,b);
    std::cout<<"correctionControls wrap=1 transpose=1 gaps=1 tail=1 precision=1 signed_zero=1"
             <<" donor=1 legacy=1 bounds=1 truncated=1 checksum=1 replay=1 empty=1\n";
}
} // namespace impl

inline void controls(){impl::fixtures();}
inline void check(int frame,impl::Frame pilot,impl::Frame final){
    impl::require(frame>=0,"negative delivery frame");
    const impl::Layout g{std::uint32_t(frame),1920,1080};
    for(bool bits:{false,true}){
        try{
            impl::trial<impl::U>(g,pilot,final,bits,true);
        }catch(const pqrefine::delivery::detail::Wider&){
            std::cout<<"correctionRetry frame="<<frame<<" non_float_code=1 restart_bytes_per_channel=8\n";
            impl::trial<impl::Bits>(g,pilot,final,bits,true);
        }
        impl::trial<impl::Byte>(g,pilot,final,bits,true);
    }
}
} // namespace pqcorrect
