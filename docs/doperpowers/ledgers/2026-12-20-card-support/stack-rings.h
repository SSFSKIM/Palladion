#pragma once
// Joint-area quality arm only. A cut consumes one convex ring in place.
// Its discarded arc streams into the next ring or directly into an area
// sum. The two partial regions never need simultaneous full partitions.
namespace stack::trial {
template<class Real> class Rings {
    static constexpr int capacity=24;
    struct XY {Real x,y;};
    struct Ring {
        XY points[capacity];
        int head=0,n=0;
        int index(int i)const{return i>=capacity?i-capacity:i;}
        XY last()const{return points[index(head+n-1)];}
        XY pop(){
            const auto x=points[head];head=index(head+1);--n;
            return x;
        }
        void push(XY x){
            if(n==capacity)throw std::runtime_error("convex ring overflow");
            points[index(head+n++)]=x;
        }
    };
    struct Fan {
        XY origin{},prev{};
        int n=0;
        Real sum=0;
        void push(XY p){
            if(n==0)origin=p;
            if(n>=2)sum+=(prev.x-origin.x)*(p.y-origin.y)-(prev.y-origin.y)*(p.x-origin.x);
            ++n;prev=p;
        }
        Real area()const{return abs(sum)*Real(.5);}
    };
    struct Drop { void push(XY){} };
    struct Wall {
        Real x,y,c;
        Real at(XY v)const{return x*v.x+y*v.y+c;}
    };
    struct Workspace {Ring own,piece;Fan fan;};
    long scenes=0,extrema=0,cuts=0,reads=0,distances=0,kept=0,rejected=0,hits=0;
    long peak=0,areas=0,areaReads=0,blockPieces=0;
    static Wall wall(double x,double y,double c){return {Real(x),Real(y),Real(c)};}
    static Wall ahead(Plane a,Plane b,bool later){
        // Form coefficients before narrowing. A coplanar tie is not
        // an equality line; it owns a whole region on exactly one side.
        if(a.slope.x==b.slope.x&&a.slope.y==b.slope.y&&a.z==b.z)
            return {0,0,Real(later?1:-1)};
        return wall(a.slope.x-b.slope.x,a.slope.y-b.slope.y,a.z-b.z);
    }

    // For genuine cuts the two streams receive the same intersection
    // once. A zero endpoint goes to both arcs. Treat an all-zero wall
    // as all inside, before examining any endpoints.
    template<class Sink> bool split(Ring& ring,Wall h,Sink& out){
        peak=max(peak,long(ring.n));
        ++extrema;
        const auto reach=(abs(h.x)+abs(h.y))*Real(.5);
        if(h.c>=reach)return true;
        if(h.c<=-reach){
            if constexpr(!std::is_same_v<Sink,Drop>){
                reads+=ring.n;rejected+=ring.n;
                while(ring.n)out.push(ring.pop());
            }
            ring.n=0;return false;
        }
        ++cuts;
        auto a=ring.last();
        const Real last=h.at(a);
        Real da=last;
        const int n=ring.n;
        distances+=n;reads+=n+1;
        for(int i=0;i<n;++i){
            const auto b=ring.pop();
            const Real db=i==n-1?last:h.at(b);
            if((da<0&&db>0)||(da>0&&db<0)){
                auto u=a,v=b;
                auto x=da,y=db;
                if(abs(x)>abs(y)){std::swap(x,y);std::swap(u,v);}
                const Real t=x/(x-y);
                const XY p{u.x+(v.x-u.x)*t,u.y+(v.y-u.y)*t};
                ring.push(p);out.push(p);
                ++kept;++hits;
                if constexpr(!std::is_same_v<Sink,Drop>)++rejected;
            }
            if(db>=0){ring.push(b);++kept;}
            if constexpr(!std::is_same_v<Sink,Drop>){
                if(db<=0){out.push(b);++rejected;}
            }
            peak=max(peak,long(ring.n));
            a=b;da=db;
        }
        return ring.n>=3;
    }
    // Emit six half-planes lazily. Stop at the first empty region.
    static bool bounds(const Ink& ink,auto take){
        auto axis=[&](P n,double r){
            const auto c=dot(n,ink.centre);
            return take(wall(n.x,n.y,r-c))&&take(wall(-n.x,-n.y,r+c));
        };
        const auto& z=ink.depth;
        return axis(ink.map.x,ink.radius.x)&&axis(ink.map.y,ink.radius.y)&&
            take(wall(z.slope.x,z.slope.y,z.z))&&take(wall(-z.slope.x,-z.slope.y,1-z.z));
    }
    Real measure(Ring& r,Fan& fan){
        ++areas;areaReads+=r.n;
        fan={};
        while(r.n)fan.push(r.pop());
        return fan.area();
    }
    Real layer(const Scene& s,int i,Workspace& work){
        auto& src=work.own;
        auto& piece=work.piece;
        auto& fan=work.fan;
        const auto& a=s.ink[i];
        const auto& b=s.ink[1-i];
        if(!a.opacity||!a.radius.x||!a.radius.y)return 0;
        src.n=0;
        for(auto p:corners)src.push({Real(.5*p.x),Real(.5*p.y)});
        Drop drop;
        if(!bounds(a,[&](Wall h){return split(src,h,drop);}))return 0;
        Real sum=0;
        auto visible=[&](Ring& r){
            ++blockPieces;
            auto fade=[&](Wall h){
                fan={};
                const bool more=split(r,h,fan);
                if(fan.n>=3){++areas;sum+=fan.area();}
                return more;
            };
            if(!b.opacity||!b.radius.x||!b.radius.y)sum+=measure(r,fan);
            else if(fade(ahead(b.depth,a.depth,i==0))&&bounds(b,fade)&&b.opacity!=1)
                sum+=measure(r,fan)*Real(1-b.opacity);
        };
        auto block=[&](Wall h){
            // Fast full rejection of the blocker can hand the live
            // ring directly to the attenuator with no vertex copy.
            if(h.c<0&&h.c<=-(abs(h.x)+abs(h.y))*Real(.5)){
                ++extrema;visible(src);return false;
            }
            piece.n=0;
            const bool more=split(src,h,piece);
            if(piece.n>=3)visible(piece);
            return more;
        };
        if(block(wall(-s.normal.x,-s.normal.y,s.limit))&&
           block(wall(-s.block.slope.x,-s.block.slope.y,1-s.block.z)))
            (void)block(ahead(s.block,a.depth,true));
        return Real(a.opacity)*sum;
    }
public:
    Colour solve(const Scene& s){
        Workspace w;
        ++scenes;
        return {double(layer(s,0,w)),double(layer(s,1,w))};
    }
    void print()const{
        std::cout<<"stackRings precision="<<8*sizeof(Real)<<" scenes="<<scenes
                 <<" workspace_B="<<sizeof(Workspace)<<" peakSourceQueue="<<peak
                 <<" extrema="<<extrema<<" cuts="<<cuts<<" distances="<<distances
                 <<" sourceReads="<<reads<<" keptWrites="<<kept<<" discardedEmits="<<rejected
                 <<" intersections="<<hits<<" pieces="<<blockPieces<<" areas="<<areas
                 <<" areaReads="<<areaReads<<'\n';
    }
};
} // namespace stack::trial

namespace stack::trial {
inline void ringStudy() {
    Rings<float> small;
    Rings<double> wide;
    Reference ref;
    long collapsed=0,levels=0;
    double smallPeak=0,widePeak=0;
    auto compare=[&](const Scene& v){
        const auto x=ref.solve(v),a=small.solve(v),b=wide.solve(v);
        close(x,b);
        const double f=max(abs(x.red-a.red),abs(x.green-a.green));
        const double d=max(abs(x.red-b.red),abs(x.green-b.green));
        smallPeak=max(smallPeak,f);widePeak=max(widePeak,d);
        if(!(f<1e-5))throw std::runtime_error("large float drift");
        collapsed+=(x.red>0&&a.red==0)||(x.green>0&&a.green==0);
        levels+=slab::grey(x.red)!=slab::grey(a.red)||slab::grey(x.green)!=slab::grey(a.green);
        return std::array<Colour,3>{x,a,b};
    };
    for(int m=0;m<4;++m){
        Error s,w;
        for(int f=0;f<96;++f){
            std::array<Colour,3> frame{};
            for(int k=0;k<8;++k){
                const auto colours=compare(moving(m,(8*f+k+.5)/768));
                for(int j=0;j<3;++j){
                    frame[j].red+=colours[j].red/8;
                    frame[j].green+=colours[j].green/8;
                }
            }
            s.add(frame[1],frame[0]);w.add(frame[2],frame[0]);
        }
        std::cout<<"stackRingSweep path="<<m;
        s.print("float",96);w.print("double",96);std::cout<<'\n';
    }
    small.print();wide.print();
    std::cout<<"stackRingMotion poses=3072 collapsed="<<collapsed<<" poseCodes="<<levels
             <<" floatMax="<<smallPeak<<" doubleMax="<<widePeak<<'\n';
    // Stress angle, depth ties, thin marks and different signs of
    // the blocker. Everything is dyadic apart from intersections.
    for(int i=0;i<1024;++i){
        auto v=halves(i&1);
        auto n=[&](int a){return ((i*a)%97-48)/64.;};
        v.ink[0].centre={n(17),n(5)};
        v.ink[1].centre={n(13),n(23)};
        v.ink[0].map={{1,n(41)},{n(37),i&2?-1.:1.}};
        v.ink[1].map={{n(7),-1},{1,n(43)}};
        v.ink[0].radius={i&4?.5:.03125,.375};
        v.ink[1].radius={.5,i&8?.0625:.75};
        v.ink[1].opacity=(i%8+1)/8.;
        v.ink[0].depth={{n(29),n(47)},.5+n(31)};
        v.ink[1].depth=i&16?v.ink[0].depth:Plane{{n(11),n(19)},.5+n(53)};
        v.normal={n(71),n(59)};v.limit=n(67);
        v.block=i&32?v.ink[1].depth:Plane{{n(73),n(79)},.5+n(61)};
        compare(v);
    }
    auto thin=halves(false);
    thin.ink[1].opacity=0;
    thin.limit=-0x1p-46;
    // The last 2^-46 strip of the left half ends at x=0; shift it
    // to x=.5 so float cannot distinguish the two edges.
    thin.ink[0].centre.x=.25;
    thin.limit+=.5;
    const auto last=compare(thin);
    if(last[0].red!=0x1p-46||last[2].red!=last[0].red||last[1].red!=0)
        throw std::runtime_error("missing precision control");
    std::cout<<"stackRingStress extra=1025 cumulativeCollapsed="<<collapsed
             <<" cumulativePoseCodes="<<levels<<" floatMax="<<smallPeak
             <<" doubleMax="<<widePeak<<" sliver="<<last[0].red<<'\n';
    // Probe both sides of quantization thresholds, not another
    // random sweep. A lost sliver alone need not move an RGB8 code.
    long differing=0;
    for(int code=0;code<255;++code){
        const double level=(code+.5)/255;
        const double mid=level<=.04045?level/12.92:std::pow((level+.055)/1.055,2.4);
        for(int sign:{-1,1}){
            auto edge=halves(false);
            edge.ink[0].centre={};
            edge.ink[0].radius.x=.5*(mid+sign*0x1p-36);
            edge.ink[1].opacity=0;
            const auto arms=compare(edge);
            const auto expected=code+(sign>0);
            if(slab::grey(arms[0].red)!=expected||slab::grey(arms[2].red)!=expected)
                throw std::runtime_error("double quantization sides");
            differing+=slab::grey(arms[1].red)!=expected;
        }
    }
    std::cout<<"stackRingThreshold probes=510 floatDiff="<<differing<<" doubleDiff=0\n";
    std::cout<<"stackRingPASS comparisons=4607\n";
}
} // namespace stack::trial
