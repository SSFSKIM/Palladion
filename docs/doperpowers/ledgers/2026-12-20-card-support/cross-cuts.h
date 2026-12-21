#pragma once
// Private affine 48x32 trial after stack-rows.h. No policy, lighting,
// opacity, sample pattern or opening time enters the partition.
#include <bit>
#include <limits>
#include <utility>

namespace stack::trial {
struct CrossCuts {
private:
    using Bits=unsigned long long;
    static constexpr int width=Cards::width,height=Cards::height;
    static_assert(width==48&&height==32);
    static constexpr Bits all=(1ull<<width)-1;
    static Bits prefix(int n){return (1ull<<n)-1;}
    struct Band {Bits possible,certain;};
    long calls=0,empty=0,requested=0,shapes=0,slabs=0,blocks=0,orders=0;
    long constants=0,ties=0,walls=0,ends=0,roots=0,unsafe=0;
    long fixedRuns=0,mixedRuns=0,fixedSites=0,mixedSites=0;

    // The integer i here is the LEFT edge of a square. Return the
    // prefix or suffix with a*i <= b. Divide only for an internal cut.
    Bits side(double a,double b){
        ++ends;
        const double last=a*(width-1);
        if(b>=max(0.,last))return all;
        if(b<min(0.,last))return 0;
        ++roots;
        const double x=std::clamp(b/a,0.,double(width-1));
        return a>0?prefix(int(x)+1):all^prefix(int(std::ceil(x)));
    }

    // A closed wall n.p <= c over [i,i+1] x [y,y+1]. Its minimum
    // admits a possible intersection; its maximum certifies containment.
    // Widen BOTH tests toward fallback. For these finite affine inputs
    // budget the absolute magnitudes before centre translation or depth
    // subtraction, not just the residual after cancellation. 128 eps
    // covers the short double dot/translation chains, comparisons and
    // root rounding at this scale. Never use slack to choose a side.
    static double reach(P n){return abs(n.x)*width+abs(n.y)*height;}
    static double scale(Plane p){return abs(p.z)+reach(p.slope);}
    void wall(Band& b,int y,P n,double c,double magnitude){
        if(!b.possible)return;
        ++walls;
        const double guard=128*std::numeric_limits<double>::epsilon()*(1+magnitude);
        const double k=c-n.y*y;
        const double hi=k-min(0.,n.x)-min(0.,n.y)+guard;
        const double lo=k-max(0.,n.x)-max(0.,n.y)-guard;
        if(!std::isfinite(hi)||!std::isfinite(lo)){
            ++unsafe;b.certain=0;return;
        }
        b.possible&=side(n.x,hi);
        if(b.possible&&b.certain)b.certain&=side(n.x,lo);
        else b.certain=0;
    }
    // The two support endpoints can be different corners. Outside the
    // outer intersection, at least one wall excludes the whole square.
    // This also avoids cutting on an infinite extension of a short edge.
    Bits ink(const Ink& a,int y,Bits live){
        ++shapes;
        Band b{live,live};
        for(int k=0;k<2&&b.possible;++k){
            const P n=k?a.map.y:a.map.x;
            const double r=k?a.radius.y:a.radius.x;
            const double x=n.x*a.centre.x,v=n.y*a.centre.y;
            const double d=x+v,s=abs(r)+abs(x)+abs(v)+reach(n);
            wall(b,y,n,r+d,s);
            wall(b,y,n*(-1),r-d,s);
        }
        return b.possible&~b.certain;
    }
    static bool flat(P n){return n.x==0&&n.y==0;}
    Bits depth(Plane p,int y,Bits live){
        ++slabs;
        if(flat(p.slope)){++constants;return 0;}
        Band b{live,live};
        const double s=scale(p)+1;
        wall(b,y,p.slope*(-1),p.z,s);
        wall(b,y,p.slope,1-p.z,s);
        return b.possible&~b.certain;
    }
    Bits order(Plane a,Plane p,int y,Bits live){
        ++orders;
        const P n=a.slope-p.slope;
        if(a.slope.x==p.slope.x&&a.slope.y==p.slope.y&&a.z==p.z){++ties;return 0;}
        if(flat(a.slope)&&flat(p.slope)){++constants;return 0;}
        // Nearly parallel is not coplanar. Even a constant difference
        // might disappear when two translated intercepts are rounded.
        Band b{live,live};
        wall(b,y,n,p.z-a.z,scale(a)+scale(p));
        return b.possible&~b.certain;
    }
    Bits crossings(const Scene& s,int y,Bits want){
        Bits mixed=0;
        for(const auto& a:s.ink){
            mixed|=ink(a,y,want&~mixed);
            if(mixed==want)return mixed;
        }
        ++blocks;
        if(flat(s.normal))++constants;
        else{
            Band b{want&~mixed,want&~mixed};
            wall(b,y,s.normal,s.limit,abs(s.limit)+reach(s.normal));
            mixed|=b.possible&~b.certain;
        }
        const Plane planes[]{s.ink[0].depth,s.ink[1].depth,s.block};
        for(int i=0;i<3&&mixed!=want;++i){
            mixed|=depth(planes[i],y,want&~mixed);
            for(int j=0;j<i&&mixed!=want;++j)
                mixed|=order(planes[i],planes[j],y,want&~mixed);
        }
        return mixed;
    }

public:
    // Adjacent certified closed squares share an edge. For every
    // predicate their constant values therefore agree. Extract maximal
    // spans with bit scans; a hole in the request ends either kind.
    template<class F> void clip(const Scene& world,int y,Bits mask,F visit){
        slab::require(y>=0&&y<height&&!(mask&~all),"cross cut domain");
        ++calls;
        if(!mask){++empty;return;}
        requested+=std::popcount(mask);
        const Bits mixed=crossings(world,y,mask);
        while(mask){
            const int lo=std::countr_zero(mask);
            const bool fixed=!(mixed&(1ull<<lo));
            const Bits run=mask&(fixed?~mixed:mixed);
            const int hi=lo+std::countr_one(run>>lo);
            if(fixed){++fixedRuns;fixedSites+=hi-lo;}
            else {++mixedRuns;mixedSites+=hi-lo;}
            visit(lo,hi,fixed);
            mask&=~prefix(hi);
        }
    }
    template<class F> void row(const Scene& world,int y,F visit){
        clip(world,y,all,std::move(visit));
    }
    template<class F> void row(const Scene& world,int y,int lo,int hi,F visit){
        slab::require(0<=lo&&lo<=hi&&hi<=width,"cross cut interval");
        clip(world,y,prefix(hi)^prefix(lo),std::move(visit));
    }
    void print()const{
        slab::require(requested==fixedSites+mixedSites&&roots<=ends&&ends<=2*walls,
                      "cross cut accounting");
        std::cout<<"crossCuts calls="<<calls<<" empty="<<empty<<" sites="<<requested
                 <<" shapes="<<shapes<<" slabs="<<slabs<<" blockers="<<blocks<<" orders="<<orders
                 <<" constants="<<constants<<" coplanar="<<ties<<" walls="<<walls
                 <<" endpoints="<<ends<<" divisions="<<roots<<" unsafe="<<unsafe
                 <<" fixedSpans="<<fixedRuns<<" mixedSpans="<<mixedRuns
                 <<" uniform="<<fixedSites<<" mixed="<<mixedSites
                 <<" runBitScans="<<2*(fixedRuns+mixedRuns)<<" mask_B="<<sizeof(Bits)
                 <<" band_B="<<sizeof(Band)<<" counters_B="<<sizeof(*this)<<'\n';
    }
};

// Hand-placed boundaries; this tests the routing promise even where
// the resulting ink might be hidden or identically black.
inline void crossCutControls(){
    using Bits=unsigned long long;
    constexpr Bits all=(1ull<<48)-1;
    CrossCuts c;
    Scene base{};
    base.ink.fill(Ink{slab::identity,{24,16},{32,24},{{0,0},0},1});
    base.block={{0,0},1};
    base.normal={1,0};base.limit=80;
    auto expect=[&](const Scene& scene,Bits mixed,Bits wanted=~0ull){
        int next=0;
        Bits seen=0,actual=0;
        auto add=[&](int l,int r,bool uniform){
            slab::require(next<=l&&l<r&&r<=48,"cross cut span order");
            next=r;
            const Bits range=(1ull<<r)-(1ull<<l);
            seen|=range;
            if(!uniform)actual|=range;
        };
        if(wanted==~0ull)c.row(scene,4,add);
        else c.clip(scene,4,wanted,add);
        slab::require(seen==(wanted&all)&&actual==(wanted&mixed),"cross cut classification");
    };
    expect(base,0); // both slab endpoints and exact ties
    auto s=base;
    s.ink[0].map=slab::mirror;
    s.ink[0].centre.x=18.5;s.ink[0].radius.x=6.25;
    expect(s,(1ull<<12)|(1ull<<24));
    s.ink[0].centre.y=80;
    expect(s,0); // no extension of the vertical edges beyond the ink
    s=base;
    s.normal={1,-2};s.limit=2.5;
    expect(s,7ull<<10); // blocker sweeps x=10.5..12.5 over the row
    expect(s,7ull<<10,(1ull<<47)|(5ull<<10)|3);
    expect(s,0,0);
    s=base;
    s.ink[0].depth={{1./64,0},-8.5/64};
    s.ink[1].depth.z=.75;
    expect(s,1ull<<8);
    s=base;
    s.block={{1./64,0},1-8.5/64};
    expect(s,1ull<<8);
    s=base;
    for(auto& a:s.ink)a.depth={{1./1024,0},.5};
    s.block=s.ink[1].depth;
    expect(s,0); // nonconstant, exactly coplanar
    s.block.z=std::nextafter(.5,1.);
    expect(s,all); // a tiny difference is not the coplanar shortcut
    s.block={{0,0},.5+10.5/1024};
    expect(s,1ull<<10);
    s.ink[0].depth=s.block;s.block=base.block;
    expect(s,1ull<<10);
    s.ink[0].depth.z=.5+11./1024;
    expect(s,3ull<<10); // the line touches both closed pixel squares
    s=base;
    s.normal={0,1};s.limit=4.25;
    int visits=0;
    c.row(s,4,17,42,[&](int l,int r,bool fixed){
        slab::require(!fixed&&l==17&&r==42,"cross horizontal or clipped interval");
        ++visits;
    });
    slab::require(visits==1,"cross missing interval");
    std::cout<<"crossCutControls mirror=1 outside=1 slab=1 block=1 orders=1 "
               "coplanar=1 nearTie=1 contact=1 horizontal=1 mask=1 interval=1\n";
}
} // namespace stack::trial
