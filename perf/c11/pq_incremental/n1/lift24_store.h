#pragma once
// Private Linux CPU experiment. One frame per store, 1920x1080, schedule,
// view and preset checked by the driver. The generation key names its
// package. Slots are independently decodable, not a chain of revisions.
#include "palladion/ir/hash.h"
#include <zstd.h>
#include <malloc.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace pqlift24::store_detail {
using U=std::uint32_t;
using Byte=std::uint8_t;
using RGB=std::array<double,3>;
using Colours=std::span<const RGB>;
using Words=std::span<const U>;
using palladion::ir::Hash;
constexpr U lanes=64*4;
constexpr size_t budget=96u<<20,codecRoom=8u<<20;
using Raw=std::array<Byte,7*lanes*4>;
static_assert(sizeof(Raw)==7168 && sizeof(RGB)==24 && sizeof(float)==4);
inline void insist(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
inline bool same(const RGB& a,const RGB& b){return !std::memcmp(a.data(),b.data(),sizeof(a));}

inline U word(double v){
    insist(v>=0 && v<=255,"lift output range");
    const float x=float(v);
    insist(std::bit_cast<uint64_t>(v)==std::bit_cast<uint64_t>(double(x)),
           "lift output not a lossless float code");
    return std::bit_cast<U>(x);
}
inline double code(U v){return double(std::bit_cast<float>(v));}
inline void put(Raw& dst,U i,U v){
    for(U j=0;j<4;++j)dst[i+lanes*j]=Byte(v>>(8*j));
}
inline U get(const Raw& src,U i){
    U v=0;
    for(U j=0;j<4;++j)v|=U(src[i+lanes*j])<<(8*j);
    return v;
}

// Byte planes of the seven words. Predict the two other pilot words
// from green and store the exact change of each transformed channel.
// All subtractions are modular on the float bit patterns.
inline void pack(Raw& dst,U lane,const RGB& x,const RGB& y,U id){
    const U g=word(x[1]),h=word(y[1]);
    const U r=word(x[0])-g,b=word(x[2])-g;
    put(dst,lane,g);
    put(dst,lane+4*lanes,r);
    put(dst,lane+8*lanes,b);
    put(dst,lane+12*lanes,h-g);
    put(dst,lane+16*lanes,word(y[0])-h-r);
    put(dst,lane+20*lanes,word(y[2])-h-b);
    put(dst,lane+24*lanes,id);
}
struct Sample { RGB pilot,final; U owner; };
inline Sample unpack(const Raw& src,U i){
    const U g=get(src,i),r=get(src,i+4*lanes),b=get(src,i+8*lanes);
    const U h=g+get(src,i+12*lanes);
    return {{code(r+g),code(g),code(b+g)},
            {code(h+r+get(src,i+16*lanes)),code(h),code(h+b+get(src,i+20*lanes))},
            get(src,i+24*lanes)};
}

struct Free {void operator()(Byte* p)const noexcept{std::free(p);}};
struct Slot {
    std::unique_ptr<Byte,Free> data;
    Hash digest;
    U id=0,used=0,heap=0;
};
static_assert(std::is_nothrow_swappable_v<Slot>);
inline Slot own(U id,const Raw& raw,const Byte* data,size_t n){
    Slot s;
    insist(n && n<=raw.size(),"bad tile length");
    s.data.reset(static_cast<Byte*>(std::malloc(n)));
    if(!s.data)throw std::bad_alloc();
    // Charge the usable allocation including size-class slack. Keep
    // exactly the requested payload as the only readable extent.
    const auto heap=malloc_usable_size(s.data.get());
    insist(heap>=n && heap<=budget,"tile allocation extent");
    std::memcpy(s.data.get(),data,n);
    s.id=id; s.used=U(n); s.heap=U(heap);
    s.digest=palladion::ir::blake3(raw);
    return s;
}
inline Slot literal(U id,const Raw& raw){return own(id,raw,raw.data(),raw.size());}
struct Encoder {
    std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
    std::array<Byte,ZSTD_COMPRESSBOUND(sizeof(Raw))> tmp;
    size_t peak=0,coded=0,literals=0;
    Slot write(U id,const Raw& raw){
        insist(bool(ctx),"tile encoder");
        const size_t n=ZSTD_compressCCtx(ctx.get(),tmp.data(),tmp.size(),raw.data(),raw.size(),1);
        insist(!ZSTD_isError(n),"tile encode");
        peak=std::max(peak,ZSTD_sizeof_CCtx(ctx.get()));
        coded+=n;
        if(n<raw.size())return own(id,raw,tmp.data(),n);
        ++literals;
        return literal(id,raw);
    }
};
struct Decoder {
    std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> ctx{ZSTD_createDCtx(),ZSTD_freeDCtx};
    size_t peak=0;
    void read(const Slot& s,U id,Raw& out){
        insist(ctx && s.data && s.id==id && s.used && s.used<=s.heap &&
               s.used<=out.size(),"missing or misplaced tile");
        const auto* p=s.data.get();
        if(s.used==out.size())std::memcpy(out.data(),p,out.size());
        else{
            insist(ZSTD_findFrameCompressedSize(p,s.used)==s.used &&
                   ZSTD_getFrameContentSize(p,s.used)==out.size() &&
                   ZSTD_decompressDCtx(ctx.get(),out.data(),out.size(),p,s.used)==out.size(),
                   "tile decode");
        }
        peak=std::max(peak,ZSTD_sizeof_DCtx(ctx.get()));
        insist(s.digest==palladion::ir::blake3(out),"tile digest");
    }
};

struct Work {
    size_t prior=0,staged=0,tiles=0,source=0,addresses=0,stageDirectory=0;
    size_t payload=0,heap=0,freed=0,freedHeap=0,coded=0,literals=0,enc=0,dec=0;
    size_t peak=0;
};
template<U X,U Y> class Bank {
    static constexpr U N=X*Y,pixels=N*lanes;
    static_assert(X && Y && N<=8100);
    // One directory entry for each ABSOLUTE wide tile. No pointer to
    // the caller, old package, old table, old decoded planes or patch.
    std::vector<Slot> current;
    Hash key{};
    size_t heap=0,payload=0;
    mutable size_t peak=0;
    Work last{};
    static U absolute(U id,U lane){
        return (id/X*4+lane/64)*(64*X)+id%X*64+lane%64;
    }
    static size_t directory(const std::vector<Slot>& v){return v.capacity()*sizeof(Slot);}
    static constexpr size_t scratch=sizeof(Raw)+sizeof(Encoder)+sizeof(Decoder)+
                                    sizeof(Work)+sizeof(Sample)+sizeof(Slot);

    static void checkIds(Words ids){
        U first=0;
        for(U id:ids){
            insist(id>=first && id<N,"lift store tile order");
            first=id+1;
        }
    }
    void install(bool cold,Hash next,Words ids,Colours pilot,Colours final,Words owners){
        const size_t count=cold?N:ids.size();
        insist(!next.is_zero() && next!=key && (cold || count<=2048),"lift store generation");
        insist(pilot.size()==lanes*count && final.size()==pilot.size() && owners.size()==pilot.size(),
               "lift store input extent");
        checkIds(ids);
        Work w;
        w.tiles=count; w.prior=bytes();
        w.source=pilot.size_bytes()+final.size_bytes()+owners.size_bytes();
        w.addresses=ids.size_bytes();
        // Check before constructing codec contexts or staging slots.
        // Worst case: every tile is literal. The small allowance per
        // malloc is provisional; account actual usable bytes as we go.
        insist(w.prior+count*(sizeof(Slot)+sizeof(Raw)+128)+scratch+codecRoom<=budget,
               "lift store admission");
        std::vector<Slot> staged(count);
        w.stageDirectory=directory(staged);
        Encoder enc;
        Decoder dec;
        insist(enc.ctx && dec.ctx,"lift store codecs");
        Raw raw;
        for(U k=0;k<count;++k){
            const U id=cold?k:ids[k];
            for(U j=0;j<lanes;++j){
                const U i=cold?absolute(id,j):k*lanes+j;
                pack(raw,j,pilot[i],final[i],owners[i]);
            }
            staged[k]=enc.write(id,raw);
            w.payload+=staged[k].used;
            w.heap+=staged[k].heap;
            insist(w.prior+w.stageDirectory+w.heap+scratch+codecRoom<=budget,
                   "lift store staged allocation");
        }

        // Decode from owned bytes, not encoder scratch. Compare both
        // widened colours bit-for-bit and each opening word, including
        // zero. Nothing in the current generation changes on failure.
        for(U k=0;k<count;++k){
            const U id=cold?k:ids[k];
            dec.read(staged[k],id,raw);
            for(U r=0;r<4;++r)for(U x=0;x<64;++x){
                const auto got=unpack(raw,64*r+x);
                const U i=cold ? id/X*(X*256)+id%X*64+r*(X*64)+x : (4*k+r)*64+x;
                insist(same(got.pilot,pilot[i]) && same(got.final,final[i]) &&
                       got.owner==owners[i],"unverified compact lift tile");
            }
            if(!cold){
                const Slot& retire=current[id];
                insist(retire.data && retire.id==id,"missing previous tile");
                w.freed+=retire.used; w.freedHeap+=retire.heap;
            }
        }
        w.enc=std::max(enc.peak,ZSTD_sizeof_CCtx(enc.ctx.get()));
        w.dec=std::max(dec.peak,ZSTD_sizeof_DCtx(dec.ctx.get()));
        w.coded=enc.coded; w.literals=enc.literals;
        w.staged=w.stageDirectory+w.heap;
        w.peak=w.prior+w.staged+scratch+w.enc+w.dec;
        insist(w.peak<=budget && w.freed<=payload && w.freedHeap<=heap,"lift store commit budget");

        // No throwing operations below. All swaps precede retirement;
        // destruction of staged releases just the superseded slots.
        if(cold)current.swap(staged);
        else for(auto& s:staged){
            const U id=s.id;
            std::swap(current[id],s);
        }
        payload=payload-w.freed+w.payload;
        heap=heap-w.freedHeap+w.heap;
        key=next;
        last=w;
        peak=std::max(peak,w.peak);
    }
public:
    Bank()=default;
    Bank(const Bank&)=delete;
    Bank& operator=(const Bank&)=delete;
    Bank(Bank&&)=default;
    Bank& operator=(Bank&&)=default;
    size_t bytes()const{return sizeof(*this)+directory(current)+heap;}
    size_t peakBytes()const{return peak;}
    void seed(Hash generation,Colours pilot,Colours final,Words owners){
        insist(current.empty() && key.is_zero(),"already seeded");
        install(true,generation,{},pilot,final,owners);
    }
    void replace(Hash expected,Hash next,Words ids,Colours pilot,Colours final,Words owners){
        insist(current.size()==N && expected==key,"stale lift predecessor");
        install(false,next,ids,pilot,final,owners);
    }
    // Caller keeps ids and the generation stable until return. Validate
    // the complete selection before emitting even the first donor. Each
    // requested slot costs a full seven-word decode and digest, including
    // the 24mid residual planes, though only pilot and owner are emitted.
    void selected(Hash expected,Words ids,auto&& emit)const{
        insist(current.size()==N && expected==key,"wrong donor generation");
        checkIds(ids);
        size_t read=0,literals=0,work=0;
        U index=0;
        if(!ids.empty()){
            constexpr size_t temp=sizeof(Decoder)+sizeof(Raw)+sizeof(Sample);
            insist(bytes()+temp+codecRoom<=budget,"lift store selection budget");
            Decoder decoder;
            Raw raw;
            for(U id:ids){
                const Slot& slot=current[id];
                decoder.read(slot,id,raw);
                read+=slot.used;
                literals+=slot.used==raw.size();
                for(U lane=0;lane<lanes;++lane){
                    const auto got=unpack(raw,lane);
                    emit(index++,got.pilot,got.owner);
                }
            }
            work=temp+decoder.peak;
            insist(bytes()+work<=budget,"lift store selection capacity");
            peak=std::max(peak,bytes()+work);
        }
        if constexpr(N==8100)
            std::cout<<"liftStoreSelected key="<<key.hex()<<" tiles="<<ids.size()
                     <<" sites="<<index<<" address_reads_B="<<2*ids.size_bytes()
                     <<" directory_B="<<ids.size()*sizeof(Slot)<<" read_B="<<read
                     <<" literals="<<literals<<" decoded_B="<<ids.size()*sizeof(Raw)
                     <<" hash_B="<<ids.size()*sizeof(Raw)<<" emitted_B="<<index*(sizeof(RGB)+sizeof(U))
                     <<" scratch_B="<<work<<" phase_peak_B="<<bytes()+work<<'\n';
    }
    void visit(Hash expected,auto&& emit)const{
        insist(current.size()==N && expected==key,"wrong lift generation");
        constexpr size_t temp=sizeof(Decoder)+sizeof(Raw)+sizeof(Sample);
        insist(bytes()+temp+codecRoom<=budget,"lift store visit budget");
        Decoder decoder;
        Raw raw;
        for(U id=0;id<N;++id){
            decoder.read(current[id],id,raw);
            for(U j=0;j<lanes;++j){
                const auto got=unpack(raw,j);
                emit(absolute(id,j),got.pilot,got.final,got.owner);
            }
        }
        const size_t work=temp+decoder.peak;
        insist(bytes()+work<=budget,"lift store read capacity");
        peak=std::max(peak,bytes()+work);
        if constexpr(N==8100)
            std::cout<<"liftStoreVisit key="<<key.hex()<<" tiles="<<N<<" sites="<<pixels
                     <<" read_B="<<payload<<" decoded_B="<<N*sizeof(Raw)
                     <<" hash_B="<<N*sizeof(Raw)<<" emitted_B="<<pixels*(2*sizeof(RGB)+sizeof(U))
                     <<" scratch_B="<<work<<'\n';
    }
    void report(const char* arm)const{
        const auto& w=last;
        std::cout<<"liftStore arm="<<arm<<" key="<<key.hex()<<" tiles="<<current.size()
                 <<" replaced="<<w.tiles<<" untouched="<<N-w.tiles<<" prior_B="<<w.prior
                 <<" source_B="<<w.source<<" verify_source_B="<<w.source
                 <<" address_reads_B="<<3*w.addresses<<" raw_B="<<w.tiles*sizeof(Raw)
                 <<" verified="<<w.tiles*lanes<<" validate_read_B="<<w.payload
                 <<" hash_B="<<2*w.tiles*sizeof(Raw)<<" zstd1_B="<<w.coded
                 <<" literals="<<w.literals<<" new_payload_B="<<w.payload<<" new_heap_B="<<w.heap
                 <<" retired_B="<<w.freed<<" retired_heap_B="<<w.freedHeap
                 <<" stage_directory_B="<<w.stageDirectory<<" staged_B="<<w.staged
                 <<" fixed_scratch_B="<<scratch<<" encoder_B="<<w.enc<<" decoder_B="<<w.dec
                 <<" object_B="<<sizeof(*this)<<" directory_B="<<directory(current)
                 <<" payload_B="<<payload<<" heap_B="<<heap<<" retained_B="<<bytes()
                 <<" phase_peak_B="<<w.peak<<" lifetime_peak_B="<<peak
                 <<" under16MiB="<<(bytes()<(16u<<20))<<'\n';
    }
};

// Same transaction code on a six-tile raster. A failed late input
// must leave both the old key and every old value intact.
inline void checks(){
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid resident tile accepted");
    };
    Hash a{},b{},c{},d{};
    a.bytes[0]=1; b.bytes[0]=2; c.bytes[0]=3; d.bytes[0]=4;
    constexpr size_t n=6*lanes;
    std::vector<RGB> low(n),high(n);
    std::vector<U> owners(n);
    for(U i=0;i<n;++i){
        low[i]={double(i%251),-0.,.5};
        high[i]={.25,double(i%253),0.};
        owners[i]=i+10;
    }
    Bank<3,2> store;
    auto inspect=[&](Hash key){
        std::array<bool,n> seen{};
        store.visit(key,[&](U i,const RGB& x,const RGB& y,U id){
            insist(i<n && !seen[i] && same(x,low[i]) && same(y,high[i]) && owners[i]==id,
                   "wrong compact lift sample");
            seen[i]=true;
        });
        insist(std::all_of(seen.begin(),seen.end(),[](bool ok){return ok;}),"short store visit");
    };
    auto unexpected=[](U,const RGB&,U){throw std::logic_error("early donor emission");};
    reject([&]{store.selected({}, {},unexpected);});
    store.seed(a,low,high,owners);
    inspect(a);
    reject([&]{store.seed(a,low,high,owners);});
    const std::array<U,2> ab{1,3},bc{3,5};
    std::vector<RGB> p(2*lanes,RGB{255,0,.875}),q(2*lanes,RGB{0,1.5,255});
    std::vector<U> labels(2*lanes,UINT32_MAX);
    auto update=[&](Hash from,Hash to,const std::array<U,2>& ids){
        store.replace(from,to,ids,p,q,labels);
    };
    reject([&]{update(c,b,ab);});
    reject([&]{update(a,a,ab);});
    reject([&]{update(a,b,{3,1});});
    reject([&]{update(a,b,{3,3});});
    reject([&]{update(a,b,{3,6});});
    reject([&]{store.replace(a,b,ab,p,q,{});});
    // Tile 1 is already prepared when the last value of tile 3 fails.
    q.back()[2]=std::nextafter(1.,0.);
    reject([&]{update(a,b,ab);});
    inspect(a);
    q.back()[2]=255;
    auto reference=[&](auto ids){
        for(size_t k=0;k<ids.size();++k)for(U j=0;j<lanes;++j){
            const U x=(ids[k]%3)*64+j%64,y=(ids[k]/3)*4+j/64;
            const U i=y*192+x;
            low[i]=p[k*lanes+j]; high[i]=q[k*lanes+j]; owners[i]=labels[k*lanes+j];
        }
    };
    update(a,b,ab); reference(ab);
    reject([&]{store.visit(a,[](U,const RGB&,const RGB&,U){throw std::logic_error("stale emission");});});
    reject([&]{update(a,c,bc);});
    inspect(b);
    std::fill(labels.begin(),labels.end(),0);
    p.front()={-0.,0.,0.}; q.back()={.25,0.,0.};
    update(b,c,bc); reference(bc);
    // Invalidating the ephemeral source must not change any current tile.
    p.clear(); q.clear(); labels.clear();
    inspect(c);
    // No callback even for a valid prefix of an invalid selection.
    reject([&]{store.selected(b,bc,unexpected);});
    auto invalid=[&](std::array<U,2> ids){
        reject([&]{store.selected(c,ids,unexpected);});
    };
    invalid({3,1}); invalid({1,1}); invalid({1,6});
    store.selected(c,{},unexpected);
    // B-only, unchanged A, overlapping B/C and C-only. Compact ordinals
    // must be contiguous despite a gap and a jump to the next tile row.
    const std::array<U,4> donors{1,2,3,5};
    U seen=0;
    store.selected(c,donors,[&](U i,const RGB& pilot,U owner){
        insist(i==seen && i<donors.size()*lanes,"wrong compact donor index");
        const U tile=donors[i/lanes],lane=i%lanes;
        const U pos=(4*(tile/3)+lane/64)*192+64*(tile%3)+lane%64;
        insist(same(pilot,low[pos]) && owner==owners[pos],"wrong compact donor value");
        ++seen;
    });
    insist(seen==donors.size()*lanes,"short compact donor selection");
    store.replace(c,d,{},{},{},{});
    inspect(d);
    reject([&]{update(b,c,bc);});

    // Also force literal storage independent of compressibility. A good
    // body at the wrong grid address must not pass integrity checks.
    Raw raw{};
    raw[0]=7;
    auto slot=literal(4,raw);
    Decoder decoder;
    Raw back{};
    decoder.read(slot,4,back);
    insist(back==raw,"literal mismatch");
    reject([&]{decoder.read(slot,3,back);});
    slot.data.get()[0]^=1;
    reject([&]{decoder.read(slot,4,back);});
    std::cout<<"liftStoreControls key=1 order=1 bounds=1 exact_float=1 rollback=1"
             <<" overlap=1 inherit=1 empty=1 zero=1 max=1 signed_zero=1 literal=1 corrupt=1"
             <<" selected="<<seen<<" selected_preflight=1\n";
}
} // namespace pqlift24::store_detail

namespace pqlift24 {
using Store=store_detail::Bank<30,270>;
inline void storeControls(){store_detail::checks();}
} // namespace pqlift24
