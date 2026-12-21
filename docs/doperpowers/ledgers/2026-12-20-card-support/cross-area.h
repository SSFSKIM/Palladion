#pragma once
// Private joint-area arm, after Crossing and CrossCuts. Resolve visibility
// against the black block first. Of the remaining inks, only the upper
// one can attenuate the lower one. Never multiply two fractional areas.
namespace stack::trial {
struct CrossArea {
    CrossCuts cuts;
private:
    Rings<double> joint;
    long rows=0,uniformSpans=0,uniformPixels=0,mixedSpans=0,mixedPixels=0;
    long centreTests=0,extrema=0,constant=0,single=0,shared=0,order=0;
    long blockJoint=0,pairJoint=0,orderJoint=0,opaque=0;
    long ramps=0,caps=0,polygons=0,clips=0,vertices=0,hits=0,triangles=0;
    long areaReads=0,writes=0,rejects=0;

    static Colour over(double r,double g,bool greenFront){
        return greenFront?Colour{r*(1-g),g}:Colour{r,g*(1-r)};
    }
    static Plane ahead(Plane later,Plane earlier){
        return {later.slope-earlier.slope,later.z-earlier.z};
    }
    // A certified strip has no interior event. A single centre suffices
    // even on a constant equality (closed slab, later draw wins).
    Colour fixed(const Scene& s){
        auto inside=[&](double d){++centreTests;return d>=0;};
        const bool block=inside(s.limit)&&inside(s.block.z)&&inside(1-s.block.z);
        auto ink=[&](const Ink& a){
            if(!a.opacity||!a.radius.x||!a.radius.y||
               !inside(a.depth.z)||!inside(1-a.depth.z)||
               (block&&inside(s.block.z-a.depth.z))||
               !inside(a.radius.x-abs(dot(a.map.x,a.centre)))||
               !inside(a.radius.y-abs(dot(a.map.y,a.centre))))return 0.;
            return a.opacity;
        };
        const double r=ink(s.ink[0]),g=ink(s.ink[1]);
        return over(r,g,inside(s.ink[1].depth.z-s.ink[0].depth.z));
    }

    // Sign on the unit aperture up to measure-zero boundaries. Check the
    // inclusive side first for coplanar layers and constant slab faces.
    int sign(Plane p){
        ++extrema;
        const double h=.5*(abs(p.slope.x)+abs(p.slope.y));
        return p.z>=h?1:p.z<=-h?-1:0;
    }
    struct Region {
        // Six own walls, then up to three possible block walls.
        struct Wall {P slope;double z;};
        Wall walls[9];
        int n=0;
        bool outside=false;
        bool full()const{return n==0;}
        bool empty()const{return n<0;}
        bool same(const Region& b)const{
            if(n!=b.n||outside!=b.outside)return false;
            for(int i=0;i<n;++i){
                const Wall a=walls[i],v=b.walls[i];
                if(a.z!=v.z||a.slope.x!=v.slope.x||a.slope.y!=v.slope.y)return false;
            }
            return true;
        }
    };
    // Return false only for a potentially nonconvex difference between
    // two partial sets. Otherwise the visible mark is empty, full, one
    // convex region or the complement of one convex region.
    bool visible(Region& m,const Ink& a,const Scene& s){
        auto add=[&](Plane h){
            const int side=sign(h);
            if(!side)m.walls[m.n++]={h.slope,h.z};
            return side>=0;
        };
        auto axis=[&](P p,double r){
            const double d=dot(p,a.centre);
            return add({p,r-d})&&add({p*(-1),r+d});
        };
        if(!a.opacity||!a.radius.x||!a.radius.y||
           !axis(a.map.x,a.radius.x)||!axis(a.map.y,a.radius.y)||
           !add(a.depth)||!add({a.depth.slope*(-1),1-a.depth.z})){
            m.n=-1;return true;
        }
        const int own=m.n;
        // On the mark, zBlock >= zInk already implies zBlock >= 0.
        if(!add({s.normal*(-1),s.limit})||!add({s.block.slope*(-1),1-s.block.z})||
           !add(ahead(s.block,a.depth))){
            m.n=own; // at least one necessary blocker condition impossible
        }else if(m.n==own){
            m.n=-1;
        }else if(m.n==own+1){
            const auto h=m.walls[own];
            m.walls[own]={h.slope*(-1),-h.z};
        }else if(!own){
            m.outside=true;
        }else return false;
        return true;
    }

    struct Areas {double yes,no;};
    // Uniform square projected onto a normal: trapezoidal density.
    // Integrate the smaller tail directly, including an axis-aligned cut.
    Areas line(Plane p){
        double a=abs(p.slope.x),b=abs(p.slope.y);
        if(a<b)std::swap(a,b);
        const double d=abs(p.z),w=.5*(a+b)-d;
        double tail;
        if(w>=b){++ramps;tail=(.5*a-d)/a;}
        else{++caps;tail=.5*(w/a)*(w/b);}
        return p.z<0?Areas{tail,1-tail}:Areas{1-tail,tail};
    }

    struct Fan {
        int n=0;
        P origin{},last{};
        double twice=0;
        void push(P p){
            if(!n)origin=p;
            if(n>=2)twice+=cross(last-origin,p-origin);
            last=p;++n;
        }
    };
    // For a corner or clipped strip, start each output one slot before
    // its input. On a convex ring any prefix emits at most one vertex
    // more than it consumes. The last input is saved before the walk.
    // At most six mark cuts + one inverted block wall, or three block
    // cuts alone. Accumulate discarded pieces too, preserving thin gaps.
    struct Scratch {P v[4+7];Fan fan;};
    Areas polygon(const Region& m){
        ++polygons;
        Scratch tmp;
        int begin=m.n,end=begin;
        if(begin>7)throw std::runtime_error("cross area wall bound");
        for(P p:corners)tmp.v[end++]=p*.5;
        auto& fan=tmp.fan;
        auto measure=[&](){
            if(fan.n>2)triangles+=fan.n-2;
            return .5*abs(fan.twice);
        };
        double outside=0;
        for(int k=0;k<m.n;++k){
            const Plane h{m.walls[k].slope,m.walls[k].z};
            ++clips;vertices+=end-begin+1;
            P u=tmp.v[end-1];
            const double last=h.at(u);
            double x=last;
            int out=begin-1;
            fan={};
            for(int j=begin;j<end;++j){
                const P v=tmp.v[j];
                const double y=j+1==end?last:h.at(v);
                auto keep=[&](P p){
                    if(out>j)throw std::runtime_error("cross area nonconvex prefix");
                    tmp.v[out++]=p;
                };
                if((x<0&&y>0)||(x>0&&y<0)){
                    ++hits;
                    const P p=abs(x)<abs(y)?u+(v-u)*(x/(x-y)):v+(u-v)*(y/(y-x));
                    keep(p);fan.push(p);
                }
                if(y>=0)keep(v);
                if(y<=0)fan.push(v);
                u=v;x=y;
            }
            writes+=out-(begin-1);rejects+=fan.n;
            outside+=measure();
            --begin;end=out;
            if(end-begin<3)break;
        }
        fan={};
        areaReads+=end-begin;
        for(int i=begin;i<end;++i)fan.push(tmp.v[i]);
        const double inside=measure();
        return m.outside?Areas{outside,inside}:Areas{inside,outside};
    }
    static Colour mix(Colour a,Colour b,Areas w){
        return {a.red*w.yes+b.red*w.no,a.green*w.yes+b.green*w.no};
    }
    bool simple(const Scene& s,Colour& out){
        Region a,b;
        const auto& r=s.ink[0];
        const auto& g=s.ink[1];
        if(!visible(a,r,s)||!visible(b,g,s)){++blockJoint;return false;}
        const Plane green=ahead(g.depth,r.depth);
        const int front=a.empty()||b.empty()?1:sign(green);
        if(!front){
            if(!a.full()||!b.full()){++orderJoint;return false;}
            ++order;
            out=mix(over(r.opacity,g.opacity,true),over(r.opacity,g.opacity,false),line(green));
            return true;
        }
        if(front>0&&b.full()&&g.opacity==1&&a.n>0){a.n=-1;++opaque;}
        if(front<0&&a.full()&&r.opacity==1&&b.n>0){b.n=-1;++opaque;}
        const auto yes=over(a.empty()?0:r.opacity,b.empty()?0:g.opacity,front>0);
        if(a.n<=0&&b.n<=0){++constant;out=yes;return true;}
        if(a.n>0&&b.n>0){
            if(!a.same(b)){++pairJoint;return false;}
            ++shared;
        }else ++single;
        const auto no=over(a.full()?r.opacity:0,b.full()?g.opacity:0,front>0);
        const auto& m=a.n>0?a:b;
        out=mix(yes,no,m.n==1?line({m.walls[0].slope,m.walls[0].z}):polygon(m));
        return true;
    }
public:
    template<class F> void row(const Scene& world,int y,F visit){
        ++rows;
        cuts.row(world,y,[&](int lo,int hi,bool uniform){
            if(uniform){
                ++uniformSpans;uniformPixels+=hi-lo;
                visit(lo,hi,fixed(Crossing::local(world,{lo+.5,y+.5})));
                return;
            }
            ++mixedSpans;mixedPixels+=hi-lo;
            for(int x=lo;x<hi;++x){
                const auto s=Crossing::local(world,{x+.5,y+.5});
                Colour colour;
                if(!simple(s,colour))colour=joint.solve(s);
                visit(x,x+1,colour);
            }
        });
    }
    void print()const{
        const long rings=blockJoint+orderJoint+pairJoint;
        if(rows*Cards::width!=uniformPixels+mixedPixels||
           mixedPixels!=constant+single+shared+order+rings||
           ramps+caps+polygons!=single+shared+order)throw std::runtime_error("cross area account");
        std::cout<<"crossArea rows="<<rows<<" uniformSpans="<<uniformSpans
                 <<" uniformPixels="<<uniformPixels<<" mixedSpans="<<mixedSpans
                 <<" mixedPixels="<<mixedPixels<<" centreTests="<<centreTests
                 <<" extrema="<<extrema<<" mixedFixed="<<constant<<" opaquePruned="<<opaque
                 <<" single="<<single<<" shared="<<shared<<" orderOnly="<<order
                 <<" joint="<<rings<<" blockJoint="<<blockJoint<<" pairJoint="<<pairJoint
                 <<" orderJoint="<<orderJoint<<'\n';
        std::cout<<"crossAreaCuts ramps="<<ramps<<" caps="<<caps<<" polygons="<<polygons
                 <<" clips="<<clips<<" clipReads="<<vertices<<" distances="<<vertices-clips
                 <<" keptWrites="<<writes<<" rejected="<<rejects<<" areaReads="<<areaReads
                 <<" intersections="<<hits
                 <<" triangles="<<triangles<<" regions_B="<<2*sizeof(Region)
                 <<" polygon_B="<<sizeof(Scratch)<<'\n';
        cuts.print();joint.print();
    }
};

// Exact controls at the first pixel of row zero; no reference solver.
inline void crossAreaControls(){
    CrossArea work;
    Scene s{};
    s.ink.fill(Ink{slab::identity,{.5,.5},{2,2},{{0,0},.5},1});
    s.normal={1,0};s.limit=-1;
    auto expect=[&](double r,double g){
        int next=0;
        work.row(s,0,[&](int lo,int hi,Colour c){
            if(next!=lo||lo>=hi||(!lo&&(c.red!=r||c.green!=g)))
                throw std::runtime_error("cross area row control");
            next=hi;
        });
        if(next!=Cards::width)throw std::runtime_error("cross area incomplete");
    };
    auto& a=s.ink[0];
    auto& b=s.ink[1];
    expect(0,1); // later draw owns a coplanar tie
    b.depth={{.25,.25},.125};
    expect(.875,.125); // green wins the x+y >= 1.5 corner
    b.depth=a.depth;a.opacity=.5;b.opacity=.25;
    s.limit=.75;s.block={{-1,0},1.5};
    expect(.28125,.1875); // shared block only on .5 <= x <= .75
    s.limit=.25;
    expect(.375,.25); // two partial blocker conditions, empty intersection
    b.opacity=0;s.block=a.depth;s.limit=.5;
    a.map=slab::mirror;a.centre={.375,.375};a.radius={.375,.375};
    expect(.09375,0); // .25 by .75 remains, half opacity
    a.radius={2,2};s.limit=1-0x1p-46;
    expect(0x1p-47,0);
    std::cout<<"crossAreaControls tie=1 order=1 shared=1 empty=1 mirror=1 sliver=1\n";
}
} // namespace stack::trial
