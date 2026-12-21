#pragma once
// Private PQ_ARCHIVE viewer experiment after return-order.h and
// return-view.h. Inputs are the two sealed delivery logs, not images.
// Caller guards the two ends; the same operation serves both directions.
#include <zstd.h>

namespace room::scatter {
class SeekLog {
    using D=Picture::Display;
    using B=std::uint8_t;
    using H=std::uint16_t;
    using Word=std::uint64_t;
    static constexpr size_t limit=32400,span=4096,blocks=(limit+span-1)/span;
    using Map=std::array<Word,span/64>;
    using Delta=std::array<B,11>; // base, edit, little-endian ID, namespace
    static_assert(sizeof(Map)+span*12<=UINT16_MAX);
    struct Block {
        std::unique_ptr<B[]> bytes;
        H stored=0,raw=0,positions=0;
    };
    std::array<Block,blocks> tape{};
    bool ready=false;
    size_t entries=0,unique=0,restored=0,changed=0,tagOnly=0,screen=0;
    size_t erasedBytes=0,shared=0,nonzero=0,packed=0,raw=0,compressed=0,used=0;
    size_t sequential=0,viewInput=0,orderInput=0,scratch=0,readWork=0;
    size_t gatherPeak=0,packPeak=0,applyPeak=0,applications=0;
    friend void seekLogControls();

    // Temporary one-based addresses into a bounded union of XORs.
    // Applying a ViewLog to zero extracts the toggle independently of
    // either actual endpoint. Missing addresses contribute the identity.
    struct Builder {
        std::vector<H> index=std::vector<H>(limit);
        std::vector<Delta> rows;
        std::array<Map,blocks> active{};
        size_t bytes()const{
            return sizeof(*this)+index.capacity()*sizeof(H)+rows.capacity()*sizeof(Delta);
        }
    };
    void gather(Builder& build,OrderLog& order,ViewLog& view){
        const auto held=view.bytes();
        sequential+=held+order.bytes();
        viewInput+=held-sizeof(view);
        orderInput+=order.bytes()-sizeof(order);
        order.reset();view.reset();
        for(size_t i=0;i<order.size();++i){
            const auto at=order.next();
            check(at<limit,"seek address");
            const auto d=view.flip(D{});
            auto& rank=build.index[at];
            if(!rank){
                build.rows.emplace_back(Delta{});
                rank=H(build.rows.size());
            }
            auto& row=build.rows[rank-1];
            auto& word=build.active[at/span][at%span/64];
            const Word bit=Word(1)<<(at%64);
            const bool previous=word&bit;
            auto add=[&](size_t k,B v){
                erasedBytes+=v && row[k]==v;
                row[k]^=v;
            };
            for(size_t j=0;j<3;++j){add(j,d.base[j]);add(3+j,d.edit[j]);}
            for(size_t j=0;j<4;++j)add(6+j,B(d.selected.id>>(8*j)));
            add(10,B(d.selected.screen));
            if(row==Delta{}){
                restored+=previous;
                word&=~bit;
            }else word|=bit;
        }
        // Each ViewLog holds its decode buffer until finish. Its own
        // returnView traffic counters include this extra pass.
        readWork=std::max(readWork,view.bytes()-held);
        order.finish();view.finish();
    }
    static void visit(const Map& map,auto fn){
        for(size_t k=0;k<map.size();++k)
            for(Word x=map[k];x;x&=x-1)fn(64*k+std::countr_zero(x));
    }
    void pack(const Builder& build,size_t page){
        const auto& map=build.active[page];
        auto& b=tape[page];
        for(auto x:map)b.positions+=H(std::popcount(x));
        if(!b.positions)return;
        ++used;
        changed+=b.positions;
        // Bitmap, then one 16-bit mask per survivor, then only nonzero
        // bytes. Namespace is its own mask bit. Bits 11..13 share a
        // base change with the corresponding edit channel if identical.
        std::vector<B> body;
        body.reserve(sizeof(map)+12*b.positions);
        body.resize(sizeof(map)+2*b.positions);
        std::memcpy(body.data(),map.data(),sizeof(map));
        size_t header=sizeof(map);
        visit(map,[&](size_t i){
            const auto& row=build.rows[build.index[page*span+i]-1];
            H mask=H(row[10]<<10);
            screen+=row[10];
            for(unsigned j=0;j<10;++j)if(row[j]){
                ++nonzero;
                if(j>=3 && j<6 && row[j]==row[j-3]){
                    mask|=H(1u<<(j+8));++shared;
                }else{
                    mask|=H(1u<<j);
                    body.push_back(row[j]);
                }
            }
            tagOnly+=!(mask&63u);
            std::memcpy(body.data()+header,&mask,2);
            header+=2;
        });
        const size_t bound=ZSTD_compressBound(body.size());
        auto tmp=std::make_unique_for_overwrite<B[]>(bound);
        std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
        check(bool(ctx),"seek encoder");
        const auto z=ZSTD_compressCCtx(ctx.get(),tmp.get(),bound,body.data(),body.size(),1);
        check(!ZSTD_isError(z),"seek pack");
        packPeak=std::max(packPeak,sizeof(body)+body.capacity()+bound+sizeof(tmp)+sizeof(ctx)+
                          ZSTD_sizeof_CCtx(ctx.get()));
        ctx.reset();
        b.raw=H(body.size());b.stored=H(std::min(z,body.size()));
        b.bytes=std::make_unique_for_overwrite<B[]>(b.stored);
        std::memcpy(b.bytes.get(),z<b.raw?tmp.get():body.data(),b.stored);
        compressed+=z<b.raw;packed+=b.stored;raw+=b.raw;
    }

public:
    void build(OrderLog& ab,ViewLog& v1,OrderLog& bc,ViewLog& v2){
        check(!ready,"duplicate seek build");
        entries=ab.size()+bc.size();
        Builder temp;
        temp.rows.reserve(std::min(limit,entries));
        gather(temp,ab,v1);
        gather(temp,bc,v2);
        unique=temp.rows.size();
        scratch=temp.bytes();
        gatherPeak=scratch+readWork;
        for(size_t p=0;p<blocks;++p)pack(temp,p);
        check(raw==used*sizeof(Map)+2*changed+nonzero-shared && changed+restored<=unique,
              "seek body accounting");
        ready=true;
    }

    void apply(std::vector<D>& pixels){
        check(ready && pixels.size()==limit,"seek state or viewer extent");
        std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> ctx{nullptr,ZSTD_freeDCtx};
        std::unique_ptr<B[]> work;
        size_t room=0,updates=0;
        for(const auto& b:tape)if(b.stored<b.raw)room=std::max(room,size_t(b.raw));
        if(room){
            work=std::make_unique_for_overwrite<B[]>(room);
            ctx.reset(ZSTD_createDCtx());
            check(bool(ctx),"seek decoder");
        }
        for(size_t p=0;p<blocks;++p){
            const auto& b=tape[p];
            if(!b.positions)continue;
            const B* data=b.bytes.get();
            if(b.stored<b.raw){
                check(ZSTD_decompressDCtx(ctx.get(),work.get(),b.raw,data,b.stored)==b.raw,
                      "seek decode");
                data=work.get();
            }
            Map map;
            std::memcpy(map.data(),data,sizeof(map));
            size_t head=sizeof(map),start=head+2*b.positions,at=start;
            visit(map,[&](size_t i){
                H mask;
                std::memcpy(&mask,data+head,2);head+=2;
                auto& dst=pixels[p*span+i];
                for(unsigned j=0;j<3;++j)if(mask&(1u<<j)){
                    const auto change=data[at++];
                    dst.base[j]^=change;
                    if(mask&(1u<<(j+11)))dst.edit[j]^=change;
                }
                for(unsigned j=0;j<3;++j)if(mask&(8u<<j))dst.edit[j]^=data[at++];
                for(unsigned j=0;j<4;++j)if(mask&(64u<<j))
                    dst.selected.id^=std::uint32_t(data[at++])<<(8*j);
                if(mask&1024u)dst.selected.screen=!dst.selected.screen;
                ++updates;
            });
            check(head==start && at==b.raw,"seek block extent");
        }
        check(updates==changed,"seek count");
        applyPeak=sizeof(ctx)+sizeof(work)+room+(used?sizeof(Map):0)+
                  (ctx?ZSTD_sizeof_DCtx(ctx.get()):0);
        ++applications;
    }
    size_t bytes()const{return sizeof(*this)+packed;}
    void print(const char* label)const{
        check(ready,"unbuilt seek");
        // Requested capacities, not RSS. The sequential order *payload*
        // excludes reference re-reads: add those from each returnOrder
        // readPerReplay_B. Direct reads include maps, masks and values.
        std::cout<<"returnSeek stage="<<label<<" inputEntries="<<entries
                 <<" union="<<unique<<" overlap="<<entries-unique
                 <<" restored="<<restored<<" unchanged="<<unique-restored-changed
                 <<" changed="<<changed<<" tagOnly="<<tagOnly<<" namespaceFlips="<<screen
                 <<" cancelledBytes="<<erasedBytes<<" nonzeroBytes="<<nonzero+screen
                 <<" sharedBytes="<<shared<<" blocks="<<used<<" zstd1="<<compressed
                 <<" literal="<<used-compressed<<" raw_B="<<raw<<" payload_B="<<packed
                 <<" object_B="<<sizeof(*this)<<" direct_B="<<bytes()
                 <<" sequential_B="<<sequential<<" both_B="<<bytes()+sequential
                 <<" inputViewRead_B="<<viewInput<<" inputOrderPayload_B="<<orderInput
                 <<" inputPassesEach=1 indexSlots="<<limit<<" builder_B="<<scratch
                 <<" xorInputs_B="<<entries*sizeof(Delta)<<" mergedReads_B="<<changed*sizeof(Delta)
                 <<" inputReadScratch_B="<<readWork<<" packScratch_B="<<packPeak
                 <<" buildScratchPeak_B="<<std::max(gatherPeak,scratch+packPeak)
                 <<" applies="<<applications<<" readPerApply_B="<<packed
                 <<" expandedPerApply_B="<<raw<<" updatesPerApply="<<changed
                 <<" bytesToggledPerApply="<<nonzero+screen
                 <<" applyScratch_B="<<applyPeak<<'\n';
    }
};

inline void seekLogControls(){
    using D=Picture::Display;
    using H=std::uint16_t;
    auto refuse=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid viewer seek accepted");
    };
    const D a{{1,2,3},{7,8,9},{17,false}};
    const D b{{3,20,7},{42,22,7},{UINT32_MAX,true}};
    const D c{{255,0,3},{249,63,9},{0,false}};
    D tag=a;tag.selected.screen=true;
    D wide=a;wide.selected.id=UINT32_MAX;
    D edit=a;edit.edit[2]=128;
    D paint=a;paint.base[0]=88;
    std::vector<D> pixels(32400,a);
    SeekLog direct;
    refuse([&]{direct.apply(pixels);});
    {
        OrderLog ab,bc;
        ViewLog x,y;
        auto change=[&](OrderLog& o,ViewLog& v,H i,D now){
            o.append(i);
            v.append(pixels[i],now);
            pixels[i]=now;
        };
        // Separate increasing jobs, not a common write order.
        change(ab,x,4096,b);change(ab,x,8192,c);change(ab,x,0,b);
        change(ab,x,2,a);change(ab,x,32399,b);change(ab,x,1,tag);
        change(bc,y,0,a);change(bc,y,4096,c);change(bc,y,8192,a);change(bc,y,4,edit);
        change(bc,y,1,tag);change(bc,y,3,paint);change(bc,y,5,wide);change(bc,y,32399,c);
        ab.seal();bc.seal();x.seal();y.seal();
        direct.build(ab,x,bc,y);
        check(direct.changed==6 && direct.restored==2 && direct.tagOnly==2,"seek cancellation");
        refuse([&]{direct.build(ab,x,bc,y);});
    } // no input edge survives
    const auto held=direct.bytes();
    direct.apply(pixels);
    for(const auto& p:pixels)check(p==a,"seek C to A");
    direct.apply(pixels);
    for(size_t i=0;i<pixels.size();++i){
        const auto expected=i==4096||i==32399?c:i==1?tag:i==3?paint:i==4?edit:i==5?wide:a;
        check(pixels[i]==expected,"seek A to C");
    }
    check(direct.bytes()==held,"seek retained scratch");
    for(bool empty:{true,false}){
        OrderLog ab,bc;
        ViewLog x,y;
        if(!empty){
            ab.append(32399);x.append(a,b);
            bc.append(32399);y.append(b,a);
        }
        ab.seal();bc.seal();x.seal();y.seal();
        SeekLog same;
        same.build(ab,x,bc,y);
        same.apply(pixels);
        check(!same.changed && same.bytes()==sizeof(same),"identity seek has a body");
    }
    std::cout<<"seekLogControls restored=1 unchanged=1 overlap=1 independent=1 namespace=1"
             <<" bothMaterials=1 tail=1 empty=1 reverse=1 replay=1\n";
}
} // namespace room::scatter
