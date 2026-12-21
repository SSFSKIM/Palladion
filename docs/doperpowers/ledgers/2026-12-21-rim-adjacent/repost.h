#pragma once
// Private fixed-view mesh trial, after revise.h. The caller has already
// repaired FilmRun::layers for every possible visibility change.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <vector>

namespace residual {
namespace repost_detail {
using Bits=uint64_t;
using Item=EditIndex::Item;
using Region=Tile::Region;
constexpr int tiles=width/8*((height+7)/8);
static_assert(width%8==0&&siteCount<=65536&&tiles<65536);

// src,dst are insertion points before and after all preceding changes.
// 'had' consumes an old item. A zero replacement produces no item.
struct Edit {
    uint16_t tile,src,dst;
    bool had;
    Bits bits;
};
struct Plan {
    vector<Edit> edits;
    size_t cursor=0;
    int shift=0;
    bool structural=false;
};
struct Bill {
    size_t regions=0,sortTests=0,clipped=0,unique=0,scans=0,posted=0;
    size_t seeks=0,tests=0,masks=0,added=0,removed=0;
    size_t insert=0,erase=0,replace=0,shifted=0,extended=0;
    size_t oldItems=0,newItems=0,before=sizeof(EditIndex),after=sizeof(EditIndex);
    size_t growth=0,growthCopy=0,overlap=0,patchGrowth=0,patchCopy=0;
    size_t sortedCapacity=0,editCapacity=0;
    void print()const{
        const size_t items=insert+replace+erase;
        cout<<"repost regions="<<regions<<" sortTests="<<sortTests<<" clippedBits="<<clipped
            <<" tiles="<<unique<<" scans="<<scans<<" skipped="<<siteCount-scans
            <<" postsRead="<<posted<<" seeks="<<seeks<<" keyTests="<<tests
            <<" maskReads="<<masks<<" addedBits="<<added<<" removedBits="<<removed
            <<" insert="<<insert<<" erase="<<erase<<" replace="<<replace
            <<" shifted="<<shifted<<" extended="<<extended
            <<" itemsBefore="<<oldItems<<" itemsAfter="<<newItems<<'\n';
        // Named payload, not cache lines: only the layer field of a
        // selected FilmRun is needed. Count vector relocation separately.
        cout<<"repostStorage filmRead_B="<<scans*sizeof(FilmRun::layers)
            <<" keyRead_B="<<tests*sizeof(Item::tile)<<" maskRead_B="<<masks*sizeof(Bits)
            <<" listMove_B="<<shifted*sizeof(Item)<<" listWrite_B="<<(replace+insert)*sizeof(Item)
            <<" init_B="<<extended*sizeof(Item)<<" listAllocs="<<growth
            <<" listGrowthCopy_B="<<growthCopy<<" oldIndex_B="<<before<<" newIndex_B="<<after
            <<" sortCopy_B="<<(sortedCapacity?regions*sizeof(Region):0)
            <<" sortCapacity_B="<<sortedCapacity<<" edits_B="<<items*sizeof(Edit)
            <<" editCapacity_B="<<editCapacity<<" editAllocs="<<patchGrowth
            <<" editGrowthCopy_B="<<patchCopy<<" overlapBound_B="<<overlap
            <<" scratchBound_B="<<sizeof(*this)+sizeof(array<Plan,14>)+sizeof(array<Bits,14>)
                                  +sizeof(vector<Region>)+sortedCapacity+editCapacity+overlap<<'\n';
    }
};

// Ordered requests: consume each touched mask at most once. Skip
// long holes by doubling the search window from the last cursor.
inline size_t seek(const vector<Item>& list,size_t lo,int key,Bill& b){
    ++b.seeks;
    const size_t n=list.size();
    auto less=[&](size_t i){++b.tests;return list[i].tile<key;};
    size_t step=1,hi=lo;
    while(hi<n&&less(hi)){
        lo=hi+1;
        hi=std::min(n,hi+step);
        step*=2;
    }
    while(lo<hi){
        const size_t mid=(lo+hi)/2;
        if(less(mid))lo=mid+1;
        else hi=mid;
    }
    return lo;
}

// Each unchanged gap between edits is a contiguous run in both
// versions. Move left runs in forward order, right runs in reverse.
// A left run cannot overwrite a later source; if it overlaps an
// earlier one, that run must also be moving left (destinations are
// ordered and disjoint). Symmetric for right runs. Write new masks
// only after every source has been consumed. No second list or
// repeated shifting of a long suffix on alternating inserts/erases.
inline void install(vector<Item>& v,const Plan& plan,Bill& b){
    const auto& edits=plan.edits;
    if(edits.empty())return;
    const size_t old=v.size(),n=size_t(int(old)+plan.shift);
    if(n>old){v.resize(n);b.extended+=n-old;}
    auto gap=[&](size_t i,bool right){
        const auto& e=edits[i];
        const size_t src=e.src+e.had,dst=e.dst+(e.bits!=0);
        const size_t end=i+1<edits.size()?edits[i+1].src:old;
        if(end==src||src==dst||(dst>src)!=right)return;
        if(right)std::move_backward(v.begin()+src,v.begin()+end,v.begin()+dst+(end-src));
        else std::move(v.begin()+src,v.begin()+end,v.begin()+dst);
        b.shifted+=end-src;
    };
    if(plan.structural){
        for(size_t i=0;i<edits.size();++i)gap(i,false);
        for(size_t i=edits.size();i;--i)gap(i-1,true);
    }
    for(const auto& e:edits)if(e.bits)v[e.dst]={e.tile,e.bits};
    if(n<old)v.resize(n);
}

inline Bill repair(EditIndex& index,const Picture& after,const vector<Region>& repaired){
    curved::insist(after.size()==siteCount,"repost film extent");
    Bill b;
    b.regions=repaired.size();
    array<Plan,14> plans;
    vector<Region> sorted;
    auto earlier=[&](const Region& a,const Region& c){++b.sortTests;return a.tile<c.tile;};
    if(!std::is_sorted(repaired.begin(),repaired.end(),earlier)){
        sorted=repaired;
        b.sortedCapacity=sorted.capacity()*sizeof(Region);
        std::sort(sorted.begin(),sorted.end(),earlier);
    }
    const auto& rows=sorted.empty()?repaired:sorted;
    for(size_t i=0;i<rows.size();){
        const int tile=rows[i].tile;
        curved::insist(tile>=0&&tile<siteCount&&tile%8==0&&(tile/width)%8==0,
                       "repost tile origin");
        Bits touched=0;
        do{touched|=rows[i++].bits;}while(i<rows.size()&&rows[i].tile==tile);
        const int lines=height-tile/width;
        if(lines<8){
            const Bits valid=(Bits{1}<<(8*lines))-1;
            b.clipped+=std::popcount(touched&~valid);
            touched&=valid;
        }
        if(!touched)continue;
        ++b.unique;
        array<Bits,14> now{};
        for(Bits bits=touched;bits;bits&=bits-1){
            const int j=std::countr_zero(bits);
            const auto layers=after[tile+j%8+width*(j/8)].layers;
            curved::insist(!(layers&~0x3ffeu),"repost invalid draw");
            ++b.scans;
            for(unsigned m=layers;m;m&=m-1){
                now[std::countr_zero(m)]|=Bits{1}<<j;
                ++b.posted;
            }
        }
        // Absence in the new layers is a possible removal, even if
        // every new layer at this site is zero. Probe all draw lists.
        for(int id=1;id<=13;++id){
            auto& p=plans[id];
            const auto& v=index.list[id];
            const size_t at=seek(v,p.cursor,tile,b);
            const bool had=at<v.size()&&(++b.tests,v[at].tile==tile);
            p.cursor=at+had;
            if(!had&&!now[id])continue;
            b.masks+=had;
            const Bits old=had?v[at].bits:0;
            // A repair replaces memberships, not whole tiles. Keep
            // untouched neighbours even on a tile becoming mostly sky.
            const Bits next=(old&~touched)|now[id];
            if(next==old)continue;
            b.added+=std::popcount(next&~old);
            b.removed+=std::popcount(old&~next);
            const auto dest=int(at)+p.shift;
            if(!had){++p.shift;++b.insert;p.structural=true;}
            else if(!next){--p.shift;++b.erase;p.structural=true;}
            else ++b.replace;
            if(p.edits.size()==p.edits.capacity()){
                const auto bytes=p.edits.size()*sizeof(Edit);
                ++b.patchGrowth;b.patchCopy+=bytes;b.overlap=std::max(b.overlap,bytes);
            }
            p.edits.push_back({uint16_t(tile),uint16_t(at),uint16_t(dest),had,next});
        }
    }

    // Allocate before changing any list contents. Preserve the cold scan
    // count and update the membership count, not a cumulative write bill.
    for(int id=1;id<=13;++id){
        const auto& plan=plans[id];
        b.editCapacity+=plan.edits.capacity()*sizeof(Edit);
        auto& v=index.list[id];
        b.before+=v.capacity()*sizeof(Item);
        b.oldItems+=v.size();
        const auto n=size_t(int(v.size())+plan.shift);
        curved::insist(n<=tiles,"repost length");
        if(n>v.capacity()){
            const auto bytes=v.capacity()*sizeof(Item);
            b.overlap=std::max(b.overlap,bytes);
            b.growthCopy+=v.size()*sizeof(Item);
            ++b.growth;
            v.reserve(n);
        }
        b.newItems+=n;
        b.after+=v.capacity()*sizeof(Item);
    }
    for(int id=1;id<=13;++id)install(index.list[id],plans[id],b);
    index.posted+=long(b.added)-long(b.removed);
    return b;
}
} // namespace repost_detail

inline void repost(EditIndex& index,const Picture& after,const vector<Tile::Region>& repaired){
    repost_detail::repair(index,after,repaired).print();
}

// The expected side is the complete cold constructor. Touch both
// ends of a list, preserve disjoint bits in an edited tile, erase
// stale masks and expose a lower pane with no opening-label change.
inline void repostControls(){
    using Bits=uint64_t;
    Picture film(siteCount);
    auto set=[&](int x,int y,unsigned bits){film[site({x,y})].layers=uint16_t(bits);};
    constexpr unsigned sphere=1u<<5,pane=1u<<12,front=1u<<13;
    for(int x:{0,16,24,40,56,72,88,96})set(x,0,sphere);
    set(1,0,pane|front);
    set(7,7,pane|front);
    set(319,179,sphere);
    EditIndex index(film);
    auto check=[&]{
        const EditIndex cold(film);
        curved::insist(index.scans==cold.scans&&index.posted==cold.posted,"repost membership census");
        for(int k=0;k<=13;++k){
            const auto& a=index.list[k];
            const auto& b=cold.list[k];
            curved::insist(a.size()==b.size(),"repost tile count");
            for(size_t i=0;i<a.size();++i)
                curved::insist(a[i].tile==b[i].tile&&a[i].bits==b[i].bits,"repost list mismatch");
        }
    };
    auto apply=[&](const vector<Tile::Region>& touched){
        repost_detail::repair(index,film,touched);
        check();
    };
    apply({});
    set(0,0,0);set(1,0,front);
    set(24,0,0);set(32,0,sphere);set(48,0,sphere);set(64,0,sphere);
    set(96,0,0);set(319,179,pane|front);
    const int last=site({312,176});
    const vector<Tile::Region> first{{last,~Bits{0}},{24,1},{32,1},{0,1},{64,1},
                                     {48,1},{0,3},{96,1},{0,0}};
    apply(first);
    // Include a valid but out-of-scope word. An opportunistic whole
    // tile refresh or dense rebuild would contaminate the index here.
    set(7,7,sphere);
    const auto same=repost_detail::repair(index,film,first);
    set(7,7,pane|front);
    curved::insist(same.scans==39&&!same.added&&!same.removed,"repost footprint");
    check();
    set(7,7,0);set(319,179,0);set(1,0,sphere|front);
    apply({{0,(Bits{1}<<63)|2},{last,Bits{1}<<31}});
    for(int x=0;x<128;x+=8)set(x,0,pane);
    vector<Tile::Region> wide;
    for(int x=0;x<128;x+=8)wide.push_back({x,1});
    apply(wide);
    for(int x=0;x<128;x+=8)set(x,0,0);
    apply(wide);
    cout<<"repostControls mixedShift=1 overlap=1 erase=1 hidden=1 grow=1 clipped=1 chain=1\n";
}
} // namespace residual
