#pragma once
// Private continuous-area discriminator after stack.h. No sampled
// visibility, snap, subpixel grid or conversion to storage precision.
namespace stack {
class Clip {
    using Real=long double;
    struct Point {Real x,y;};
    struct Line {
        Real x,y,c; // inside when x*u + y*v + c >= 0
        Real at(Point p)const{return x*p.x+y*p.y+c;}
    };
    struct Mask {
        Line lines[7]; // other ink's six constraints plus relative depth
        int n=0;
        bool empty=false;
    };

    // A convex cut adds at most one vertex per surviving side:
    // 4 pixel + 6 own + 3 block + 7 attenuator. A few extra slots
    // for roundoff; overflow is a refusal, not a lower-quality rule.
    static constexpr int capacity=24;
    struct Poly {
        Point v[capacity];
        int n=0;
        void push(Point p){
            if(n==capacity)throw std::runtime_error("stack clip vertex limit");
            v[n++]=p;
        }
    };
    struct Bounds {
        Real x0=1,x1=-1,y0=1,y1=-1;
        explicit Bounds(const Poly& p){
            for(int i=0;i<p.n;++i){
                auto v=p.v[i];
                x0=min(x0,v.x);x1=max(x1,v.x);
                y0=min(y0,v.y);y1=max(y1,v.y);
            }
        }
        bool apart(const Bounds& r)const{
            return x1<=r.x0||r.x1<=x0||y1<=r.y0||r.y1<=y0;
        }
    };
    struct Buffer {Poly keep[2],outside;};
    struct Scratch {
        Poly pixel;
        Buffer own[2],block,other;
        Mask ink[2],obstacle,fade;
    };
    struct Work {
        long cuts=0,vertices=0,all=0,none=0,splits=0,crossings=0,emitted=0;
        void print(const char* role)const{
            std::cout<<"stackClipCuts role="<<role<<" cuts="<<cuts<<" vertexTests="<<vertices
                     <<" inside="<<all<<" outside="<<none<<" splits="<<splits
                     <<" intersections="<<crossings<<" emittedVertices="<<emitted<<'\n';
        }
    } own,block,other;
    long scenes=0,transparent=0,absent=0,full=0,rangeTests=0,always=0,never=0;
    long boundsVertices=0,disjoint=0,pairs=0,ties=0,fragments=0,attenuated=0;
    long units=0,areas=0,triangles=0,peakVertices=0;

    // Affine extrema on the unit pixel. Check constant zero FIRST:
    // a closed slab face or block at equality covers the whole pixel.
    void add(Mask& m,Line h){
        if(m.empty)return;
        ++rangeTests;
        Real reach=(abs(h.x)+abs(h.y))*.5L;
        if(h.c>=reach){++always;return;}
        if(h.c<=-reach){++never;m.empty=true;return;}
        if(m.n==7)throw std::runtime_error("stack clip mask limit");
        m.lines[m.n++]=h;
    }
    void mark(Mask& m,const Ink& a){
        if(!a.opacity||!a.radius.x||!a.radius.y){
            transparent+=!a.opacity;
            m.empty=true;
            return;
        }
        auto axis=[&](P row,Real r){
            Real x=row.x,y=row.y,offset=x*a.centre.x+y*a.centre.y;
            add(m,{x,y,r-offset});add(m,{-x,-y,r+offset});
        };
        axis(a.map.x,a.radius.x);
        axis(a.map.y,a.radius.y);
        const auto z=a.depth;
        add(m,{z.slope.x,z.slope.y,z.z});
        add(m,{-z.slope.x,-z.slope.y,1.L-z.z});
    }
    void ahead(Mask& m,Plane front,Plane back,bool later){
        Line d{Real(front.slope.x)-back.slope.x,Real(front.slope.y)-back.slope.y,
               Real(front.z)-back.z};
        // A nonconstant equality line has zero area. Identical planes
        // tie over a 2D region, so exactly ONE draw must win it.
        if(!d.x&&!d.y&&!d.c){++ties;m.empty=!later;return;}
        add(m,d);
    }

    // Retain an intersection and optionally visit the disjoint pieces
    // of its complement. No subtraction of almost equal areas, even
    // if the block leaves just a thin sliver. Reuse the two work rings.
    template<bool partition>
    const Poly* cut(const Poly& source,const Mask& m,Buffer& buf,Work& cost,
                    auto&& reject){
        if(m.empty){
            if constexpr(partition)reject(source);
            return nullptr;
        }
        const Poly* p=&source;
        int dest=0;
        for(int k=0;k<m.n;++k){
            const auto h=m.lines[k];
            Real d[capacity];
            int positive=0,negative=0;
            ++cost.cuts;cost.vertices+=p->n;
            for(int i=0;i<p->n;++i){
                d[i]=h.at(p->v[i]);
                positive+=d[i]>0;negative+=d[i]<0;
            }
            if(!negative){++cost.all;continue;}
            if(!positive){
                ++cost.none;
                if constexpr(partition)reject(*p);
                return nullptr;
            }
            ++cost.splits;
            auto& q=buf.keep[dest];
            auto& r=buf.outside;
            q.n=r.n=0;
            for(int i=0,j=p->n-1;i<p->n;j=i++){
                if((d[j]<0&&d[i]>0)||(d[j]>0&&d[i]<0)){
                    ++cost.crossings;
                    int l=j,b=i;
                    if(abs(d[l])>abs(d[b]))std::swap(l,b);
                    Real t=d[l]/(d[l]-d[b]);
                    Point u=p->v[l],v=p->v[b];
                    Point hit{u.x+(v.x-u.x)*t,u.y+(v.y-u.y)*t};
                    q.push(hit);
                    if constexpr(partition)r.push(hit);
                }
                if(d[i]>=0)q.push(p->v[i]);
                if constexpr(partition)if(d[i]<=0)r.push(p->v[i]);
            }
            peakVertices=max(peakVertices,long(max(q.n,r.n)));
            cost.emitted+=q.n+r.n;
            if constexpr(partition)if(r.n>=3)reject(r);
            if(q.n<3)return nullptr;
            p=&q;dest^=1;
        }
        return p;
    }
    Real area(const Poly& p){
        ++areas;
        const Point o=p.v[0];
        Real sum=0;
        for(int k=2;k<p.n;++k){
            ++triangles;
            Point a=p.v[k-1],b=p.v[k];
            sum+=(a.x-o.x)*(b.y-o.y)-(b.x-o.x)*(a.y-o.y);
        }
        return abs(sum)*.5L;
    }

public:
    Colour solve(const Scene& s){
        ++scenes;
        Scratch tmp;
        for(P v:corners)tmp.pixel.push({.5L*v.x,.5L*v.y});
        peakVertices=max(peakVertices,4L);
        const Poly* domain[2];
        for(int i=0;i<2;++i){
            mark(tmp.ink[i],s.ink[i]);
            domain[i]=cut<false>(tmp.pixel,tmp.ink[i],tmp.own[i],own,[](const Poly&){});
            absent+=!domain[i];full+=domain[i]==&tmp.pixel;
        }
        bool pair=domain[0]&&domain[1];
        if(pair&&domain[0]!=&tmp.pixel&&domain[1]!=&tmp.pixel){
            boundsVertices+=domain[0]->n+domain[1]->n;
            if(Bounds(*domain[0]).apart(Bounds(*domain[1]))){++disjoint;pair=false;}
        }
        pairs+=pair;
        auto measure=[&](const Poly& q){
            if(&q==&tmp.pixel){++units;return 1.L;}
            return area(q);
        };
        Real result[2]{};
        for(int i=0;i<2;++i)if(domain[i]){
            const auto& a=s.ink[i];
            const auto& b=s.ink[1-i];
            auto& opaque=tmp.obstacle;
            opaque.n=0;opaque.empty=false;
            add(opaque,{-s.normal.x,-s.normal.y,s.limit});
            add(opaque,{-s.block.slope.x,-s.block.slope.y,1.L-s.block.z});
            // z_block >= z_i implies z_block >= 0 on this clipped ink.
            // Draw 3 wins every equality. Ignore the inside of this mask.
            if(!opaque.empty)ahead(opaque,s.block,a.depth,true);
            auto& fade=tmp.fade;
            fade.n=0;fade.empty=!pair;
            if(pair){
                ahead(fade,b.depth,a.depth,i==0);
                if(!fade.empty)for(int k=0;k<tmp.ink[1-i].n;++k)
                    fade.lines[fade.n++]=tmp.ink[1-i].lines[k];
            }
            Real visible=0;
            auto unblocked=[&](const Poly& p){
                ++fragments;
                // If the other ink is ahead here it cannot itself be
                // behind the block: the current ink already survived it.
                auto clear=[&](const Poly& q){visible+=measure(q);};
                const auto* overlap=cut<true>(p,fade,tmp.other,other,clear);
                if(overlap){
                    ++attenuated;
                    if(b.opacity!=1)visible+=measure(*overlap)*(1.L-b.opacity);
                }
            };
            (void)cut<true>(*domain[i],opaque,tmp.block,block,unblocked);
            result[i]=visible*a.opacity;
        }
        return {double(result[0]),double(result[1])};
    }

    void print()const{
        std::cout<<"stackClip scenes="<<scenes<<" transparent="<<transparent
                 <<" emptyDomains="<<absent<<" fullDomains="<<full<<" rangeTests="<<rangeTests
                 <<" always="<<always<<" never="<<never<<" boundsVertices="<<boundsVertices
                 <<" disjointBoxes="<<disjoint<<" activePairs="<<pairs<<" planeTies="<<ties
                 <<" unblockedPieces="<<fragments<<" attenuatedPieces="<<attenuated
                 <<" unitAreas="<<units<<" measuredAreas="<<areas<<" fanTriangles="<<triangles
                 <<" peakVertices="<<peakVertices
                 <<" scratch_B="<<sizeof(Scratch)<<" cutDistances_B="<<2*capacity*sizeof(Real)
                 <<" counters_B="<<sizeof(*this)<<'\n';
        own.print("ink");block.print("block");other.print("pair");
    }
};

inline void clipControls(){
    Clip x;
    const Matrix normal{{1,0},{0,1}},mirror{{-1,0},{0,1}};
    Scene s{};
    s.ink[0]={normal,{0,0},{.5,.5},{{0,0},.5},.5};
    s.ink[1]={mirror,{0,0},{.5,.5},{{0,0},.5},.25};
    s.normal={1,0};s.limit=-1;
    auto expect=[&](double r,double g){
        Colour v=x.solve(s);
        if(v.red!=r||v.green!=g)throw std::runtime_error("stack clip analytic control");
    };
    expect(.375,.25); // coincident green wins
    s.block={{0,0},.5};s.limit=0;
    expect(.1875,.125); // same-depth block wins half
    s.block={{2,0},.5};s.limit=1;
    expect(.28125,.1875); // block only occludes x in [0,1/4]
    s.ink[0].depth={{1,0},.5};s.ink[1].depth={{-1,0},.5};
    s.limit=-1;
    expect(.4375,.1875); // changing order
    s.block={{0,0},.5};s.limit=1;
    expect(.25,.125); // only the front ink survives either half
    s.ink[1].opacity=0;s.limit=-1;s.ink[0].depth={{2,0},.5};
    expect(.25,0); // both depth planes
    s.ink[0].depth={{0,0},0};
    s.block={{0,0},0};s.limit=.5-0x1p-48;
    expect(0x1p-49,0); // closed far plane and a tiny visible sliver
    s.limit=-1;
    s.ink[0]={normal,{-.25,0},{.25,.5},{{0,0},1},1};
    s.ink[1]={mirror,{.25,0},{.25,.5},{{0,0},1},1};
    expect(.5,.5); // disjoint interiors
    s.ink[0].map={{1,1},{-1,1}};s.ink[0].centre={};s.ink[0].radius={.5,.5};
    expect(.25,.5); // half the diamond is under opaque green
    s.normal={0,1};s.limit=0;s.block.z=1;
    expect(.125,.25);
    std::cout<<"stackClipControls tie=1 block=1 crossing=1 slab=1 sliver=1 disjoint=1 mirror=1 diamond=1\n";
}
} // namespace stack
