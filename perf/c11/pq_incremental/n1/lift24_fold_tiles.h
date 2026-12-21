#pragma once
// Packet-independent part of the private, in-process parked receiver.
// Only changed pilot lanes and label assignments are accumulated. A
// selected final tile is replaced, not added to its preceding correction.
#include "lift24_live.h"
#include <array>
#include <bitset>
#include <cstdlib>
#include <malloc.h>
#include <memory>
#include <span>

namespace pqlift::transit {
struct FoldRGB {U pos; std::array<Byte,3> delta;};
struct FoldLabel {U pos,n,owner;};

namespace fold_detail {
using RGB=std::array<Byte,3>;
using H=uint16_t;
using Mask=std::array<uint64_t,4>;
using Set=std::bitset<tileCount>;
using Colours=std::span<const FoldRGB>;
using Runs=std::span<const FoldLabel>;
constexpr size_t MiB=1u<<20,retain=24*MiB,operation=48*MiB;
constexpr U pixels=1920*1080;
static_assert(sizeof(RGB)==3&&sizeof(Mask)==32&&tileCount*256==pixels);

inline U id(U pos){return (pos/1920/4)*30+pos%1920/64;}
inline U lane(U pos){return (pos/1920%4)*64+pos%64;}
inline U absolute(U t,U i){return (t/30*4+i/64)*1920+t%30*64+i%64;}
inline void add(Byte* dst,const RGB& delta){
    for(U c=0;c<3;++c)dst[c]=Byte(dst[c]+delta[c]);
}
inline bool test(const Mask& m,U i){return (m[i/64]>>(i%64))&1;}
inline void mark(Mask& m,U i){m[i/64]|=uint64_t(1)<<(i%64);}
inline U count(const Mask& m){
    U n=0;
    for(auto w:m)n+=std::popcount(w);
    return n;
}
inline void visit(const Mask& m,auto fn){
    for(U j=0;j<4;++j)
        for(auto w=m[j];w;w&=w-1)fn(64*j+std::countr_zero(w));
}
struct Colour {
    std::array<RGB,256> values{};
    Mask incoming{};
};
struct Owners {
    std::array<U,256> values{};
    Mask assigned{};
    void put(U i,U value){mark(assigned,i);values[i]=value;}
};

// A null page has no assignments. The three uint16 fields of a nonempty
// page are extent, RGB count and label code. Scalar reads use memcpy
// because offsets are not aligned. These pages never cross the wire.
struct Free {void operator()(Byte* p)const noexcept{std::free(p);}};
using Page=std::unique_ptr<Byte,Free>;
inline size_t heap(const Page& p){return p?malloc_usable_size(p.get()):0;}
inline size_t extent(const Page& p){
    H n=0;
    if(p)std::memcpy(&n,p.get(),sizeof(n));
    return n;
}
constexpr H runsFlag=0x8000;
constexpr size_t maxPage=6+2*sizeof(Mask)+256*(sizeof(RGB)+sizeof(U));

struct Buffer {
    std::array<Byte,maxPage> data;
    size_t size=0,runVisits=0;
    template<class T> void put(const T& v){
        require(size+sizeof(T)<=data.size(),"fold page overflow");
        std::memcpy(data.data()+size,&v,sizeof(T));
        size+=sizeof(T);
    }
    void putValues(const Mask& m,U n,const auto& values){
        if(n>sizeof(Mask))put(m);
        visit(m,[&](U i){
            if(n<=sizeof(Mask))put(Byte(i));
            put(values[i]);
        });
    }
    Page pack(const Colour& rgb,const Owners* ids){
        runVisits=0;
        Mask active{};
        for(U i=0;i<256;++i)if(rgb.values[i]!=RGB{})mark(active,i);
        const U n=count(active),labels=ids?count(ids->assigned):0;
        if(!n&&!labels)return {};
        // Compare the exact cost of constant runs against masked
        // literals, so even adversarial labels fit the pixel bound.
        auto eachRun=[&](auto fn){
            runVisits+=256;
            for(U i=0;i<256;){
                if(!test(ids->assigned,i)){++i;continue;}
                const U begin=i++,value=ids->values[begin];
                while(i<256&&test(ids->assigned,i)&&ids->values[i]==value)++i;
                fn(Byte(begin),Byte(i-begin-1),value);
            }
        };
        U runs=0;
        if(labels)eachRun([&](Byte,Byte,U){++runs;});
        const bool compressed=6*runs<4*labels+std::min<size_t>(labels,sizeof(Mask));
        size=0;
        put(H(0));put(H(n));put(H(compressed?(runsFlag|runs):labels));
        putValues(active,n,rgb.values);
        if(compressed)eachRun([&](Byte begin,Byte len,U value){put(begin);put(len);put(value);});
        else if(labels)putValues(ids->assigned,labels,ids->values);
        const H len=H(size);
        std::memcpy(data.data(),&len,sizeof(len));
        Page p(static_cast<Byte*>(std::malloc(size)));
        if(!p)throw std::bad_alloc();
        require(heap(p)>=size,"fold allocation extent");
        std::memcpy(p.get(),data.data(),size);
        return p;
    }
};

struct Cursor {
    d::View data;
    template<class T> T get(){
        require(data.size()>=sizeof(T),"truncated fold page");
        T v;
        std::memcpy(&v,data.data(),sizeof(T));
        data=data.subspan(sizeof(T));
        return v;
    }
    template<class T> void values(U n,auto fn){
        require(n<=256,"fold payload count");
        if(n>sizeof(Mask)){
            const auto mask=get<Mask>();
            require(count(mask)==n,"fold population");
            visit(mask,[&](U i){fn(i,get<T>());});
        }else for(U j=0;j<n;++j){
            const U i=get<Byte>();
            fn(i,get<T>());
        }
    }
};
inline void read(const Page& p,auto colour,auto label){
    if(!p)return;
    const size_t n=extent(p);
    require(n>=6&&n<=maxPage&&n<=heap(p),"invalid fold page");
    Cursor in{{p.get()+2,n-2}};
    const H nc=in.get<H>(),ni=in.get<H>();
    in.values<RGB>(nc,colour);
    if(ni&runsFlag){
        for(U j=0;j<U(ni&~runsFlag);++j){
            const U first=in.get<Byte>(),end=first+in.get<Byte>()+1;
            const U owner=in.get<U>();
            require(end<=256,"invalid fold run");
            for(U i=first;i<end;++i)label(i,owner);
        }
    }else in.values<U>(ni,label);
    require(in.data.empty(),"extra fold words");
}

struct Batch {
    std::array<H,tileCount> rank{};
    std::array<H,tileCount> ids;
    Set selected;
    size_t n=0;
    void include(U t){
        if(!rank[t]){
            ids[n]=H(t);
            rank[t]=H(++n);
            selected.set(t);
        }
    }
    size_t index(U t)const{
        require(rank[t],"fold correction outside selector");
        return rank[t]-1;
    }
};

struct Work {
    size_t oldRead=0,staged=0,written=0,removed=0,released=0,labels=0,allocs=0;
    size_t oldPages=0,colourVisits=0,ownerVisits=0,runVisits=0;
};

} // namespace fold_detail

class FoldTiles {
    using Page=fold_detail::Page;
    using Table=std::array<Page,tileCount>;
    Table pilot{},correction{};
    fold_detail::Set pending;
    size_t allocated=0,used=0;
    mutable size_t peak=0;
    bool waiting=false,ready=false;
    bool log;
    void change(bool final,Tiles selected,fold_detail::Colours rgb,fold_detail::Runs labels){
        using namespace fold_detail;
        require((final?(waiting||!ready):!waiting)&&rgb.size()<=pixels,"fold phase");
        Batch batch;
        Work work;
        if(final){
            U next=0;
            for(U t:selected){
                require(t>=next&&t<tileCount,"fold selector order");
                next=t+1;
                batch.selected.set(t);
            }
            require((pending&~batch.selected).none(),"fold selector omits preview");
            // A selector-only tile needs no staging buffer. Its old
            // page will simply be dropped at commit, not decoded.
            for(const auto& x:rgb){
                require(x.pos<pixels&&batch.selected.test(id(x.pos)),"fold correction outside selector");
                batch.include(id(x.pos));
            }
        }else{
            for(const auto& x:rgb){
                require(x.pos<pixels,"fold pilot position");
                batch.include(id(x.pos));
            }
            U next=0;
            for(const auto& x:labels){
                require(x.pos>=next&&x.pos<pixels&&x.n&&x.n<=1920-x.pos%1920,"fold label span");
                next=x.pos+x.n;
                for(U t=id(x.pos);t<=id(next-1);++t)batch.include(t);
                work.labels+=x.n;
            }
            require(batch.n<=owners::maxTiles,"fold preview extent");
        }

        auto& table=final?correction:pilot;
        const size_t old=bytes();
        std::vector<Colour> paint(batch.n);
        std::vector<Owners> words(final?0:batch.n);
        std::vector<Page> staged(batch.n);
        Buffer buffer;
        const size_t scratch=sizeof(batch)+sizeof(work)+sizeof(buffer)+
            sizeof(paint)+paint.capacity()*sizeof(Colour)+sizeof(words)+words.capacity()*sizeof(Owners)+
            sizeof(staged)+staged.capacity()*sizeof(Page)+sizeof(Cursor)+sizeof(Mask);
        require(old+scratch<=operation,"fold staging budget");
        // Preview deltas compose modulo 256. Labels aren't deltas: even
        // zero is a real assignment. Finals deliberately start blank for
        // every selected tile, including tiles with no incoming changes.
        const size_t replaced=final?selected.size():batch.n;
        auto address=[&](size_t k)->U{return final?selected[k]:batch.ids[k];};
        for(size_t k=0;k<replaced;++k){
            const auto& page=table[address(k)];
            work.released+=heap(page);
            const auto n=extent(page);
            work.removed+=n;
            work.oldPages+=bool(page);
            if(!final){
                work.oldRead+=n;
                read(page,[&](U i,RGB v){paint[k].values[i]=v;++work.colourVisits;},
                          [&](U i,U v){words[k].put(i,v);++work.ownerVisits;});
            }
        }
        for(const auto& x:rgb){
            require(x.pos<pixels,"fold colour position");
            auto& tile=paint[batch.index(id(x.pos))];
            const U i=lane(x.pos);
            require(!test(tile.incoming,i),"duplicate folded RGB");
            mark(tile.incoming,i);
            add(tile.values[i].data(),x.delta);
        }
        for(const auto& x:labels)for(U p=x.pos;p<x.pos+x.n;++p)
            words[batch.index(id(p))].put(lane(p),x.owner);

        for(size_t k=0;k<batch.n;++k){
            staged[k]=buffer.pack(paint[k],final?nullptr:&words[k]);
            if(!final)work.runVisits+=buffer.runVisits;
            work.staged+=heap(staged[k]);
            work.written+=extent(staged[k]);
            work.allocs+=bool(staged[k]);
            require(old+scratch+work.staged<=operation,"fold transaction cap");
        }
        require(old+work.staged-work.released<=retain,"fold retention cap");
        // No partially replaced tile set is visible after any refusal.
        for(size_t k=0;k<replaced;++k){
            const U t=address(k);
            if(const auto r=batch.rank[t])table[t].swap(staged[r-1]);
            else table[t].reset();
        }
        allocated=allocated+work.staged-work.released;
        used=used+work.written-work.removed;
        peak=old+scratch+work.staged;
        if(final){pending.reset();ready=true;}
        else pending=batch.selected;
        waiting=!final;
        if(log)std::cout<<"liftFoldTiles phase="<<(final?"finish":"preview")
            <<" tiles="<<replaced<<" staged_tiles="<<batch.n<<" rgb="<<rgb.size()<<" spans="<<labels.size()
            <<" owner_writes="<<work.labels<<" selector_B="<<selected.size_bytes()
            <<" selector_scans="<<(final?3:0)<<" event_B="<<rgb.size_bytes()+labels.size_bytes()
            <<" input_scans=2 old_page_read_B="<<work.oldRead
            <<" old_extent_read_B="<<sizeof(H)*work.oldPages
            <<" old_colours="<<work.colourVisits<<" old_owners="<<work.ownerVisits
            <<" pack_rgb_lanes="<<256*batch.n<<" pack_owner_lanes="<<work.runVisits
            <<" page_write_B="<<work.written<<" erased_payload_B="<<work.removed
            <<" allocations="<<work.allocs<<" staged_heap_B="<<work.staged
            <<" released_heap_B="<<work.released<<" prior_B="<<old
            <<" payload_B="<<used<<" heap_B="<<allocated<<" directory_B="<<sizeof(*this)
            <<" retained_B="<<bytes()<<" scratch_B="<<scratch<<" phase_peak_B="<<peak<<'\n';
    }
public:
    explicit FoldTiles(bool logging=true):log(logging){}
    size_t bytes()const{return sizeof(*this)+allocated;}
    size_t peakBytes()const{return peak?peak:bytes();}
    size_t payloadBytes()const{return used;}
    void preview(fold_detail::Colours rgb,fold_detail::Runs labels){
        change(false,{},rgb,labels);
    }
    void finish(Tiles selected,fold_detail::Colours rgb){
        change(true,selected,rgb,{});
    }

    // Audit/seek only. The caller supplies freshly decoded absolute low
    // and owners. An empty high means the caller wants the preview only.
    void apply(Viewer& v)const{
        using namespace fold_detail;
        const bool final=!v.high.pixels.empty();
        require(v.low.pixels.size()==3*pixels&&v.ids.size()==pixels&&
                (!final||v.high.pixels.size()==3*pixels),"fold viewer extent");
        size_t pages=0,input=0,low=0,ids=0,high=0;
        for(U t=0;t<tileCount;++t)if(pilot[t]){
            ++pages;input+=extent(pilot[t]);
            read(pilot[t],[&](U i,RGB value){
                add(v.low.pixels.data()+3*absolute(t,i),value);++low;
            },[&](U i,U owner){v.ids[absolute(t,i)]=owner;++ids;});
        }
        if(final){
            std::memcpy(v.high.pixels.data(),v.low.pixels.data(),3*pixels);
            for(U t=0;t<tileCount;++t)if(correction[t]){
                ++pages;input+=extent(correction[t]);
                read(correction[t],[&](U i,RGB value){
                    add(v.high.pixels.data()+3*absolute(t,i),value);++high;
                },[](U,U){throw std::logic_error("label in final page");});
            }
        }
        peak=bytes()+sizeof(Cursor)+sizeof(Mask);
        if(log)std::cout<<"liftFoldTiles phase=inspect final="<<final
            <<" page_probes="<<(1+final)*tileCount<<" pages="<<pages<<" page_read_B="<<input
            <<" low_add="<<low<<" high_add="<<high<<" ids="<<ids
            <<" rgb_read_write_each_B="<<3*(low+high)<<" label_write_B="<<sizeof(U)*ids
            <<" low_copy_B="<<(final?3*pixels:0)<<" retained_B="<<bytes()
            <<" phase_peak_B="<<peak<<'\n';
    }
};

// No packets or producer images in these controls. The cold base is
// nonzero, so dropping a clear cannot look like an unchanged location.
inline void foldTileControls(){
    FoldTiles store(false);
    Viewer v;
    constexpr U last=1920*1080-1;
    auto restore=[&](bool final){
        v.low.pixels.assign(3*g.count(),250);
        v.ids.assign(g.count(),13);
        if(final)v.high.pixels.assign(3*g.count(),99);
        else v.high.pixels.clear();
        store.apply(v);
    };
    auto refused=[](auto run){
        try{run();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid folded patch accepted");
    };
    const std::array<U,3> all{0,1,8099};
    const std::array<U,2> pair{0,1};
    const std::array<FoldRGB,2> seed{{{last,{1,2,3}},{63,{11,0,0}}}};
    const std::array<FoldRGB,2> edit{{{64,{0,128,255}},{63,{9,10,11}}}};
    const std::array<FoldLabel,2> labels{{{63,2,0},{last,1,UINT32_MAX}}};
    restore(false);
    require(v.high.pixels.empty()&&v.low.pixels[0]==250&&v.ids.back()==13,"default fold");
    store.finish(all,seed);
    restore(true);
    require(v.high.pixels[3*63]==5&&v.high.pixels.back()==253,"cold fold correction");
    store.preview(edit,labels);
    restore(false);
    require(v.ids[62]==13&&!v.ids[63]&&!v.ids[64]&&v.ids[65]==13&&v.ids.back()==UINT32_MAX&&
            v.low.pixels[3*63]==3&&v.low.pixels[3*64+1]==122,"folded preview bits");
    const size_t before=store.bytes();
    refused([&]{store.finish(pair,{});}); // label-only tile omitted
    require(before==store.bytes(),"partial selector mutation");
    store.finish(all,{});
    restore(true);
    require(v.low.pixels==v.high.pixels,"old final survived selector wipe");
    const std::array<FoldRGB,2> undo{{{63,{247,246,245}},{64,{0,128,1}}}};
    store.preview(undo,{});
    refused([&]{store.finish(pair,seed);}); // last correction escapes
    refused([&]{store.finish(std::array<U,2>{0,0},{});});
    store.finish(pair,std::span(seed).last(1));
    restore(true);
    require(v.low.pixels[3*63]==250&&v.low.pixels[3*64+1]==250&&
            v.high.pixels[3*63]==5&&v.high.pixels.back()==250&&!v.ids[64],"folded inverse");

    // All 256 addresses, fragmented labels, repeated selector with
    // no RGB replacement, and preservation beyond it. No patch chain.
    const std::array<U,1> one{30};
    std::array<FoldRGB,256> dense;
    std::array<FoldLabel,256> owners;
    for(U i=0;i<256;++i){
        const U p=(4+i/64)*1920+i%64;
        dense[255-i]={p,{Byte(i),1,0}};
        owners[i]={p,1,i};
    }
    auto duplicate=dense;
    duplicate.back()=duplicate.front();
    refused([&]{store.preview(duplicate,{});});
    size_t held=0;
    for(int n=1;n<=3;++n){
        store.preview(dense,owners);
        store.finish(one,{});
        restore(true);
        for(U i=0;i<256;++i){
            const U p=(4+i/64)*1920+i%64;
            require(v.ids[p]==i&&v.low.pixels[3*p]==Byte(250+n*i)&&
                    v.high.pixels[3*p+1]==Byte(250+n),"dense tile wrong");
        }
        require(v.high.pixels[3*63]==5&&v.ids.back()==UINT32_MAX,"unselected tile lost");
        if(!held)held=store.payloadBytes();
        require(store.payloadBytes()==held,"repeated edits grew history");
    }
    store.preview({},{});
    store.finish({},{});
    require(store.payloadBytes()==held,"empty patch grew history");
    std::array<FoldLabel,4> solid;
    for(U i=0;i<4;++i)solid[i]={(4+i)*1920,64,UINT32_MAX};
    store.preview({},solid);
    store.finish(one,{});
    const std::array<FoldLabel,1> clear{{{5*1920+19,1,0}}};
    store.preview({},clear);
    store.finish(one,{});
    restore(true);
    require(v.ids[4*1920]==UINT32_MAX&&!v.ids[5*1920+19]&&v.ids[7*1920+63]==UINT32_MAX,
            "folded label run split");
    std::cout<<"liftFoldTileControls cross_tile=1 modular=1 zero=1 selector=1 outside=1"
             <<" erase=1 inverse=1 dense=1 duplicate=1 repeat=1 empty=1 run_split=1\n";
}
} // namespace pqlift::transit
