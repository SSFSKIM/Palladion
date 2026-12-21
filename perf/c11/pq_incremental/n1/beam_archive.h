// Private CPU archive arm only. Included by beam_store.h after beam_patch.h.
#pragma once
#include <cstring>
#include <memory>
#include <type_traits>
#include <zstd.h>

namespace pqbeam::archive {

// One direction-independent stream. Never expand a Slot into a Site.
// For unequal lengths only the common prefix needs an XOR. Group all
// unmatched suffixes together for the compressor, not interspersed with
// the XOR residuals. Their bytes are literal on growth, checked on shrink.
class Tape {
    using B=uint8_t;
    using U=tape::U;
    using Buffer=std::unique_ptr<B[]>;
    static constexpr size_t columns=7,records=1024,limit=128*1024;
    struct Block {
        Buffer data;
        size_t count=0,raw=0,shared=0,stored=0;
    };
    std::vector<Block> blocks;
    size_t count=0,packed=0,raw=0,shared=0,literals=0;
    size_t growth=0,encoder=0,buildPeak=0,compressedInput=0,compressedOutput=0;
    struct Pass {
#ifdef PQ_SLAB
        size_t held=0,copied=0,headerWrites=0,offsetReads=0,arenas=0,workBuffers=0,decoderCreates=0;
#endif
        size_t decoder=0,workspace=0,headers=0,allocated=0,released=0;
        size_t read=0,written=0,peak=0,pages=0;
    } bill;

    static void put(B* p,size_t stride,U value,size_t width){
        for(size_t j=0;j<width;++j)p[j*stride]=B(value>>(8*j));
    }
    static U get(const B* p,size_t stride,size_t width){
        U value=0;
        for(size_t j=0;j<width;++j)value|=U(p[j*stride])<<(8*j);
        return value;
    }

public:
    size_t bytes()const{return packed+blocks.capacity()*sizeof(Block);}

    void build(const auto& live,const auto& pending){
        count=pending.count;
        if(!count)return;
        using Encoder=std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)>;
        Encoder ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
        demand(bool(ctx));
        blocks.reserve((count+records-1)/records);
#ifdef PQ_SLAB
        const auto at=[&](size_t j){return pending[j];};
#else
        const auto at=[&](size_t j)->const auto&{
            constexpr auto width=std::remove_cvref_t<decltype(pending)>::block;
            return pending.pages[j/width][j%width];
        };
#endif
        U next=0;
        for(size_t start=0;start<count;){
            // One exceptionally large site can use a dedicated block.
            // Ordinary blocks are bounded in both bytes and slot count.
            size_t overlap=0,n=0,size=0;
            while(start+n<count&&n<records){
                const auto& entry=at(start+n);
                const auto& old=live[entry.key()];
                const size_t cost=columns+std::max(old.length,entry.length);
                if(n&&size+cost>limit)break;
                size+=cost;
                overlap+=std::min(old.length,entry.length);
                ++n;
            }
            if(blocks.size()==blocks.capacity())growth+=blocks.capacity()*sizeof(Block);
            auto& block=blocks.emplace_back();
            block.count=n;block.raw=size;block.shared=overlap;
            auto buf=std::make_unique_for_overwrite<B[]>(size);
            B* plane=buf.get();
            B* both=plane+columns*n;
            B* one=both+overlap;
            for(size_t i=0;i<n;++i){
                const auto& entry=at(start+i);
                const U pos=entry.key();
                const auto& old=live[pos];
                demand(pos>=next&&pos<16200);
                put(plane+i,n,pos-next,2);
                next=pos+1;
                // Even two empty tails can have distinct type modes.
                plane[2*n+i]=B(old.flags()^entry.flags());
                put(plane+3*n+i,n,old.length^entry.length,4);
                const auto a=old.body(),b=entry.body();
                const auto common=std::min(a.size(),b.size());
                for(size_t k=0;k<common;++k)both[k]=a[k]^b[k];
                both+=common;
                const auto extra=(a.size()>b.size()?a:b).subspan(common);
                if(!extra.empty())std::memcpy(one,extra.data(),extra.size());
                one+=extra.size();
            }
            demand(both==plane+columns*n+overlap&&one==plane+size);
            const size_t bound=ZSTD_compressBound(size);
            demand(bound&&!ZSTD_isError(bound));
            auto tmp=std::make_unique_for_overwrite<B[]>(bound);
            const auto z=ZSTD_compressCCtx(ctx.get(),tmp.get(),bound,plane,size,3);
            demand(!ZSTD_isError(z));
            encoder=std::max(encoder,ZSTD_sizeof_CCtx(ctx.get()));
            buildPeak=std::max(buildPeak,size+bound+encoder+sizeof(ctx)+sizeof(buf)+sizeof(tmp));
            block.stored=std::min(z,size);
            block.data=std::make_unique_for_overwrite<B[]>(block.stored);
            std::memcpy(block.data.get(),z<size?tmp.get():plane,block.stored);
            literals+=z>=size;
            if(z<size){compressedInput+=size;compressedOutput+=z;}
            packed+=block.stored;
            raw+=size;
            shared+=overlap;
            start+=n;
        }
    }

    // The log is private and immutable. Materialize only the target
    // compressed slots. Even the last allocation/decoder can fail before
    // any change to the donor, counters or cursor is published.
    void restore(const auto& live,auto& pending,auto& work){
        Pass cost;
        pending.reserve(count);
        using Decoder=std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)>;
        Decoder ctx{nullptr,ZSTD_freeDCtx};
#ifdef PQ_SLAB
        size_t largest=0;
        for(const auto& b:blocks)if(b.stored!=b.raw)largest=std::max(largest,b.raw);
        Buffer scratch;
        if(largest)scratch=std::make_unique_for_overwrite<B[]>(largest);
#endif
        U next=0;
        for(const auto& block:blocks){
            const auto n=block.count;
            const B* plane=block.data.get();
#ifndef PQ_SLAB
            Buffer scratch;
#endif
            if(block.stored!=block.raw){
                if(!ctx)ctx.reset(ZSTD_createDCtx());
#ifndef PQ_SLAB
                scratch=std::make_unique_for_overwrite<B[]>(block.raw);
#endif
                demand(ctx&&ZSTD_decompressDCtx(ctx.get(),scratch.get(),block.raw,
                                                plane,block.stored)==block.raw);
                plane=scratch.get();
                cost.decoder=std::max(cost.decoder,ZSTD_sizeof_DCtx(ctx.get()));
            }
#ifndef PQ_SLAB
            cost.workspace=std::max(cost.workspace,cost.decoder+(scratch?block.raw:0)+
                                     sizeof(ctx)+sizeof(scratch));
#endif
            size_t both=columns*n,one=both+block.shared;
            for(size_t i=0;i<n;++i){
                const U pos=next+get(plane+i,n,2);
                demand(pos<live.size());
                next=pos+1;
                const auto& old=live[pos];
                const U mode=old.flags()^plane[2*n+i];
                const U length=old.length^get(plane+3*n+i,n,4);
                const auto common=std::min(length,old.length);
                const auto extra=std::max(length,old.length)-common;
                demand(common<=columns*n+block.shared-both&&extra<=block.raw-one);
                const auto before=old.body();
                auto* dst=pending.target(pos,old,mode,length);
                for(size_t k=0;k<common;++k)dst[k]=before[k]^plane[both+k];
                if(length>common)std::memcpy(dst+common,plane+one,extra);
                if(old.length>common)demand(!std::memcmp(before.data()+common,plane+one,extra));
                both+=common;one+=extra;
                cost.read+=old.length;
                cost.written+=length;
                cost.released+=old.length!=0;
                cost.allocated+=length!=0;
            }
            demand(both==columns*n+block.shared&&one==block.raw);
        }
        demand(pending.count==count&&pending.payload==cost.written);
#ifdef PQ_SLAB
        // Last checked operation, including all held suffixes. Count
        // whole-generation capacity, not just the changed body bytes.
        pending.finish();
        cost.workspace=cost.decoder+largest+sizeof(ctx)+sizeof(scratch);
        cost.headers=sizeof(pending)+pending.fresh.headers();
        cost.peak=cost.workspace+cost.headers+pending.fresh.capacityBytes+sizeof(cost)+sizeof(work);
        cost.allocated=pending.fresh.allocations();
        cost.released=count?live.allocations():0;
        bill.workBuffers+=bool(scratch);
        bill.decoderCreates+=bool(ctx);
        bill.held+=pending.bill.held;
        bill.copied+=pending.bill.copied;
        bill.headerWrites+=pending.bill.headers;
        bill.offsetReads+=pending.bill.offsetReads;
        bill.arenas+=pending.fresh.capacityBytes;
#endif
        work.writes=count;
        work.written=count+cost.written;
        work.released=cost.released;
        work.allocated=cost.allocated;
#ifndef PQ_SLAB
        cost.headers=sizeof(pending)+pending.headers();
        cost.peak=cost.workspace+cost.headers+cost.written+sizeof(cost)+sizeof(work);
        bill.pages+=pending.pages.size();
#endif
        bill.decoder=std::max(bill.decoder,cost.decoder);
        bill.workspace=std::max(bill.workspace,cost.workspace);
        bill.headers=std::max(bill.headers,cost.headers);
        bill.peak=std::max(bill.peak,cost.peak);
        bill.allocated+=cost.allocated;
        bill.released+=cost.released;
        bill.read+=cost.read;
        bill.written+=cost.written;
    }

    void print(const char* label,size_t flips,size_t object,size_t slot)const{
        const auto extra=raw-columns*count-shared;
        std::cout<<"beamArchive stage="<<label<<" slots="<<count<<" flips="<<flips
            <<" blocks="<<blocks.size()<<" zstd3="<<blocks.size()-literals<<" literal="<<literals
            <<" object_B="<<object<<" headers_B="<<blocks.capacity()*sizeof(Block)
            <<" payload_B="<<packed<<" total_B="<<object+bytes()
            <<" meta_B="<<columns*count<<" xor_B="<<shared<<" suffix_B="<<extra
            <<" input_B="<<raw<<" sourceRead_B="<<2*shared+extra
            <<" zstdKeptRaw_B="<<compressedInput<<" zstdKept_B="<<compressedOutput
            <<" encoder_B="<<encoder<<" buildScratchBound_B="<<sizeof(*this)+buildPeak+growth
            <<" headerGrowth_B="<<growth<<" packedCopy_B="<<packed<<'\n';
        // Logical body traffic over all flips. Scratch is additional to
        // retained history and the starting store; it includes the target
        // allocations while all displaced tails remain live.
#ifdef PQ_SLAB
        std::cout<<"beamSlabReplay stage="<<label<<" flips="<<flips
            <<" changed="<<count*flips<<" held="<<bill.held<<" unchangedCopy_B="<<bill.copied
            <<" directoryRead_B="<<bill.headerWrites+bill.offsetReads<<" directoryWrite_B="<<bill.headerWrites
            <<" row_B="<<slot<<" arenaReserved_B="<<bill.arenas
            <<" workspaceAllocs="<<bill.workBuffers<<" decoderCreates="<<bill.decoderCreates<<'\n';
#endif
        std::cout<<"beamArchiveReplay stage="<<label<<" flips="<<flips
#ifdef PQ_SLAB
            <<" slotExchanges=0 archiveRead_B="<<packed*flips
#else
            <<" slotExchanges="<<count*flips<<" archiveRead_B="<<packed*flips
#endif
            <<" expanded_B="<<raw*flips<<" decompressed_B="<<compressedInput*flips
            <<" donorRead_B="<<bill.read<<" targetWrite_B="<<bill.written
            <<" allocations="<<bill.allocated<<" frees="<<bill.released
#ifndef PQ_SLAB
            <<" pendingSlabs="<<bill.pages<<" pendingWrite_B="<<slot*count*flips
            <<" exchangeRead_B="<<2*slot*count*flips<<" exchangeWrite_B="<<2*slot*count*flips
#endif
            <<" decoder_B="<<bill.decoder<<" workspace_B="<<bill.workspace
            <<" pendingHeaders_B="<<bill.headers<<" replayScratchBound_B="<<bill.peak<<'\n';
    }
};
} // namespace pqbeam::archive
