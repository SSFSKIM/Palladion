#pragma once
// Private paired Classroom replay after compact.h. Only completed linear
// values and picks survive. No geometry, exposure state or future input.
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>

namespace room::scatter {
class Picture {
    friend void pictureControls();
    using H=std::uint16_t;
    using Pick=revision::Pick;
    using Frame=revision::Frame;
    // Handle zero denotes missing. Two more handles may be staged while
    // replacing an endpoint in an otherwise entirely distinct population.
    static constexpr size_t lanes=64,pageSize=256;
    static size_t population(size_t n){
        check(n<=16383,"scatter picture population");
        return n;
    }
    struct DisplayPage {
        std::array<std::array<uint8_t,3>,pageSize> pixels;
        std::array<uint64_t,pageSize/64> valid{};
    };
    struct Page {
        DisplayPage display;
        std::array<V,pageSize> rgb;
        std::array<H,pageSize> next{},refs{};
    };
    // Direct lookup of a pick never follows a colour handle. Keep the
    // seventeenth ID bit separate from the Screen namespace. Spill higher
    // bits and unequal material handles only in blocks that need them.
    struct Extra {
        std::array<H,lanes> upper{},edit{};
        size_t used=0;
    };
    struct Entry {H base=0,id=0;};
    struct Block {
        std::array<Entry,lanes> data{};
        uint64_t bit16=0,screen=0;
        std::unique_ptr<Extra> extra;
    };
    const size_t sites;
    std::vector<Block> blocks;
    std::vector<H> heads;
    std::vector<std::unique_ptr<Page>> pages;
    size_t issued=0,live=0,extended=0;
    H available=0;
    size_t writes=0,linearWrites=0,linearRGB=0,checkCodes=0,present=0,changed=0,distinct=0,wide=0;
    size_t hashes=0,tests=0,oldTests=0,unlinkTests=0,maxChain=0,shared=0,reused=0,released=0;
    size_t spillAlloc=0,spillFree=0,highWater=0;
    size_t displayReads=0,displayMisses=0,displayLookups=0;
    mutable size_t linearReads=0,reads=0,picks=0,readCodes=0,auditReads=0,auditCodes=0;

    size_t address(size_t i,int f)const{
        check(i<sites && (f==0 || f==1),"scatter picture address");
        return 2*i+size_t(f);
    }
    static Pick tag(const Block& b,size_t k){
        check(b.data[k].base,"missing scatter endpoint");
        const uint32_t upper=b.extra?b.extra->upper[k]:0;
        const uint32_t id=b.data[k].id | (uint32_t((b.bit16>>k)&1)<<16) | (upper<<17);
        return {id,bool((b.screen>>k)&1)};
    }
    static size_t lane(H h){return (h-1)%pageSize;}
    Page& page(H h){return *pages[(h-1)/pageSize];}
    const V& value(H h)const{return pages[(h-1)/pageSize]->rgb[lane(h)];}
    H& link(H h){return page(h).next[lane(h)];}

    // Hashing chooses a bucket only. Compare all three binary64 words
    // (including zero signs) before sharing a value across sites or materials.
    H& bucket(V v){
        ++hashes;
        uint64_t h=std::bit_cast<uint64_t>(v.x) ^
                   std::rotl(std::bit_cast<uint64_t>(v.y),21) ^
                   std::rotl(std::bit_cast<uint64_t>(v.z),42);
        h=(h^(h>>30))*0xbf58476d1ce4e5b9ULL;
        h=(h^(h>>27))*0x94d049bb133111ebULL;
        return heads[(h^(h>>31))&(heads.size()-1)];
    }
    H acquire(V v){
        auto& head=bucket(v);
        size_t chain=0;
        for(H h=head;h;h=link(h)){
            ++tests;
            maxChain=std::max(maxChain,++chain);
            if(revision::same(value(h),v)){
                ++shared;
                ++page(h).refs[lane(h)];
                return h;
            }
        }
        H h=available;
        if(h){
            available=link(h);
            ++reused;
        }else{
            check(issued<4*sites+2,"scatter RGB handle cap");
            if(!(issued%pageSize))pages[issued/pageSize]=std::make_unique<Page>();
            h=H(++issued);
        }
        auto& p=page(h);
        // Handle identity lasts only until its last reference goes
        // away. Reused slots must never inherit the prior display byte.
        const auto at=lane(h);
        p.display.valid[at/64]&=~(uint64_t{1}<<(at%64));
        p.rgb[at]=v;
        p.refs[lane(h)]=1;
        p.next[lane(h)]=head;
        head=h;
        ++live;
        return h;
    }
    void release(H h){
        if(!h || --page(h).refs[lane(h)])return;
        // No shifting a tail, scanning an endpoint directory or rewriting
        // unrelated handles. Reuse the chain link for the vacant slot.
        H* edge=&bucket(value(h));
        while(*edge!=h){
            ++unlinkTests;
            edge=&link(*edge);
        }
        ++unlinkTests;
        *edge=link(h);
        link(h)=available;
        available=h;
        --live;
        ++released;
    }
    // Count actual transfer calls, not an estimate from accepted writes.
    static ink::Value encode(const ink::Value& v,bool split,size_t& calls){
        auto codes=[&](V x){++calls;return ink::transfer_detail::codes(x);};
        const V base=codes(v.base);
        return {base,split?codes(v.edit):base};
    }
    Frame read(size_t i,int f,size_t& requests,size_t& calls)const{
        const auto a=address(i,f),k=a%lanes;
        const auto& b=blocks[a/lanes];
        const auto pick=tag(b,k);
        const H edit=b.extra?b.extra->edit[k]:0;
        const V base=value(b.data[k].base);
        const ink::Value linear{base,edit?value(edit):base};
        ++requests;
        return {encode(linear,edit!=0,calls),linear,pick};
    }
    size_t capacity()const{return ((issued+pageSize-1)/pageSize)*pageSize;}

public:
    explicit Picture(size_t n):sites(population(n)),blocks((2*n+lanes-1)/lanes),
        heads(std::bit_ceil((n+1)/2)),pages((4*n+2+pageSize-1)/pageSize){
        highWater=bytes();
    }
    Picture(const Picture&)=delete;
    Picture& operator=(const Picture&)=delete;

    void put(size_t i,int f,const Frame& frame){
        const auto a=address(i,f);
        const auto& v=frame.linear;
        const bool split=!revision::same(v.base,v.edit);
        check(revision::same(encode(v,split,checkCodes),frame.codes),"unrecoverable scatter codes");
        install(a,v,frame.selected,split);
    }
    void putLinear(size_t i,int f,const ink::Value& linear,Pick pick){
        const auto a=address(i,f);
        const bool split=!revision::same(linear.base,linear.edit);
        // Match codes()'s input guard without its clamp or sRGB transfer.
        check(std::isfinite(dot2(linear.base)) && (!split || std::isfinite(dot2(linear.edit))),
              "invalid scatter linear value");
        install(a,linear,pick,split);
        ++linearWrites;
        linearRGB+=1+split;
    }
private:
    void install(size_t a,const ink::Value& v,Pick pick,bool split){
        const size_t k=a%lanes;
        auto& b=blocks[a/lanes];
        auto& entry=b.data[k];
        const H upper=H(pick.id>>17);
        const H oldEdit=b.extra?b.extra->edit[k]:0;
        const H oldUpper=b.extra?b.extra->upper[k]:0;
        const bool needs=split || upper,had=oldEdit || oldUpper;
        const bool baseChange=!entry.base || !revision::same(value(entry.base),v.base);
        const bool editChange=split?(!oldEdit || !revision::same(value(oldEdit),v.edit)):oldEdit!=0;

        // Stage before releasing either handle. In particular a material
        // swap, or moving the last edit reference into base, is safe.
        std::unique_ptr<Extra> fresh;
        if(needs && !b.extra)fresh=std::make_unique<Extra>();
        H base=entry.base,edit=oldEdit;
        if(baseChange)base=acquire(v.base);
        try{
            if(editChange)edit=split?acquire(v.edit):0;
        }catch(...){
            if(baseChange)release(base);
            throw;
        }
        if(fresh){
            b.extra=std::move(fresh);
            ++extended;++spillAlloc;
        }
        highWater=std::max(highWater,bytes());
        ++writes;
        oldTests+=bool(entry.base)+(split && oldEdit);
        present+=!entry.base;
        changed+=entry.base && (baseChange || editChange);
        distinct+=split;distinct-=bool(oldEdit);
        wide+=bool(upper);wide-=bool(oldUpper);
        if(baseChange)release(entry.base);
        if(editChange)release(oldEdit);
        entry={base,H(pick.id)};
        const uint64_t bit=uint64_t(1)<<k;
        b.bit16=(pick.id&0x10000u)?b.bit16|bit:b.bit16&~bit;
        b.screen=pick.screen?b.screen|bit:b.screen&~bit;
        if(needs || had){
            auto& e=*b.extra;
            e.edit[k]=edit;e.upper[k]=upper;
            e.used+=needs;e.used-=had;
            if(!e.used){
                b.extra.reset();
                --extended;++spillFree;
            }
        }
    }
public:
    Pick selected(size_t i,int f)const{
        const auto a=address(i,f);
        const auto result=tag(blocks[a/lanes],a%lanes);
        ++picks;
        return result;
    }
    Frame get(size_t i,int f)const{return read(i,f,reads,readCodes);}
    std::pair<ink::Value,Pick> current(size_t i,int f)const{
        const auto a=address(i,f),k=a%lanes;
        const auto& b=blocks[a/lanes];
        const auto pick=tag(b,k);
        const H edit=b.extra?b.extra->edit[k]:0;
        const auto base=value(b.data[k].base);
        ++linearReads;
        return {ink::Value{base,edit?value(edit):base},pick};
    }
    using RGB=std::array<uint8_t,3>;
    struct Display {
        RGB base,edit;
        Pick selected;
        bool operator==(const Display&)const=default;
    };
    Display display(size_t i,int f){
        auto rgb=[&](H h){
            ++displayLookups;
            auto& cache=page(h).display;
            const auto at=lane(h);
            auto& mask=cache.valid[at/64];
            const auto bit=uint64_t{1}<<(at%64);
            if(!(mask&bit)){
                const auto b=motion_detail::rounded(ink::transfer_detail::codes(value(h)));
                cache.pixels[at]={uint8_t(b.x),uint8_t(b.y),uint8_t(b.z)};
                ++readCodes;++displayMisses;
                mask|=bit;
            }
            return cache.pixels[at];
        };
        const auto a=address(i,f),k=a%lanes;
        const auto& b=blocks[a/lanes];
        const auto pick=tag(b,k);
        const auto base=rgb(b.data[k].base);
        const H edit=b.extra?b.extra->edit[k]:0;
        ++displayReads;++reads;
        return {base,edit?rgb(edit):base,pick};
    }
    // Verification snapshots are not playback reads or encodes.
    Frame snapshot(size_t i,int f)const{return read(i,f,auditReads,auditCodes);}
    // Same capacity accounting as LightStore (no allocator headers).
    // Keep freed slots for later edits; count every page at high water,
    // not just occupied entries. No page or colour is ever relocated.
    size_t bytes()const{
        return sizeof(*this)-sizeof(auditReads)-sizeof(auditCodes)+
               blocks.capacity()*sizeof(Block)+extended*sizeof(Extra)+
               heads.capacity()*sizeof(H)+pages.capacity()*sizeof(std::unique_ptr<Page>)+
               (capacity()/pageSize)*sizeof(Page);
    }
    void print(const char* label)const{
        check(live<=present+distinct && released+live==issued+reused,"picture reference bill");
        check(displayMisses<=displayLookups&&displayLookups<=2*displayReads&&
              displayReads<=reads&&displayMisses<=readCodes,"display bill");
        std::cout<<"scatterDisplay "<<label<<" displayReads="<<displayReads
                 <<" lookups="<<displayLookups<<" hits="<<displayLookups-displayMisses
                 <<" transfers="<<displayMisses<<" invalidations="<<issued+reused
                 <<" display_B="<<(capacity()/pageSize)*sizeof(DisplayPage)
                 <<" linearReads="<<linearReads<<" auditOnly_B="<<sizeof(auditReads)+sizeof(auditCodes)<<'\n';
        std::cout<<"scatterPicture "<<label<<" sites="<<sites<<" endpoints="<<present
                 <<" coralDistinct="<<distinct<<" wide="<<wide<<" extensions="<<extended
                 <<" paletteRGB="<<live<<" capacityRGB="<<capacity()<<" freeRGB="<<issued-live
                 <<" block_B="<<blocks.capacity()*sizeof(Block)<<" extra_B="<<extended*sizeof(Extra)
                 <<" buckets_B="<<heads.capacity()*sizeof(H)<<" page_B="<<sizeof(Page)
                 <<" allPages_B="<<(capacity()/pageSize)*sizeof(Page)
                 <<" totalBytes="<<bytes()<<" peakBytes="<<highWater
                 <<" cumulativeWrites="<<writes<<" changedLinear="<<changed
                 <<" hashes="<<hashes<<" paletteProbes="<<tests<<" maxProbes="<<maxChain
                 <<" oldRGBTests="<<oldTests<<" materialTests="<<writes
                 <<" unlinkProbes="<<unlinkTests<<" shared="<<shared<<" slotReuse="<<reused
                 <<" released="<<released<<" extraAlloc="<<spillAlloc<<" extraFree="<<spillFree
                 <<" movedRGB=0 relinks=0 checkedWrites="<<writes-linearWrites
                 <<" linearWrites="<<linearWrites<<" linearInputsRGB="<<linearRGB
                 <<" checkEncodesRGB="<<checkCodes<<" reads="<<reads
                 <<" readEncodesRGB="<<readCodes<<" pickOnlyReads="<<picks
                 <<" auditReads="<<auditReads<<" auditEncodesRGB="<<auditCodes<<'\n';
    }
};

inline void pictureControls(){
    using revision::Frame;
    auto make=[](V base,V edit,revision::Pick p){
        return Frame{{ink::transfer_detail::codes(base),ink::transfer_detail::codes(edit)},
                     {base,edit},p};
    };
    auto refuse=[](auto run){
        try{run();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid picture operation accepted");
    };
    // Mix both write paths at one address. The collapsed pair requires
    // one transfer, and a split visible only in the zero sign requires two.
    {
        Picture s(1);
        const V base{0.,.25,.5};
        auto split=make(base,{-0.,.25,.5},{UINT32_MAX,true});
        auto equal=make(base,base,{0,false});
        s.putLinear(0,0,split.linear,split.selected);
        s.putLinear(0,1,equal.linear,equal.selected);
        check(s.selected(0,0)==split.selected && s.linearWrites==2 && s.linearRGB==3 &&
              !s.checkCodes && !s.readCodes && !s.auditCodes,"eager scatter transfer");
        check(chain::equal(s.snapshot(0,0),split) && chain::equal(s.snapshot(0,1),equal) &&
              s.auditReads==2 && s.auditCodes==3 && !s.readCodes,"scatter audit transfer");
        const auto [held,pick]=s.current(0,0);
        check(revision::same(held,split.linear)&&pick==split.selected&&
              s.readCodes==0&&s.auditCodes==3,"history preimage encoded or changed");
        auto invalid=equal.linear;
        invalid.edit.y=std::numeric_limits<double>::infinity();
        refuse([&]{s.putLinear(0,0,invalid,equal.selected);});
        check(chain::equal(s.get(0,0),split) && s.readCodes==2 && s.auditCodes==3 &&
              !s.checkCodes,"bad linear write or hidden transfer");
        s.put(0,0,equal);
        s.putLinear(0,1,split.linear,split.selected);
        check(chain::equal(s.get(0,0),equal) && chain::equal(s.snapshot(0,1),split) &&
              s.writes==4 && s.linearWrites==3 && s.checkCodes==1 &&
              s.readCodes==3 && s.auditCodes==5,"mixed picture encodes");
    }
    // Cross both a page boundary and a partial last pick block. Pair
    // addresses are interleaved even when writes arrive frame by frame.
    constexpr size_t n=129;
    Picture picture(n);
    std::array<Frame,2*n> expected;
    auto put=[&](size_t i,Frame value){
        picture.put(i/2,int(i%2),value);
        expected[i]=value;
    };
    auto verify=[&]{
        for(size_t i=0;i<expected.size();++i){
            auto got=picture.get(i/2,int(i%2));
            const auto screen=picture.display(i/2,int(i%2));
            const auto left=motion_detail::rounded(expected[i].codes.base);
            const auto right=motion_detail::rounded(expected[i].codes.edit);
            for(int c=0;c<3;++c)
                check(left[c]==screen.base[c]&&right[c]==screen.edit[c],"stale viewer byte");
            check(screen.selected==expected[i].selected,"stale viewer pick");
            const auto& want=expected[i];
            check(chain::equal(picture.snapshot(i/2,int(i%2)),want),"picture snapshot drift");
            check(revision::same(got.codes,want.codes) && revision::same(got.linear,want.linear) &&
                  got.selected==want.selected && picture.selected(i/2,int(i%2))==want.selected,
                  "picture endpoint drift");
        }
    };
    refuse([&]{picture.get(0,0);});
    refuse([&]{picture.selected(0,1);});
    refuse([&]{picture.put(n,0,{});});
    refuse([&]{picture.put(0,2,{});});
    for(int f=0;f<2;++f)for(size_t i=f;i<expected.size();i+=2){
        const double x=(i+1)/512.;
        put(i,make({x,.25,.5},{x,.25,.75},{uint32_t(i),false}));
    }
    verify();
    const auto unique=expected;
    // Reverse two handles, then alias both colour lanes across blocks.
    put(0,make(unique[0].linear.edit,unique[0].linear.base,{131071,true}));
    const V shared=unique.back().linear.edit;
    for(size_t i=1;i<expected.size();++i)put(i,make(shared,shared,{65536,false}));
    verify();
    const auto lean=picture.bytes();
    put(65,make(shared,shared,{UINT32_MAX,true}));
    put(66,make(shared,shared,{131072,false}));
    put(127,make(shared,shared,{65536,true}));
    verify();
    put(65,make(shared,shared,{0,false}));
    put(66,make(shared,shared,{65536,false}));
    check(picture.bytes()==lean,"vacant picture extension retained");
    put(1,make({0.,0.,0.},{-0.,0.,0.},{UINT32_MAX,false}));
    auto bad=expected[1];
    bad.codes.edit.y=0x1p-48;
    refuse([&]{picture.put(0,1,bad);});
    verify();
    for(int pass=0;pass<3;++pass){
        for(size_t i=0;i<expected.size();++i)put(i,unique[i]);
        verify();
        // Repeated churn at full occupancy must reuse retired slots.
        const auto held=picture.bytes();
        for(size_t i=0;i<expected.size();++i){
            const auto& q=unique[i];
            put(i,make({.25,.75,.125},{.25,.75,.875},q.selected));
            put(i,q);
        }
        check(picture.bytes()==held,"picture grew with history");
        verify();
    }
    Picture donor(2);
    const V ink{.125,.25,.75};
    donor.putLinear(0,0,{ink,ink},{17,true});
    donor.putLinear(1,0,{ink,ink},{17,false});
    const auto first=donor.display(0,0);
    const auto paid=donor.readCodes;
    const auto other=donor.display(1,0);
    check(first.base==other.base&&first.selected!=other.selected&&paid==1&&
          donor.readCodes==paid,"shared palette transfer repeated");
    std::cout<<"scatterPictureControls display=1 distinct=516 swap=1 shared=1 partial=1 wide=1"
             <<" tagOnly=1 signedZero=1 invalidCodes=1 reuse=1"
             <<" linearOnly=1 invalidLinear=1 checkedRGB=1 playbackRGB=3 auditRGB=5\n";
}
} // namespace room::scatter
