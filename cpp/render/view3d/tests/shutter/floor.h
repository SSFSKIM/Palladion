// Untiled challenger. No swept bounds or camera assumption: scan each face
// independently at all its explicit times. No need for any packet or tile
// list to scatter each instantaneous interval to pixels. Assumes the output
// order/space is available (optimistic); counts inactive samples too.
struct Untiled {
    I rows=0,runs=0,hits=0,live=0,staticHits=0,staticRows=0,staticRuns=0;
    I openingHits=0,openingRows=0,openingRuns=0;
    Untiled(const Scene& s,const Bins& b,int f) {
        for(U id=0;id<s.faces.size();id++) {
            bool moving=s.materials[s.faces[id].draw].dynamic;
            for(int j=0;j<(moving?8:1);j++) {
                Tri t=s.triangle(id,j);
                I first=s.height,last=-1;
                for(P p:t) {
                    first=min(first,down(p.y,unit));
                    last=max(last,down(p.y,unit));
                }
                for(int y=max(I(0),first);y<=min(last,I(s.height-1));y++) {
                    for(int k=0;k<4;k++){
                        auto [l,r]=scan(t,y,k,s.width);
                        rows++; staticRows+=!moving; openingRows+=j==0;
                        if(l>=r) continue;
                        runs++; staticRuns+=!moving; openingRuns+=j==0;
                        hits+=r-l;
                        if(j==0) openingHits+=r-l;
                        if(!moving) staticHits+=r-l;
                        for(int x=l;x<r;x++) {
                            bool active=b.fan[(y/tile)*s.cols+x/tile]>=0;
                            assert(!moving || active);
                            live+=active;
                        }
                    }
                }
            }
        }
        cout<<"untiled "<<f<<" "<<s.width<<" open="<<openingRows<<"/"<<openingRuns<<"/"<<openingHits
            <<" all8="<<rows+7*staticRows<<"/"<<runs+7*staticRuns<<"/"<<hits+7*staticHits
            <<" shared="<<rows<<"/"<<runs<<"/"<<hits<<" live="<<live<<endl;
    }
};

// A second handoff: a per-pixel uint32 lane x time mask and uint32 face.
// The merge here measures the best case, not how a scatter achieves it.
struct Pixel {
    struct Record { U id,mask; };
    static_assert(sizeof(Record)==8);
    I entries=0,peak=0,rowPeak=0,over16=0,excess=0,single=0;
    void add(const Words& lanes) {
        I inRow=0;
        vector<Record> records;
        for(size_t p=0;p<lanes.size();p+=4) {
            records.clear();
            array<size_t,4> cursor{};
            for(;;) {
                U id=UINT32_MAX;
                for(int k=0;k<4;k++) {
                    auto& v=lanes[p+k];
                    if(cursor[k]<v.size()) id=min(id,v[cursor[k]]&faceMask);
                }
                if(id==UINT32_MAX) break;
                U mask=0;
                for(int k=0;k<4;k++) {
                    auto& v=lanes[p+k];
                    if(cursor[k]<v.size() && (v[cursor[k]]&faceMask)==id) {
                        mask|=(v[cursor[k]++]>>20)<<(8*k);
                    }
                }
                assert(mask);
                single+=popcount(mask)==1;
                records.push_back({id,mask});
            }
            // Decode and compare full sequences, not just the hit count.
            for(int k=0;k<4;k++){
                size_t i=0;
                for(auto [id,mask]:records){
                    U times=(mask>>(8*k))&255;
                    if(times) assert((id|(times<<20))==lanes[p+k].at(i++));
                }
                assert(i==lanes[p+k].size());
            }
            I n=records.size();
            peak=max(peak,n);
            over16+=n>16;
            excess+=max(I(0),n-16);
            inRow+=n;
        }
        entries+=inRow;
        rowPeak=max(rowPeak,inRow);
    }
    void report(int w,int f) const {
        cout<<"pixel "<<f<<" "<<w<<" records="<<entries<<" singles="<<single
            <<" peak="<<peak<<" rowPeak="<<rowPeak<<" over16="<<over16<<" excess="<<excess<<endl;
    }
};
