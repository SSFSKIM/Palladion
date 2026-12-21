#pragma once
// Private in-process viewer edge. The caller supplies the same endpoint
// order in both directions and checks the current end. No positions,
// producer state, transfer function, previous edge or packet history.
#include <bit>
#include <cstring>
#include <memory>
#include <zstd.h>

namespace room::scatter {
class ViewLog {
    using D=Picture::Display;
    using B=std::uint8_t;
    using H=std::uint16_t;
    static constexpr size_t limit=32400,block=4096,planes=11;
    static_assert(planes*block<=UINT16_MAX);
    struct Chunk {
        std::unique_ptr<B[]> body;
        H mask=0,size=0;
    };
    std::array<Chunk,(limit+block-1)/block> chunks{};
    enum class Phase {building,sealed,reading};
    Phase phase=Phase::building;
    size_t count=0,cursor=0,payload=0;
    std::unique_ptr<B[]> work;
    std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> decoder{nullptr,ZSTD_freeDCtx};
    std::array<H,planes> offset{};
    size_t colour=0,tags=0,both=0,material=0,rawBytes=0,packedCopies=0;
    size_t compressed=0,literal=0,zero=0,encoderPeak=0,buildScratch=0;
    size_t passes=0,decoderPeak=0,readScratch=0,bodyReads=0,decoded=0,zeroFill=0;

    static size_t raw(const Chunk& c,size_t n){return n*std::popcount(c.mask);}
    size_t workspace()const{
        return (work?planes*block:0)+(decoder?ZSTD_sizeof_DCtx(decoder.get()):0);
    }

    // Drop all-zero planes in this block. Move only towards the beginning
    // of the buffer, so even a short final block needs no second transpose.
    void closeBlock(size_t n){
        auto& c=chunks[(count-1)/block];
        if(!c.mask){++zero;return;}
        size_t at=0;
        for(size_t j=0;j<planes;++j)if(c.mask&(1u<<j)){
            if(at!=j*block){
                std::memmove(work.get()+at,work.get()+j*block,n);
                packedCopies+=n;
            }
            at+=n;
        }
        check(at==raw(c,n),"view plane extent");
        rawBytes+=at;
        const size_t bound=ZSTD_compressBound(at);
        auto tmp=std::make_unique_for_overwrite<B[]>(bound);
        std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
        check(bool(ctx),"view encoder allocation");
        const auto z=ZSTD_compressCCtx(ctx.get(),tmp.get(),bound,work.get(),at,1);
        check(!ZSTD_isError(z),"view compression");
        const size_t used=ZSTD_sizeof_CCtx(ctx.get());
        encoderPeak=std::max(encoderPeak,used);
        buildScratch=std::max(buildScratch,planes*block+planes+bound+used+sizeof(ctx)+sizeof(tmp));
        ctx.reset();
        c.size=H(std::min(at,z));
        c.body=std::make_unique_for_overwrite<B[]>(c.size);
        std::memcpy(c.body.get(),z<at?tmp.get():work.get(),c.size);
        payload+=c.size;
        if(z<at)++compressed;
        else ++literal;
    }
    void openBlock(const Chunk& c){
        const size_t n=std::min(block,count-cursor);
        const size_t size=raw(c,n);
        check(c.size && c.size<=size,"invalid view log chunk");
        if(!work)work=std::make_unique_for_overwrite<B[]>(planes*block);
        if(c.size==size)std::memcpy(work.get(),c.body.get(),size);
        else{
            if(!decoder)decoder.reset(ZSTD_createDCtx());
            check(decoder && ZSTD_decompressDCtx(decoder.get(),work.get(),size,
                                                 c.body.get(),c.size)==size,"view decompression");
            decoderPeak=std::max(decoderPeak,ZSTD_sizeof_DCtx(decoder.get()));
        }
        readScratch=std::max(readScratch,workspace());
        bodyReads+=c.size;
        decoded+=size;
        // Map every omitted plane to one shared zero row. At least one
        // row of space is available exactly when a plane is missing.
        if(size<planes*n){std::memset(work.get()+size,0,n);zeroFill+=n;}
        size_t at=0;
        for(size_t j=0;j<planes;++j){
            const bool present=c.mask&(1u<<j);
            offset[j]=H(present?at:size);
            if(present)at+=n;
        }
    }

public:
    void append(const D& before,const D& after){
        check(phase==Phase::building && count<limit,"view append phase or extent");
        if(!work){
            work=std::make_unique_for_overwrite<B[]>(planes*block);
            buildScratch=planes*block+planes;
        }
        // All operations are XOR on exact bytes. Predict red and blue
        // changes from green; predict the edit change from the base change.
        // Do not assume the material colours or the two namespaces agree.
        std::array<B,planes> diff{};
        for(size_t k=0;k<3;++k){
            diff[k]=before.base[k]^after.base[k];
            diff[k+3]=before.edit[k]^after.edit[k]^diff[k];
        }
        material+=bool(diff[3]|diff[4]|diff[5]);
        diff[0]^=diff[1];diff[2]^=diff[1];
        const auto id=before.selected.id^after.selected.id;
        for(size_t j=0;j<4;++j)diff[6+j]=B(id>>(8*j));
        diff[10]=B(before.selected.screen!=after.selected.screen);
        const bool rgb=before.base!=after.base || before.edit!=after.edit;
        const bool pick=before.selected!=after.selected;
        colour+=rgb;tags+=pick;both+=rgb&&pick;
        auto& c=chunks[count/block];
        for(size_t j=0;j<planes;++j){
            work[j*block+count%block]=diff[j];
            if(diff[j])c.mask|=H(1u<<j);
        }
        ++count;
        if(count%block==0)closeBlock(block);
    }
    void seal(){
        check(phase==Phase::building,"duplicate view seal");
        if(count%block)closeBlock(count%block);
        work.reset();
        phase=Phase::sealed;
    }
    void reset(){
        check(phase==Phase::sealed,"view log not sealed or unfinished");
        phase=Phase::reading;
        cursor=0;
    }
    D flip(const D& current){
        check(phase==Phase::reading && cursor<count,"view flip phase or extent");
        const auto& c=chunks[cursor/block];
        if(!c.mask){++cursor;return current;}
        const auto i=cursor%block;
        if(!i)openBlock(c);
        auto get=[&](size_t j){return work[offset[j]+i];};
        D out=current;
        const B green=get(1);
        for(size_t k=0;k<3;++k){
            const B delta=k==1?green:B(get(k)^green);
            out.base[k]^=delta;
            out.edit[k]^=delta^get(k+3);
        }
        for(size_t k=0;k<4;++k)out.selected.id^=std::uint32_t(get(k+6))<<(8*k);
        out.selected.screen=out.selected.screen!=bool(get(10));
        ++cursor;
        return out;
    }
    void finish(){
        check(phase==Phase::reading && cursor==count,"incomplete view pass");
        check(bodyReads==(passes+1)*payload && decoded==(passes+1)*rawBytes,"view replay bill");
        decoder.reset();
        work.reset();
        phase=Phase::sealed;
        ++passes;
    }
    size_t bytes()const{return sizeof(*this)+payload+workspace();}
    void print(const char* label)const{
        // Requested capacities, excluding allocator internals, caller
        // displays and order log. Scratch peaks are incremental to the
        // retained object + bodies. Read traffic accumulates across passes.
        std::cout<<"returnView stage="<<label<<" entries="<<count<<" colours="<<colour
                 <<" tags="<<tags<<" both="<<both<<" tagOnly="<<tags-both
                 <<" unchanged="<<count-colour-(tags-both)<<" editResiduals="<<material
                 <<" plane_B="<<planes*count<<" kept_B="<<rawBytes<<" compactMove_B="<<packedCopies
                 <<" zstd1="<<compressed<<" literal="<<literal<<" zero="<<zero
                 <<" payload_B="<<payload<<" object_B="<<sizeof(*this)
                 <<" retained_B="<<sizeof(*this)+payload<<" current_B="<<bytes()
                 <<" buildScratch_B="<<buildScratch<<" encoder_B="<<encoderPeak
                 <<" readScratch_B="<<readScratch<<" decoder_B="<<decoderPeak
                 <<" passes="<<passes<<" read_B="<<bodyReads<<" decoded_B="<<decoded
                 <<" zeroFill_B="<<zeroFill<<'\n';
    }
};

inline void viewLogControls(){
    using D=Picture::Display;
    auto refuse=[](auto run){
        try{run();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid view log operation accepted");
    };
    const D sky{{0,128,255},{4,8,16},{0,false}};
    ViewLog empty;
    refuse([&]{empty.reset();});
    empty.seal();empty.reset();
    refuse([&]{empty.flip(sky);});
    empty.finish();

    // One nonzero byte cannot benefit from compression. The ID does not
    // change: the namespace itself must be carried in the stream.
    D label=sky;
    label.selected={7,false};
    D screen=label;
    screen.selected.screen=true;
    ViewLog one;
    one.append(label,screen);one.seal();
    refuse([&]{one.append(label,screen);});
    refuse([&]{one.seal();});
    refuse([&]{one.flip(label);});
    one.reset();
    refuse([&]{one.finish();});
    refuse([&]{one.reset();});
    check(one.flip(screen)==label,"view namespace reversal");
    refuse([&]{one.flip(label);});
    one.finish();
    one.reset();
    check(one.flip(label)==screen,"view namespace replay");
    one.finish();

    // Full, all-zero and partial blocks. Include equal, base-only,
    // material-only, tag-only and compound changes at nontrivial offsets.
    auto after=[&](size_t i){
        D v=sky;
        if(i>=4096 && i<8192)return v;
        if(i>=8192 && i<12288){
            // Identical grey change on both materials: green alone.
            for(int k=0;k<3;++k){v.base[k]^=255;v.edit[k]^=255;}
            return v;
        }
        if(i%3==0)v.base[0]^=uint8_t(i+1);
        if(i%5==0)v.edit[2]^=uint8_t(i+127);
        if(i%7==0)v.selected={UINT32_MAX,true};
        if(i%11==0)v.selected={uint32_t(i*65537u),false};
        if(i==32399)v={{255,0,17},{129,1,255},{UINT32_MAX,true}};
        return v;
    };
    ViewLog log;
    for(size_t i=0;i<32400;++i)log.append(sky,after(i));
    refuse([&]{log.append(sky,sky);});
    log.seal();
    const auto held=log.bytes();
    for(bool undo:{true,false}){
        log.reset();
        for(size_t i=0;i<32400;++i){
            const auto v=after(i);
            check(log.flip(undo?v:sky)==(undo?sky:v),"return display mismatch");
        }
        log.finish();
        check(log.bytes()==held,"view scratch retained");
    }
    std::cout<<"returnViewControls empty=1 literal=1 namespace=1 full=32400 zeroBlock=1"
             <<" tail=1 commonGrey=1 reverse=1 replay=1 extent=1 wide=1\n";
}
} // namespace room::scatter
