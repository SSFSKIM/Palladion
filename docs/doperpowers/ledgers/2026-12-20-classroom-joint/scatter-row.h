#pragma once
// Private CPU study after compact.h. NovaZeeke's Japanese Classroom
// via Benedikt Bitterli, CC BY 3.0; preserve the conversion and licence.
namespace room::scatter {

// Transpose just the requested bits, once per Grid. Within a 64-row
// band a column owns a slice of byte-sized row numbers. Two offsets
// select ALL requests in an x interval, no word/rank tests per hole.
// No previous pose, rectangle-sized raster, or primitive keys retained.
class Rows {
    using Grid=joint::rank_detail::Grid;
    using Word=std::uint64_t;
    using Offset=std::uint16_t; // this population has at most 16,200 sites
    using Lane=std::uint8_t;
    static constexpr int bands=(Camera::height+63)/64;
    using Masks=std::array<Word,bands>;
    std::vector<Offset> start;
    std::vector<Lane> lane;
    int stride=0;
    const Grid* grid=nullptr;
    bool walk=false;
    long walks=0,walkVisits=0;
    long builds=0,columns=0,sites=0,lines=0,words=0,peak=0;
    long probes=0,empty=0,bandReads=0,entries=0,occupied=0,live=0;
    long normals=0,degenerate=0,setups=0,bounds=0,redundant=0,rows=0,gates=0;

    // Both passes enumerate the existing sparse directory. Use the
    // actual row word origin, not a crop-relative multiple of 64.
    void scatter(const Grid& q,bool write){
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            ++lines;
            const auto& row=q.row[y];
            const int base=(y-q.t)/64*stride-q.l+1;
            for(int k=row.l/64;k<=(row.r-1)/64;++k){
                ++words;
                Word bits=q.mask[row.offset+k];
                for(;bits;bits&=bits-1){
                    const int x=k*64+std::countr_zero(bits);
                    auto& cursor=start[base+x];
                    if(write)lane[cursor]=Lane((y-q.t)%64);
                    ++cursor;
                }
            }
        }
    }

    Word window(int band,int left,int right,int lo,int hi){
        ++bandReads;
        const int base=band*stride;
        const int first=start[base+left],end=start[base+right];
        entries+=end-first;
        Word mask=0;
        for(int i=first;i<end;++i)mask|=Word{1}<<lane[i];
        // 0 <= lo < hi <= 64. Endpoints are half-open, no shift by 64.
        return mask&(~Word{0}<<lo)&(~Word{0}>>(64-hi));
    }

public:
    bool walking()const{return walk;}
    void begin(const Grid& q){
        check(q.slots.size()<=UINT16_MAX,"scatter grid outside sparse holdout");
        grid=&q;
        // At one occupied position per 64-cell band-column on
        // average, stop constructing and probing the transpose.
        walk=64*q.slots.size()>=size_t(q.r-q.l)*(q.b-q.t);
        if(walk){++walks;return;}
        stride=q.r-q.l+1;
        const int n=stride*((q.b-q.t+63)/64);
        ++builds;columns+=n;sites+=long(q.slots.size());
        // Drop undersized allocations first: no live old/new directory
        // overlap, and no relocation of dead data.
        if(start.capacity()<size_t(n))std::vector<Offset>().swap(start);
        if(lane.capacity()<q.slots.size())std::vector<Lane>().swap(lane);
        start.assign(n,0);
        lane.assign(q.slots.size(),0);
        peak=std::max(peak,long(start.capacity()*sizeof(Offset)+lane.capacity()*sizeof(Lane)));
        scatter(q,false);
        int total=0;
        for(auto& slot:start){
            const int count=slot;
            slot=Offset(total);
            total+=count;
        }
        check(total==int(q.slots.size()),"scatter rank population");
        // Counts live one column to the right. Advancing each start
        // while writing turns it into the exclusive end of that column.
        scatter(q,true);
        check(start.back()==total,"scatter directory length");
    }

    void emit(const Camera& c,const moments::cone::Cone& global,const Triangle& f,
              int id,Grid& q,joint::Sparse& bill){
        namespace sd=joint::sparse_detail;
        check(grid==&q,"scatter rows not prepared");
        auto& cost=bill.canonical;
        auto& d=bill.query;
        const auto rect=cost.face(f,c);
        if(!q.intersects(rect)){++cost.faceMiss;return;}
        ++probes;
        const int top=std::max(q.t,rect.t),bottom=std::min(q.b,rect.b);
        const int left=std::max(q.l,rect.l)-q.l,right=std::min(q.r,rect.r)-q.l;
        const int first=(top-q.t)/64,last=(bottom-1-q.t)/64;
        q.cost.rowWindows+=bottom-top;
        Masks masks;
        int count=0;
        if(walk){
            for(int b=first;b<=last;++b)masks[b]=0;
            for(int y=q.next[top];y<bottom;y=q.next[y+1]){
                ++walkVisits;++q.cost.rowVisits;
                const auto& row=q.row[y];
                if(rect.r<=row.l||rect.l>=row.r){++q.cost.rowsOutside;continue;}
                masks[(y-q.t)/64]|=Word{1}<<((y-q.t)%64);
                ++count;
            }
        }else for(int b=first;b<=last;++b){
            const int y=q.t+b*64;
            masks[b]=window(b,left,right,std::max(0,top-y),std::min(64,bottom-y));
            occupied+=masks[b]!=0;
            count+=std::popcount(masks[b]);
        }
        if(!count){++empty;return;}
        live+=count;
        ++normals;
        const V n=cross(f.b-f.a,f.c-f.a);
        const double den=dot(f.a-c.eye,n);
        if(den==0||dot2(n)==0){degenerate+=count;return;}
        ++d.setups;++setups;
        const auto tests=sd::gates(global,c.eye,f,n,den);
        // Amortize a constant-pass proof only over several occupied
        // rows. The minimum uses restrictRow's expression order over
        // the entire canonical x interval. Every later endpoint is
        // inside it. The remaining gates stay in their original order.
        int pending[5],used=0;
        for(int i=0;i<5;++i){
            if(count>=4){
                const auto& a=tests[i];
                const int x=a.x<0?rect.r-1:rect.l,y=a.y<0?bottom-1:top;
                ++bounds;
                if((a.c+a.y*y)+x*a.x>=0){++redundant;continue;}
            }
            pending[used++]=i;
        }
        // A missing bit proves equal ranks at the clipped rectangle
        // ends even BEFORE shrinking. Deduplicate and visit low bits
        // first, so duplicate compact starts link in stock DFS order.
        for(int b=first;b<=last;++b)for(Word bits=masks[b];bits;bits&=bits-1){
            const int y=q.t+64*b+std::countr_zero(bits);
            if(!walk)++q.cost.rowVisits;
            ++d.rows;++rows;
            int l=rect.l,r=rect.r;
            bool keep=true;
            for(int i=0;i<used;++i){
                ++d.gates;++gates;
                if(!tests[pending[i]].restrictRow(y,l,r)){keep=false;break;}
            }
            if(!keep)continue;
            ++cost.tested;
            l=std::max(l,q.l);r=std::min(r,q.r);
            if(l>=r){++cost.trimmed;continue;}
            q.push(id,y,l,r,d);
        }
    }

    void print(const char* label)const{
        check(probes==empty+normals&&live==rows+degenerate&&redundant<=bounds&&
              setups<=normals&&gates<=5*rows&&occupied<=bandReads,"scatter row bill");
        // Logical directory traffic, not measured cache or stack bytes.
        // Initial zero fills, two cursor increments/site, exclusive
        // prefix read+write, one output byte/site. Grid's original
        // build, tile lookups and final q.push ranks stay in Ranked.
        const long writes=(2*columns+2*sites)*sizeof(Offset)+2*sites*sizeof(Lane);
        const long reads=(columns+2*sites+builds)*sizeof(Offset)+words*sizeof(Word)
                         +lines*4*sizeof(int); // l,r,offset,next
        std::cout<<"scatterRowBuild stage="<<label<<" grids="<<builds<<" sites="<<sites
                 <<" walks="<<walks<<" walkVisits="<<walkVisits
                 <<" rowsRead="<<lines<<" wordsRead="<<words<<" bitVisits="<<2*sites
                 <<" prefixCells="<<columns<<" buildRead_B="<<reads<<" buildWrite_B="<<writes
                 <<" peakDirectory_B="<<peak<<" object_B="<<sizeof(*this)
                 <<" masks_B="<<sizeof(Masks)<<" pending_B="<<5*sizeof(int)<<'\n';
        std::cout<<"scatterRowWork stage="<<label<<" probes="<<probes<<" noRows="<<empty
                 <<" bands="<<bandReads<<" occupied="<<occupied<<" offsetReads="<<2*bandReads
                 <<" laneReads="<<entries<<" probeRead_B="<<2*bandReads*sizeof(Offset)+entries*sizeof(Lane)
                 <<" popcounts="<<bandReads<<" candidateRows="<<live<<" normals="<<normals
                 <<" degenerateRows="<<degenerate<<" setups="<<setups<<" bounds="<<bounds
                 <<" constantPass="<<redundant<<" rows="<<rows<<" gates="<<gates<<'\n';
    }
};

// Same-size rebuild with different holes, 63/64 and screen limits,
// a false-positive tile, repeated heads, and a sloping partial face.
// Test the ordered events rather than only the union of covered sites.
inline void rowControls(){
    namespace rd=joint::rank_detail;
    Camera c(59);
    c.eye={};c.right={1,0,0};c.up={0,1,0};c.forward={0,0,1};c.focal=1;
    moments::cone::Cone global(c,{0,0});
    const Triangle gap{c.ray(54.25,.25),c.ray(54.75,.25),c.ray(54.25,.75),0};
    const Triangle full{c.ray(-100,-100),c.ray(5000,-100),c.ray(-100,5000),0};
    const Triangle slope{c.ray(0,0),c.ray(1900,1079),c.ray(0,1079),0};
    Rows rows;
    for(int x:{63,54}){
        std::vector<Pixel> sites{{1919,1079},{64,64},{0,0},{x,0},{1919,0},
                                 {63,63},{63,64},{64,65},{1919,1024},{0,1023}};
        rd::Traffic a,b;
        rd::Grid q(sites,a),ref(sites,b);
        joint::Sparse paid,stock;
        rows.begin(q);
        auto push=[&](int id,const Triangle& t){
            rows.emit(c,global,t,id,q,paid);
            rd::emit(c,global,t,id,ref,stock);
        };
        push(0,gap);
        check(stock.query.setups==1&&paid.query.setups==(x==54)&&q.spans.size()==size_t(x==54),
              "scatter tile hole or stale transpose");
        push(1,full);push(2,slope);push(3,full);
        check(q.spans.size()==ref.spans.size()&&paid.query.spanLength==stock.query.spanLength&&
              paid.query.spanLength>=long(2*sites.size())&&paid.query.gates<stock.query.gates,
              "scatter row admission");
        for(size_t i=0;i<q.spans.size();++i){
            const auto& s=q.spans[i];const auto& t=ref.spans[i];
            check(s.id==t.id&&s.end==t.end&&s.next==t.next,"scatter span order");
        }
        for(size_t i=0;i<sites.size();++i)
            check(q.slots[i].site==ref.slots[i].site&&q.slots[i].head==ref.slots[i].head,
                  "scatter slot head");
    }
    // Same three requests: crossing the density cut must survive
    // reuse of the Rows object and still emit in the identical order.
    for(int width:{64,65,64}){
        std::vector<Pixel> points{{0,0},{width-1,2},{1,1}};
        rd::Traffic a,b;
        rd::Grid q(points,a),ref(points,b);
        joint::Sparse paid,stock;
        rows.begin(q);
        rows.emit(c,global,full,3,q,paid);
        rd::emit(c,global,full,3,ref,stock);
        check(rows.walking()==(width==64)&&q.spans.size()==3&&q.spans.size()==ref.spans.size(),
              "row density boundary");
        for(int i=0;i<3;++i)
            check(q.slots[i].head==ref.slots[i].head&&q.spans[i].end==ref.spans[i].end,
                  "density slot order");
        if(rows.walking()){
            // x=54 shares a tile with x=63 but the requested positions
            // on the rows touched by the face all lie outside its x range.
            rows.emit(c,global,gap,0,q,paid);
            rd::emit(c,global,gap,0,ref,stock);
            check(b.rowsOutside>0&&a.rowsOutside==b.rowsOutside&&a.rowVisits==b.rowVisits,
                  "dense walk disjoint row accounting");
        }
    }
    std::cout<<"scatterRowControls rebuild=1 hole=1 band=1 limits=1 order=1 slope=1 density=1 disjoint=1\n";
}
} // namespace room::scatter
