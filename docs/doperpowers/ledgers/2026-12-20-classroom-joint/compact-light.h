#pragma once
// Private CPU probe. Include after revision-check.h. Only completed
// display-linear endpoints and tagged picks survive, not shutter history.
#include <bit>

namespace room::revision {
class LightStore {
    // 32 sites, two endpoints/site, two RGBs/endpoint. Each palette is
    // independently mutable, with at most 128 exact RGB entries. Repeated
    // paint and unchanged coral share slots; no global donor chain.
    static constexpr uint8_t empty=255;
    struct Block {
        vector<V> palette;
        array<uint8_t,128> index;
        array<uint32_t,64> ids{};
        uint64_t screen=0;
        Block(){index.fill(empty);}
    };
    size_t sites;
    vector<Block> blocks;
    size_t writes=0,changes=0,probes=0,indexTests=0,relinks=0;
    size_t moved=0,peakOld=0;
    mutable size_t reads=0,pickReads=0;

    size_t address(size_t site,int f)const{
        check(site<sites&&(f==0||f==1),"bad light address");
        return 2*site+size_t(f);
    }
    static Pick tag(const Block& b,size_t k){
        check(b.index[2*k]!=empty,"missing light endpoint");
        return {b.ids[k],bool((b.screen>>k)&1)};
    }
    static ink::Value encode(const ink::Value& v){
        return {ink::transfer_detail::codes(v.base),ink::transfer_detail::codes(v.edit)};
    }

    // Clear one reference. If it was the last, fill the hole with the
    // tail colour. Relink *all* users, including the other endpoint.
    void drop(Block& b,size_t slot){
        auto old=std::exchange(b.index[slot],empty);
        for(auto i:b.index){
            ++indexTests;
            if(i==old)return;
        }
        size_t tail=b.palette.size()-1;
        if(old!=tail){
            b.palette[old]=b.palette[tail];++moved;
            for(auto& i:b.index){
                ++indexTests;
                if(i==tail){i=old;++relinks;}
            }
        }
        b.palette.pop_back();
    }
    uint8_t intern(Block& b,V v){
        auto& p=b.palette;
        for(size_t i=0;i<p.size();++i){
            ++probes;
            if(same(p[i],v))return uint8_t(i);
        }
        check(p.size()<128,"light palette overflow");
        // Grow in eight-RGB increments to bound unused capacity; price
        // relocation as well as the old allocation live during growth.
        if(p.size()==p.capacity()){
            moved+=p.size();
            peakOld=std::max(peakOld,p.capacity()*sizeof(V));
            p.reserve(p.size()+8);
        }
        p.push_back(v);
        return uint8_t(p.size()-1);
    }

public:
    explicit LightStore(size_t n):sites(n),blocks(n/32+(n%32!=0)){}
    void put(size_t site,int f,const Frame& frame){
        size_t a=address(site,f),k=a%64;
        auto& b=blocks[a/64];
        const auto& v=frame.linear;
        // Runs::finish has no other input to the final encoding. Check
        // against the actual continuous codes *before* discarding them.
        check(same(encode(v),frame.codes),"light codes not recoverable");
        ++writes;
        uint64_t bit=uint64_t(1)<<k;
        b.ids[k]=frame.selected.id;
        b.screen=frame.selected.screen?b.screen|bit:b.screen&~bit;
        size_t s=2*k;
        if(b.index[s]!=empty){
            if(same(b.palette[b.index[s]],v.base)&&same(b.palette[b.index[s+1]],v.edit))return;
            ++changes;
            drop(b,s);
            drop(b,s+1);
        }
        b.index[s]=intern(b,v.base);
        b.index[s+1]=same(v.base,v.edit)?b.index[s]:intern(b,v.edit);
    }
    Pick selected(size_t site,int f)const{
        auto a=address(site,f);
        ++pickReads;
        return tag(blocks[a/64],a%64);
    }
    Frame get(size_t site,int f)const{
        size_t a=address(site,f),k=a%64;
        const auto& b=blocks[a/64];
        auto pick=tag(b,k);
        ink::Value v{b.palette.at(b.index[2*k]),b.palette.at(b.index[2*k+1])};
        ++reads;
        return {encode(v),v,pick};
    }
    size_t bytes()const{
        size_t n=sizeof(*this)+blocks.capacity()*sizeof(Block);
        for(auto& b:blocks)n+=b.palette.capacity()*sizeof(V);
        return n;
    }
    void print(const char* label)const{
        size_t entries=0,capacity=0,distinct=0,present=0;
        for(auto& b:blocks){
            entries+=b.palette.size();
            capacity+=b.palette.capacity();
            for(size_t i=0;i<128;i+=2){
                present+=b.index[i]!=empty;
                distinct+=b.index[i]!=b.index[i+1];
            }
        }
        cout<<"compactLight "<<label<<" sites="<<sites<<" endpoints="<<present
            <<" coralDistinct="<<distinct<<" paletteRGB="<<entries<<" capacityRGB="<<capacity
            <<" blocks="<<blocks.size()<<" fixedBytes="<<sizeof(*this)+blocks.capacity()*sizeof(Block)
            <<" paletteBytes="<<capacity*sizeof(V)<<" totalBytes="<<bytes()
            <<" rawFrameBytes="<<2*sites*sizeof(Frame)<<" extraOldPeakBytes="<<peakOld
            <<" cumulativeWrites="<<writes<<" changedLinear="<<changes
            <<" paletteProbes="<<probes<<" slotTests="<<indexTests<<" relinks="<<relinks
            <<" movedRGB="<<moved<<" checkEncodesRGB="<<2*writes
            <<" readEncodesRGB="<<2*reads<<" pickOnlyReads="<<pickReads<<'\n';
    }
};

inline void lightControls(){
    // 128 simultaneous distinct colours, a partial last block, same-ID
    // namespace change, collapse and re-split across a deep-copy snapshot.
    LightStore s(33);
    auto make=[](int k){
        double x=(k+1)/128.;
        ink::Value v{{x,.2,.6},{x,.2,.7}};
        return Frame{{ink::transfer_detail::codes(v.base),ink::transfer_detail::codes(v.edit)},
                     v,{uint32_t(7),false}};
    };
    auto expect=[](const LightStore& store,int k,const Frame& want){
        auto got=store.get(k/2,k%2);
        check(same(got.linear,want.linear)&&same(got.codes,want.codes)&&got.selected==want.selected&&
              store.selected(k/2,k%2)==want.selected,"light roundtrip");
    };
    for(int k=0;k<66;++k)s.put(k/2,k%2,make(k));
    auto b=s;
    Frame repeated=make(63);
    repeated.linear.edit=repeated.linear.base;
    repeated.codes.edit=repeated.codes.base;
    repeated.selected.screen=true;
    s.put(0,0,repeated);
    s.put(31,1,repeated);
    s.put(32,0,Frame{{},{},{UINT32_MAX,true}});
    for(int k=0;k<66;++k){
        expect(b,k,make(k));
        if(k!=64)expect(s,k,k==0||k==63?repeated:make(k));
    }
    expect(s,64,Frame{{},{},{UINT32_MAX,true}});
    repeated.selected.screen=false;
    s.put(31,1,repeated); // identical linear pair, only the tag changes
    expect(s,63,repeated);
    Frame zeros{};
    zeros.linear.edit.x=-0.;
    zeros.codes.edit=ink::transfer_detail::codes(zeros.linear.edit);
    s.put(0,0,zeros);
    expect(s,0,zeros);
    expect(s,63,repeated);
    auto bad=zeros;
    bad.codes.base.x=0x1p-48; // same rounded byte is insufficient
    bool rejected=false;
    try{s.put(0,0,bad);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"accepted unrecoverable continuous light");
    expect(s,0,zeros);
    cout<<"lightControls fullPalette=128 copy=1 namespace=1 signedZero=1 badCodesRejected=1\n";
}
} // namespace room::revision
