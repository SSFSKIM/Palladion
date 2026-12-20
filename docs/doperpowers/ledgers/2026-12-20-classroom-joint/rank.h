#pragma once
// Optional dispatch over requested ranks only. After sparse.h.
// The rectangle is just a bound: never allocate or iterate its holes.
// Reuse canonical gates in raster coordinates, map [l,r) only after
// the last gate. Sorted dense rank is the count of requested pixels
// preceding an endpoint in (y,x) order. Dropping equal endpoints can
// therefore remove no requested candidate. Source IDs and local
// arithmetic, not compact traversal order, decide the emitted bits.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli, CC BY 3.0:
// preserve the full notice with the staged geometry.
namespace room::joint {
namespace rank_detail {
namespace sd=room::joint::sparse_detail;
using Span=moments::batch_detail::Span;
using Slot=moments::batch_detail::Slot;
struct Traffic {
    long inputs=0,rectSlots=0,words=0,scanlines=0,nonempty=0,tileCells=0;
    long tileLookups=0,tileEmpty=0,reorder=0,rankCalls=0,popcounts=0;
    long rowWindows=0,rowVisits=0,rowsOutside=0,spatialSpans=0,spatialLength=0,empty=0;
    long peakDirectory=0,peakTile=0,peakEvent=0;
};

struct Row {
    int l=Camera::width,r=0,first=0,last=0,offset=0;
    int word(int x)const{return offset+x/64;}
};
struct Grid {
    Traffic& cost;
    int l=Camera::width,r=0,t=Camera::height,b=0;
    // Global row arrays, but bit words only from the first occupied
    // word to the last on nonempty rows. next[b] is the sentinel.
    std::array<Row,Camera::height> row{};
    std::array<int,Camera::height+1> next{};
    std::vector<std::uint64_t> mask;
    std::vector<int> base;
    std::vector<Slot> slots;
    std::vector<Span> spans;
    std::vector<int> active;

    // Integral count of requested sites in 16x16 tiles rejects
    // whole empty subtrees. No judgement about triangles or ink.
    static constexpr int tile=16;
    int tx=0,ty=0,stride=0;
    std::vector<int> counts;
    int index(int x,int y)const{return (y-ty)*stride+x-tx;}
    bool intersects(sd::Rect box){
        int x0=std::max(box.l,l),y0=std::max(box.t,t);
        int x1=std::min(box.r,r),y1=std::min(box.b,b);
        if(x1<=x0||y1<=y0)return false;
        x0/=tile;y0/=tile;x1=(x1+tile-1)/tile;y1=(y1+tile-1)/tile;
        ++cost.tileLookups;
        int n=counts[index(x1,y1)]-counts[index(x0,y1)]
             -counts[index(x1,y0)]+counts[index(x0,y0)];
        cost.tileEmpty+=n==0;
        return n!=0;
    }

    // Global index in the row-major compact stream, exclusive of x.
    // Endpoint clamps also avoid reading the word after x=1919.
    int rank(int x,int y){
        ++cost.rankCalls;
        const Row& a=row[y];
        if(x<=a.l)return a.first;
        if(x>=a.r)return a.last;
        ++cost.popcounts;
        int k=a.word(x);
        return base[k]+std::popcount(mask[k]&((std::uint64_t{1}<<(x%64))-1));
    }

    Grid(const std::vector<Pixel>& sites,Traffic& bill):cost(bill),slots(sites.size()){
        check(!sites.empty(),"empty rank grid");
        for(auto [x,y]:sites){
            check(x>=0&&x<Camera::width&&y>=0&&y<Camera::height,"rank coordinate");
            l=std::min(l,x);r=std::max(r,x+1);t=std::min(t,y);b=std::max(b,y+1);
            row[y].l=std::min(row[y].l,x);row[y].r=std::max(row[y].r,x+1);
        }
        cost.inputs+=long(sites.size());
        cost.rectSlots+=long(r-l)*(b-t);cost.scanlines+=b-t;
        next[b]=b;
        int words=0;
        for(int y=b-1;y>=t;--y){
            auto& a=row[y];
            next[y]=a.r?y:next[y+1];
            if(!a.r)continue;
            ++cost.nonempty;
            a.offset=words-a.l/64;
            words+=(a.r-1)/64-a.l/64+1;
        }
        cost.words+=words;
        mask.assign(words,0);base.resize(words);
        tx=l/tile;ty=t/tile;
        stride=(r-1)/tile-tx+2;
        counts.assign(stride*((b-1)/tile-ty+2),0);
        cost.tileCells+=long(counts.size());
        for(auto [x,y]:sites){
            auto& block=mask[row[y].word(x)];
            auto bit=std::uint64_t{1}<<(x%64);
            check(!(block&bit),"duplicate rank site");
            block|=bit;
            ++counts[index(x/tile+1,y/tile+1)];
        }
        for(int k=stride;k<int(counts.size());k+=stride)for(int x=1;x<stride;++x){
            int i=k+x;
            counts[i]+=counts[i-1]+counts[i-stride]-counts[i-stride-1];
        }
        int n=0;
        for(int y=t;y<b;++y){
            auto& a=row[y];
            a.first=n;
            if(a.r)for(int k=a.word(a.l);k<=a.word(a.r-1);++k){
                base[k]=n;n+=std::popcount(mask[k]);
            }
            a.last=n;
        }
        check(n==int(sites.size())&&counts.back()==n,"rank prefix total");
        for(int i=0;i<n;++i){
            auto [x,y]=sites[i];
            Slot& slot=slots.at(rank(x,y));
            check(slot.site==-1,"rank collision");
            slot.site=i;
            ++cost.reorder;
        }
    }
    void push(int id,int y,int left,int right,moments::Batch& d){
        ++cost.spatialSpans;cost.spatialLength+=right-left;
        int first=rank(left,y),last=rank(right,y);
        if(first==last){++cost.empty;return;}
        check(last>first&&spans.size()<size_t(std::numeric_limits<int>::max()),"rank span");
        int& head=slots[first].head;
        spans.push_back({id,last,head});
        head=int(spans.size())-1;
        ++d.spans;d.spanLength+=last-first;
    }
    long payload(){
        long directory=long(sizeof(row)+sizeof(next)+mask.capacity()*sizeof(std::uint64_t)
                          +base.capacity()*sizeof(int));
        long table=long(counts.capacity()*sizeof(int));
        long event=long(slots.capacity()*sizeof(Slot)+spans.capacity()*sizeof(Span)
                       +active.capacity()*sizeof(int));
        cost.peakDirectory=std::max(cost.peakDirectory,directory);
        cost.peakTile=std::max(cost.peakTile,table);
        cost.peakEvent=std::max(cost.peakEvent,event);
        return directory+table+event;
    }
};

inline void emit(const Camera& c,const moments::cone::Cone& global,const Triangle& f,
                 int id,Grid& q,Sparse& bill){
    auto& cost=bill.canonical;
    auto& d=bill.query;
    sd::Rect rect=cost.face(f,c);
    if(!q.intersects(rect)){++cost.faceMiss;return;}
    V n=cross(f.b-f.a,f.c-f.a);
    double den=dot(f.a-c.eye,n);
    if(den==0||dot2(n)==0)return;
    ++d.setups;
    auto gates=sd::gates(global,c.eye,f,n,den);
    int top=std::max(q.t,rect.t),bottom=std::min(q.b,rect.b);
    q.cost.rowWindows+=bottom-top;
    for(int y=q.next[top];y<bottom;y=q.next[y+1]){
        ++q.cost.rowVisits;
        const auto& row=q.row[y];
        if(rect.r<=row.l||rect.l>=row.r){++q.cost.rowsOutside;continue;}
        // The canonical input endpoints must not move to the first
        // and last occupied columns. Clamp only AFTER the gates.
        int l=rect.l,r=rect.r;
        ++d.rows;
        bool keep=true;
        for(const auto& gate:gates){
            ++d.gates;
            if(!gate.restrictRow(y,l,r)){keep=false;break;}
        }
        if(!keep)continue;
        ++cost.tested;
        l=std::max(l,q.l);r=std::min(r,q.r);
        if(l>=r){++cost.trimmed;continue;}
        q.push(id,y,l,r,d);
    }
}
} // namespace rank_detail

struct Ranked {
    Sparse bill;
    rank_detail::Traffic traffic;
    std::vector<bool> uniform;
    template<class Scene>
    std::vector<ink::Cut> solve(const Scene& w,const Camera& c,const std::vector<Pixel>& sites,
                                const std::vector<motion_detail::Line>& lines){
        namespace co=room::moments::cone;
        namespace sd=room::joint::sparse_detail;
        check(lines.size()==sites.size(),"rank lines");
        uniform.assign(sites.size(),false);
        if(sites.empty())return {};
        rank_detail::Grid q(sites,traffic);
        auto& d=bill.query;
        auto& g=d.geometry;
        ++d.poses;d.slots+=long(sites.size());
        co::Cone global(c,{0,0});
        auto visit=[&](auto&& self,int idx)->void{
            const auto& node=w.tree[idx];
            ++g.boxes;
            if(!q.intersects(bill.canonical.node(node.box,c)))return;
            if(node.right){self(self,idx+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++g.leaves;
                int id=w.indices[j];
                rank_detail::emit(c,global,w.triangles[id],id,q,bill);
            }
        };
        visit(visit,0);
        std::vector<ink::Cut> out(sites.size());
        long bytes=long(out.capacity()*sizeof(ink::Cut)+(uniform.capacity()+7)/8);
        std::vector<sd::Raw> raw;
        auto& s=bill.work;
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            q.active.clear();
            for(int k=q.row[y].first;k<q.row[y].last;++k){
                size_t n=0;
                for(int i:q.active){
                    ++d.activeTests;
                    if(q.spans[i].end>k)q.active[n++]=i;
                }
                q.active.resize(n);
                const auto& slot=q.slots[k];
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                ++g.pixels;
                int site=slot.site;
                co::Cone local(c,sites[site]);
                raw.clear();
                for(int i:q.active){
                    int id=q.spans[i].id;
                    ++s.setups;
                    raw.push_back(sd::setup(local,c.eye,w.triangles[id],id));
                }
                auto& r=out[site];
                bool proved=false;
                r=sd::collect(raw,lines[site],s,proved);
                uniform[site]=proved;
                bytes+=long((r.whole.capacity()+r.in.capacity()+r.out.capacity())*sizeof(moments::Part));
            }
        }
        d.peakQueue=std::max(d.peakQueue,q.payload());
        s.rawBytes=std::max(s.rawBytes,long(raw.capacity()*sizeof(sd::Raw)));
        s.outBytes=std::max(s.outBytes,bytes);
        return out;
    }
    void print()const{
        const auto& a=traffic;
        const auto& d=bill.query;
        check(a.inputs==d.geometry.pixels&&a.reorder==d.slots&&
              a.spatialSpans==a.empty+d.spans&&a.rankCalls==a.inputs+2*a.spatialSpans&&
              d.spanLength==bill.work.setups&&d.activeTests<=d.spanLength&&
              d.activeTests>=d.spanLength-d.spans,"rank accounting");
        std::cout<<"rankDirectory sites="<<a.inputs<<" rectSlots="<<a.rectSlots
                 <<" buildSiteVisits="<<3*a.inputs<<" rowInit="<<d.poses*Camera::height
                 <<" nextInit="<<d.poses*(Camera::height+1)
                 <<" rows="<<a.scanlines<<" nonempty="<<a.nonempty<<" words="<<a.words
                 <<" tileCells="<<a.tileCells<<" tileLookups="<<a.tileLookups
                 <<" tileEmpty="<<a.tileEmpty<<" scatter="<<a.reorder
                 <<" peakDirectory="<<a.peakDirectory<<" peakTile="<<a.peakTile
                 <<" peakEvents="<<a.peakEvent<<'\n';
        std::cout<<"rankSpan possibleRows="<<a.rowWindows<<" visitedRows="<<a.rowVisits
                 <<" disjointRows="<<a.rowsOutside<<" spatialSpans="<<a.spatialSpans
                 <<" spatialLength="<<a.spatialLength<<" empty="<<a.empty
                 <<" rankCalls="<<a.rankCalls<<" rankPopcounts="<<a.popcounts
                 <<" prefixPopcounts="<<a.words<<'\n';
        bill.print();
    }
};

// Unordered rows with internal and trailing gaps, a full 64-bit word
// boundary and the exclusive endpoint 1920. This is outside all bills.
inline void rankControls(){
    using namespace rank_detail;
    Traffic t;
    const std::vector<Pixel> sites{{1919,1079},{64,0},{65,0},{1919,0},{63,0},{0,0}};
    Grid grid(sites,t);
    check(grid.next[1]==1079&&grid.next[1080]==1080&&grid.rank(0,0)==0&&
          grid.rank(63,0)==1&&grid.rank(64,0)==2&&grid.rank(65,0)==3&&
          grid.rank(66,0)==4&&grid.rank(1900,0)==4&&grid.rank(1920,0)==5&&
          grid.rank(1919,1079)==5&&grid.rank(1920,1079)==6,"rank endpoint");
    check(!grid.intersects({80,1900,20,1000})&&grid.intersects({1919,1920,1079,1080}),
          "rank tile skip");
    moments::Batch bill;
    grid.push(0,0,66,1919,bill);
    grid.push(1,0,63,65,bill);
    grid.push(2,1079,1919,1920,bill);
    check(t.empty==1&&bill.spans==2&&bill.spanLength==3&&grid.slots[1].head==0&&
          grid.slots[1].site==4&&grid.spans[0].end==3&&grid.slots[5].head==1&&
          grid.slots[5].site==0&&grid.spans[1].end==6,"rank clipping");
    std::cout<<"rankControls width=1920 height=1080 sites=6 occupiedRows=2 emptySpan=1\n";
}
} // namespace room::joint
