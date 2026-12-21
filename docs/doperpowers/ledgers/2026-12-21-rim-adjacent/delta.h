#pragma once
// After revise.h. Fixed mesh fixture; one ordered update to a known prior
// viewer. Compare literal payloads, not codec, transport or timing costs.
namespace residual::delta_detail {
using curved::insist;
using Bits=uint64_t;
using Word=array<uint8_t,4>; // RGB8, opening (sky=0, draws 1..13)
using Viewer=vector<Word>;
using Bytes=vector<uint8_t>;
static_assert(width==320&&height==180);
constexpr int across=width/8,tiles=across*((height+7)/8);
static_assert(tiles<=1024);

inline Word display(const FilmRun& f){
    auto byte=[](double x){
        const double r=floor(x+.5);
        insist(r>=0&&r<=255,"delta invalid film code");
        return uint8_t(r);
    };
    insist(f.opening>=0&&f.opening<=13,"delta invalid opening");
    const auto c=f.exposure.code();
    return {byte(c.x),byte(c.y),byte(c.z),uint8_t(f.opening)};
}
inline int offset(int j){return j%8+width*(j/8);}
inline Bits visible(int y){
    return y+8<=height?~Bits{0}:(Bits{1}<<(8*(height-y)))-1;
}
inline void lanes(Bits bits,auto visit){
    for(;bits;bits&=bits-1)visit(std::countr_zero(bits));
}

// Little-endian tile count, then per tile a 10-bit raster index, two
// 2-bit plane modes (0 absent, 1 full, 2 masked), two reserved zero
// bits. RGB first, opening second: optional u64 mask then absolute
// values in increasing bit order. No external address or mask list.
enum Mode {Full,Planes,Sparse,Mixed};
struct Packet {
    Bytes data{0,0};
    size_t requested=0,changed=0,rgb=0,ids=0,both=0,clears=0;
    size_t records=0,masks=0,rgbWrites=0,idWrites=0,fillReads=0;
    void put(Bits value,int n){
        for(int k=0;k<n;++k)data.push_back(uint8_t(value>>(8*k)));
    }
    size_t overhead()const{return 2+2*records+8*masks;}
    void seal(){
        data[0]=uint8_t(records);data[1]=uint8_t(records>>8);
        insist(data.size()==overhead()+3*rgbWrites+idWrites,"delta payload accounting");
    }
};
inline Packet pack(Mode mode,const vector<Tile::Region>& work,auto old,auto fresh){
    Packet p;
    int prev=-1;
    for(auto [base,bits]:work){
        const int x=base%width,y=base/width;
        insist(base>prev&&base<siteCount&&x%8==0&&y%8==0,"delta tile order or origin");
        prev=base;
        const Bits valid=visible(y);
        bits&=valid; // Tile::fixed clips requests at the bottom edge.
        if(!bits)continue;
        p.requested+=std::popcount(bits);
        array<Word,64> row;
        Bits rgb=0,id=0;
        lanes(bits,[&](int j){
            const int i=base+offset(j);
            const Word a=old(i),b=fresh(i);
            row[j]=b;
            if(a[0]!=b[0]||a[1]!=b[1]||a[2]!=b[2])rgb|=Bits{1}<<j;
            if(a[3]!=b[3]){id|=Bits{1}<<j;p.clears+=b[3]==0;}
        });
        p.changed+=std::popcount(rgb|id);
        p.rgb+=std::popcount(rgb);p.ids+=std::popcount(id);p.both+=std::popcount(rgb&id);
        auto choose=[&](Bits mask,int stride){
            if(mode==Full)return 1; // every requested tile, both planes
            if(!mask)return 0;
            if(mode==Planes)return 1; // only planes with a change
            if(mode==Sparse)return 2;
            return stride*std::popcount(valid&~mask)>8?2:1;
        };
        const int color=choose(rgb,3),tag=choose(id,1);
        if(!color&&!tag)continue;
        // No after sample outside the repair set, even for full planes.
        if(color==1||tag==1)lanes(valid&~bits,[&](int j){
            row[j]=old(base+offset(j));++p.fillReads;
        });
        ++p.records;
        p.put((y/8*across+x/8)|(color<<10)|(tag<<12),2);
        auto plane=[&](int kind,Bits mask,int start,int n,size_t& writes){
            if(!kind)return;
            if(kind==2){p.put(mask,8);++p.masks;}
            else mask=valid;
            lanes(mask,[&](int j){
                for(int k=start;k<start+n;++k)p.data.push_back(row[j][k]);
                ++writes;
            });
        };
        plane(color,rgb,0,3,p.rgbWrites);
        plane(tag,id,3,1,p.idWrites);
    }
    p.seal();
    return p;
}

// Only the prior viewer and serialized bytes are available here.
inline void applyPayload(const Bytes& data,Viewer& v){
    size_t pos=0;
    auto read=[&](int n){
        Bits value=0;
        for(int k=0;k<n;++k)value|=Bits{data.at(pos++)}<<(8*k);
        return value;
    };
    const int count=int(read(2));
    insist(count<=tiles&&v.size()==siteCount,"delta viewer shape");
    int prev=-1;
    for(int t=0;t<count;++t){
        const int header=int(read(2)),tile=header&1023;
        insist(tile>prev&&tile<tiles&&header<16384&&header>=1024,"delta record");
        prev=tile;
        const int x=8*(tile%across),y=8*(tile/across);
        const Bits valid=visible(y);
        auto plane=[&](int kind,int start,int n){
            if(!kind)return;
            const Bits mask=kind==1?valid:read(8);
            insist(kind<=2&&mask&&!(mask&~valid),"delta mask");
            lanes(mask,[&](int j){
                auto& pixel=v.at((y+j/8)*width+x+j%8);
                for(int k=start;k<start+n;++k)pixel[k]=data.at(pos++);
                insist(pixel[3]<=13,"delta opening range");
            });
        };
        plane((header>>10)&3,0,3);
        plane((header>>12)&3,3,1);
    }
    insist(pos==data.size(),"delta surplus bytes");
}

inline void controls(){
    // Bottom-right bit 63 of the first tile's mask, last visible bit of
    // the clipped bottom tile. Sky clear cannot depend on an RGB write.
    constexpr int last=siteCount-1,corner=7*width+7;
    auto old=[](int){return Word{1,2,3,13};};
    auto fresh=[](int i){
        if(i==corner)return Word{1,2,3,0};
        if(i==last)return Word{9,8,7,2};
        return Word{1,2,4,13};
    };
    vector<Tile::Region> work{{0,(Bits{1}<<63)|1},{last-3*width-7,Bits{1}<<31}};
    for(auto mode:{Full,Planes,Sparse,Mixed}){
        auto p=pack(mode,work,old,fresh);
        // Two addresses, two masks per tile for the sparse case.
        const size_t expected=6+(mode==Full||mode==Planes?96*4:32+8);
        insist(p.data.size()==expected&&p.rgb==2&&p.ids==2&&p.both==1,"delta control counts");
        Viewer v(siteCount,old(0));
        applyPayload(p.data,v);
        for(int i=0;i<siteCount;++i)
            insist(v[i]==(i==0||i==corner||i==last?fresh(i):old(i)),"delta address or plane");
    }
    work={{0,~Bits{0}}};
    auto all=[](int){return Word{4,5,6,13};};
    auto p=pack(Mixed,work,old,all);
    insist(p.data.size()==4+64*3,"delta dense RGB choice");
    Viewer v(siteCount,old(0));
    applyPayload(p.data,v);
    insist(v[corner]==all(0)&&v[8]==old(0),"delta RGB filled opening or neighbor");
    // Entire tile with only an ID change: no RGB mask or RGB bytes.
    auto clear=[](int){return Word{1,2,3,0};};
    auto tag=pack(Sparse,{{8,1}},old,clear);
    insist(tag.data.size()==4+8+1&&tag.rgbWrites==0&&tag.clears==1,"delta ID alone");
    applyPayload(tag.data,v);
    insist(v[8]==clear(0)&&v[9]==old(0),"delta sky clear");
    auto empty=pack(Sparse,work,old,old);
    insist(empty.data.size()==2,"delta unchanged tile");
    applyPayload(empty.data,v);
    insist(v[corner]==all(0),"delta empty packet touched viewer");
}
} // namespace residual::delta_detail

namespace residual {
inline void delta(const Picture& before,const Picture& after,const vector<Tile::Region>& repaired){
    namespace d=delta_detail;
    d::controls();
    curved::insist(before.size()==siteCount&&after.size()==siteCount,"delta film dimensions");
    auto old=[&](int i){return d::display(before[i]);};
    auto fresh=[&](int i){return d::display(after[i]);};
    auto check=[&](d::Mode mode,const char* name){
        const auto p=d::pack(mode,repaired,old,fresh);
        // Separate cold initialization and exhaustive audit, not sender work.
        d::Viewer viewer(siteCount);
        for(int i=0;i<siteCount;++i)viewer[i]=old(i);
        d::applyPayload(p.data,viewer);
        for(int i=0;i<siteCount;++i){
            const auto c=after[i].exposure.code();
            const auto& v=viewer[i];
            curved::insist(v[0]==floor(c.x+.5)&&v[1]==floor(c.y+.5)&&v[2]==floor(c.z+.5)&&
                           v[3]==after[i].opening,"delta viewer drift including skipped sites");
        }
        cout<<"delta arm="<<name<<" requestedTiles="<<repaired.size()<<" requested="<<p.requested
            <<" changed="<<p.changed<<" rgb="<<p.rgb<<" ids="<<p.ids<<" both="<<p.both
            <<" idOnly="<<p.ids-p.both<<" toSky="<<p.clears<<" records="<<p.records
            <<" masks="<<p.masks<<" fillReads="<<p.fillReads<<" rgbWrites="<<p.rgbWrites
            <<" idWrites="<<p.idWrites<<" addressAndMask_B="<<p.overhead()
            <<" payload_B="<<p.data.size()<<" verified="<<siteCount<<'\n';
    };
    check(d::Full,"tile");
    check(d::Planes,"plane");
    check(d::Sparse,"sparse");
    check(d::Mixed,"mixed");
}
} // namespace residual
