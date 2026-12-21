#pragma once
#include <zstd.h>
namespace residual {
// In-memory records for this study only. Each block contains all
// eight poses of one tile, with zero counts for its padded bottom.
struct HitArchive {
    using Word=uint32_t;
    using Bytes=vector<uint8_t>;
    using Rows=array<vector<Word>,8>;
    vector<Bytes> blocks;
    size_t rawBytes=0,peak=0,vanilla=0,compressed=0;
    struct Scratch {
        Bytes data;
        vector<Word> hits;
        array<Word,513> stop;
        size_t bytes()const{return sizeof(*this)+data.capacity()+hits.capacity()*sizeof(Word);}
    };
    size_t allocated()const{
        size_t n=blocks.capacity()*sizeof(Bytes);
        for(const auto& v:blocks)n+=v.capacity();
        return n;
    }
    static size_t compress(const Bytes& raw,Bytes& dest){
        dest.resize(ZSTD_compressBound(raw.size()));
        size_t n=ZSTD_compress(dest.data(),dest.size(),raw.data(),raw.size(),3);
        curved::insist(!ZSTD_isError(n),"hit compression");
        return n;
    }
    void read(size_t tile,Scratch& s)const{
        const auto& v=blocks.at(tile);
        const auto size=ZSTD_getFrameContentSize(v.data(),v.size());
        curved::insist(size>=512&&size<=512+4*512*255&&(size-512)%4==0,"hit block size");
        s.data.resize(size);
        curved::insist(ZSTD_decompress(s.data.data(),size,v.data(),v.size())==size,"hit block decode");
        s.stop[0]=0;
        for(int i=0;i<512;++i)s.stop[i+1]=s.stop[i]+s.data[i];
        const size_t count=s.stop.back();
        curved::insist(512+4*count==size,"hit block count");
        s.hits.resize(count);
        array<int,16> prev{};
        for(size_t i=0;i<count;++i){
            Word w=0;
            for(int b=0;b<4;++b)w|=Word(s.data[512+b*count+i])<<(8*b);
            const int id=(w>>25)&15;
            const int d=int((w>>1)&0xffffff);
            const int face=prev[id]+((w&1)?-d-1:d);
            curved::insist(id>=1&&id<=13&&id!=5&&face>=0&&face<(1<<24),"hit block identity");
            prev[id]=face;
            s.hits[i]=((w>>25)<<24)|Word(face);
        }
    }
    void seal(const Rows& still,const Rows& end){
        size_t n=0;
        for(const auto& v:still)n+=v.size();
        Bytes raw(512+4*n),plain(raw.size()),temp;
        array<int,16> prev{};
        size_t i=0;
        for(int j=0;j<8;++j){
            const auto& stops=end[j];
            curved::insist(stops.size()==33||stops.size()==65,"hit tile height");
            for(size_t k=1;k<stops.size();++k){
                const Word length=stops[k]-stops[k-1];
                curved::insist(length<=255,"hit tile layer count");
                raw[64*j+k-1]=plain[64*j+k-1]=uint8_t(length);
            }
            for(Word h:still[j]){
                const int id=(h>>24)&15,face=h&0xffffff;
                const int d=face-prev[id];
                prev[id]=face;
                const Word w=((h>>24)<<25)|Word(d<0?-2*d-1:2*d);
                for(int b=0;b<4;++b){
                    plain[512+4*i+b]=uint8_t(h>>(8*b));
                    raw[512+b*n+i]=uint8_t(w>>(8*b));
                }
                ++i;
            }
        }
        // Ordinary interleaved identities, equal counts and codec.
        // Measurement only; no alternative block retained.
        vanilla+=compress(plain,temp);
        const auto length=compress(raw,temp);
        blocks.emplace_back(temp.begin(),temp.begin()+length);
        compressed+=length;rawBytes+=raw.size();
        // buffers_B: encoder input and destination capacities only.
        // Excludes the plain comparison, audit and zstd internal scratch.
        peak=max(peak,raw.capacity()+temp.capacity());
        // Audit every hit, not only the sites subsequent edits read.
        Scratch check;
        read(blocks.size()-1,check);
        for(int j=0;j<8;++j)for(size_t k=1;k<end[j].size();++k){
            const auto pos=64*j+k;
            curved::insist(equal(still[j].begin()+end[j][k-1],still[j].begin()+end[j][k],
                                 check.hits.begin()+check.stop[pos-1],check.hits.begin()+check.stop[pos]),
                           "hit archive reordered a lane");
        }
    }
};
} // namespace residual
