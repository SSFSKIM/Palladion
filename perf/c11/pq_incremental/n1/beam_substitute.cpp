// Private, same-host window experiment. Input: one externally verified
// BPR1 only. No previous packet, donor, fresh image, or full source.
// c++ -std=c++20 -O2 beam_substitute.cpp -lzstd -o substitute
#include "../../../pq_shot/beam.h"
#include "beam_patch.h"
#include <zstd.h>
#include <cstdio>
#include <cstring>
#include <memory>

namespace pqbeam::substitute {
using Bytes=repair::Bytes;
using View=std::span<const uint8_t>;
using U=uint32_t;
static_assert(std::endian::native==std::endian::little);

// Not encoded in BPR1. The outer binding fixes this position, grid
// and first frame before substitution is considered.
struct Grid {
    U x,y,width,height;
    U count()const{return width*height;}
    U key(U i)const{return (x+i/height)*1080+(y+i%height);}
};
constexpr U first=200;
constexpr Grid window{896,344,180,90};

struct Work {
    size_t sites=0,edges=0,peakEdges=0,peakSite=0;
    size_t outputPeak=0,growth=0,reversePeak=0;
    size_t raw=0,owner=0,types=0,geometry=0,address=0,tests=0,comparisons=0;
    void site(const Site& s){
        ++sites;
        size_t total=0;
        for(const auto& r:s.steps){
            edges+=r.edges.size();total+=sizeof(Edge)*r.edges.capacity();
        }
        peakEdges=std::max(peakEdges,total);
    }
    void report()const{
        std::cout<<"substituteFull sites="<<sites<<" fans="<<edges
            <<" prefix_B="<<sizeof(Header)+4<<" address_B="<<address<<" modes_B="<<sites
            <<" raw_B="<<raw<<" owner_B="<<owner<<" types_B="<<types
            <<" geometry_B="<<geometry<<" table_tests="<<tests<<" edge_tests="<<comparisons
            <<" peak_site_B="<<peakSite<<" edge_capacity_B="<<peakEdges
            <<" state_B="<<sizeof(*this)+sizeof(tape::Reader)+sizeof(tape::Writer)+
                sizeof(Site)+sizeof(tape::Fans)+sizeof(tape::Words)+sizeof(tape::Plan)+sizeof(Header)
            <<" output_peak_B="<<outputPeak<<" output_growth_B="<<growth
            <<" inverse_buffer_peak_B="<<reversePeak<<'\n';
    }
};

// Empty result means "send the original BPR1 unchanged". Only a
// complete file can be substituted. Keep its compressed output, not
// either decoded exposure. All cross-exposure predictors reset at XY.
Bytes convert(View patch,const Grid& grid,Work& work){
    tape::Reader r{patch,{}};
    demand(r.get(4)==repair::magic);
    const U a=U(r.get(2)),b=U(r.get(2)),n=grid.count();
    demand(n&&n<=16200&&a<=n&&b<=n);
    if(a!=n||b!=n)return {};
    tape::Writer w;
    w.out.reserve(patch.size());
    w.cost.allocated=w.out.capacity();
    w.out.resize(sizeof(Header));
    w.put(n,4);
    U next=0;
    for(U i=0;i<n;++i){
        const U code=r.var(),gap=code>>2;
        demand((code&3)==3&&gap<tape::positions-next);
        const U key=next+gap;
        // Negative: counts and presence alone, without grid identity.
        next=key+1;
        Site s{};
        s.x=int(key/1080);s.y=int(key%1080);
        repair::readBlock(r,s.steps.data());
        repair::readBlock(r,s.steps.data()+8);
        work.site(s);
        const size_t begin=w.out.size();
        w.var(gap);
        w.cost.address+=w.out.size()-begin;
        tape::writeBody(w,s);
        work.peakSite=std::max(work.peakSite,w.out.size()-begin);
    }
    demand(r.data.empty()&&w.out.size()-sizeof(Header)<(1u<<28));
    const Header h{signature,first,n,U(w.out.size()-sizeof(Header))};
    std::memcpy(w.out.data(),h.data(),sizeof(h));
    const auto& c=w.cost;
    demand(4+n+c.address+c.stock+c.owners+c.tags+c.geometry==h[3]);
    work.raw=c.stock;work.owner=c.owners;work.types=c.tags;
    work.geometry=c.geometry;work.address=c.address;
    work.tests=c.tests;work.comparisons=c.compares;
    work.outputPeak=c.allocated;work.growth=c.moved;
    return std::move(w.out);
}

// Regenerate BPR1 from the replacement *alone*. The expected bytes
// are only a comparison sink; they never supply records or metadata.
void inverse(View full,View expected,const Grid& grid,Work& work){
    Header h{};
    demand(full.size()>=sizeof(h));
    std::memcpy(h.data(),full.data(),sizeof(h));
    const U n=grid.count();
    demand(h[0]==signature&&h[1]==first&&h[2]==n&&h[3]==full.size()-sizeof(h));
    tape::Reader r{full.subspan(sizeof(h)),{}};
    demand(r.get(4)==n);
    tape::Writer w;
    auto flush=[&]{
        demand(expected.size()>=w.out.size()&&
               std::equal(w.out.begin(),w.out.end(),expected.begin()));
        expected=expected.subspan(w.out.size());
        w.out.clear();
    };
    w.put(repair::magic,4);w.put(n,2);w.put(n,2);
    flush();
    U next=0;
    for(U i=0;i<n;++i){
        const U gap=r.var();
        demand(gap<tape::positions-next&&next+gap==grid.key(i));
        next+=gap+1;
        Site s{};
        tape::readBody(r,s,U(r.get(1)));
        w.var((gap<<2)|3u);
        repair::writeBlock(w,s.steps.data());
        repair::writeBlock(w,s.steps.data()+8);
        flush();
    }
    demand(expected.empty()&&r.data.empty());
    work.reversePeak=w.cost.allocated;
}

void controls(){
    const Grid g{10,12,2,2};
    std::vector<Site> sites(g.count());
    for(U i=0;i<g.count();++i){
        auto& s=sites[i];s.x=int(g.key(i)/1080);s.y=int(g.key(i)%1080);
        s.steps[7].owner=UINT32_MAX;
        s.steps[7].raw[6]=0x8000;
        s.steps[7].type=Type::Boundary;
        s.steps[7].edges={{{1,-0.},{1,1},-.5},{{1,1},{0,1},.25}};
        s.steps[8]=s.steps[7]; // repetition across the two block dictionaries
        s.steps[9].type=Type::Zero;
        s.steps[15].owner=i;
    }
    sites[0].steps[8].edges[0].a.y=0.;
    sites[1].steps[8].edges[1].weight=std::nextafter(.25,1.);
    std::swap(sites[2].steps[8].edges[0],sites[2].steps[8].edges[1]);
    const auto patch=repair::encodeRows({sites,sites},false);
    Work w;
    auto full=convert(patch,g,w);
    const auto expected=encode(sites);
    demand(full.size()==sizeof(Header)+expected.size()&&
           std::equal(expected.begin(),expected.end(),full.begin()+sizeof(Header)));
    inverse(full,patch,g,w);
    auto missing=sites;missing.pop_back();
    for(const auto& rows:{repair::Rows{},repair::Rows{sites,missing},
                          repair::Rows{missing,sites},repair::Rows{missing,missing}})
        demand(convert(repair::encodeRows(rows,false),g,w).empty());
    auto reject=[](auto op){
        try{op();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid substitute accepted");
    };
    // Counts alone cannot distinguish an equally large shifted window.
    reject([&]{convert(patch,Grid{10,13,2,2},w);});
    auto truncated=patch;truncated.pop_back();
    reject([&]{convert(truncated,g,w);});
    auto trailing=patch;trailing.push_back(0);
    reject([&]{convert(trailing,g,w);});
    auto changed=patch;changed.back()^=1;
    reject([&]{inverse(full,changed,g,w);});
    std::cout<<"substituteControl cross_exposure=1 partial=4 wrong_grid=1 malformed=2 inverse_negative=1\n";
}

// Independent one-shot zstd option, level 3 as in beam_spatial.cpp.
// Measure these buffers separately from the uncompressed transcode.
size_t compressCheck(View bytes,const char* name){
    Bytes dest(ZSTD_compressBound(bytes.size()));
    size_t length=0,encoder=0,decoder=0;
    {
        std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx{ZSTD_createCCtx(),ZSTD_freeCCtx};
        demand(bool(ctx));
        length=ZSTD_compressCCtx(ctx.get(),dest.data(),dest.size(),bytes.data(),bytes.size(),3);
        demand(!ZSTD_isError(length)&&ZSTD_getFrameContentSize(dest.data(),length)==bytes.size());
        encoder=ZSTD_sizeof_CCtx(ctx.get());
    }
    Bytes audit(bytes.size());
    {
        std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> ctx{ZSTD_createDCtx(),ZSTD_freeDCtx};
        demand(bool(ctx));
        demand(ZSTD_decompressDCtx(ctx.get(),audit.data(),audit.size(),dest.data(),length)==bytes.size());
        decoder=ZSTD_sizeof_DCtx(ctx.get());
    }
    demand(std::equal(audit.begin(),audit.end(),bytes.begin()));
    std::cout<<"substituteZstd source="<<name<<" version="<<ZSTD_versionString()
        <<" level=3 raw_B="<<bytes.size()<<" zstd_B="<<length
        <<" compressed_capacity_B="<<dest.capacity()<<" encode_ctx_B="<<encoder
        <<" audit_ctx_B="<<decoder<<" audit_buffer_B="<<audit.capacity()<<" exact=1\n";
    return length;
}

void run(const char* path,const char* output){
    const auto patch=repairPacket(path);
    const auto original=compressCheck(patch,"patch");
    Work work;
    const auto full=convert(patch,window,work);
    size_t compressed=original;
    if(!full.empty()){
        inverse(full,patch,window,work);
        work.report();
        compressed=compressCheck(full,"full");
    }
    const auto& chosen=full.empty()?patch:full;
    if(output){
        auto* file=std::fopen(output,"wbx");
        if(!file)throw std::runtime_error("need a new output file");
        const auto written=std::fwrite(chosen.data(),1,chosen.size(),file);
        const auto closed=std::fclose(file);
        demand(!closed&&written==chosen.size()&&std::filesystem::file_size(output)==written);
    }
    std::cout<<"PASS substitute mode="<<(full.empty()?"BPR1":"full")
        <<" patch_B="<<patch.size()<<" input_capacity_B="<<patch.capacity()
        <<" selected_B="<<chosen.size()<<" patch_zstd_B="<<original
        <<" selected_zstd_B="<<compressed<<" exact=1\n";
}
} // namespace pqbeam::substitute

int main(int argc,char** argv)try{
    if(argc!=2&&argc!=3)throw std::runtime_error("expected PATCH [NEW_OUTPUT]");
    pqbeam::substitute::controls();
    pqbeam::substitute::run(argv[1],argc==3?argv[2]:nullptr);
}catch(const std::exception& e){
    std::cerr<<"FAIL substitute: "<<e.what()<<'\n';
    return 1;
}
