#pragma once
namespace stack::trial {
// A one-wall cut through the unit square. Compare the analytic
// projection against the actual stored alpha, including the snap.
struct EdgeStudy {
    static double ramp(P n,double distance){
        auto a=abs(n.x),b=abs(n.y);
        if(a<b)std::swap(a,b);
        const double d=abs(distance),w=.5*(a+b)-d;
        if(w<=0)return distance>0?1.:0.;
        const double tail=w>=b?(.5*a-d)/a:.5*(w/a)*(w/b);
        return distance<0?tail:1-tail;
    }
    long streamed=0,multi=0,walls=0,vertices=0,intersections=0,triangles=0;
    // Four initial vertices; each convex cut can add at most one.
    // The final cut feeds the fan directly, in the original cyclic
    // order, even for a mirrored basis. Distances equal to zero stay in.
    struct Ring {
        P data[8];
        int n=0;
        void push(P p){
            slab::require(n<8,"cross ring overflow");
            data[n++]=p;
        }
    };
    struct Fan {
        P first{},prev{};
        double sum=0;
        int n=0;
        void push(P p){
            if(!n)first=p;
            if(n>=2)sum+=cross(prev-first,p-first);
            prev=p;++n;
        }
    };
    template<class Output> void clip(const Ring& in,P n,double r,Output& out){
        ++walls;vertices+=in.n;
        if(!in.n)return;
        P u=in.data[0];
        double d=dot(n,u)-r;
        for(int i=1;i<=in.n;++i){
            const P v=in.data[i==in.n?0:i];
            const double e=dot(n,v)-r;
            if(d<=0)out.push(u);
            if((d<=0)!=(e<=0)){
                ++intersections;out.push(u+(v-u)*(d/(d-e)));
            }
            u=v;d=e;
        }
    }
    // Bits in scalar clip order +X, -X, +Y, -Y. The caller proves
    // omitted walls contain the entire aperture with a margin.
    double solve(const Ink& ink,unsigned mask){
        slab::require(mask&&mask<16,"missing crossing wall");
        const Pose h{ink.map,ink.centre,{}};
        const P centre=h.at({}),dx=h.slope({},{1,0}),dy=h.slope({},{0,1});
        Ring rings[2];
        for(P c:corners)rings[0].push(centre+(dx*c.x+dy*c.y)*.5);
        int current=0;
        if(std::has_single_bit(mask))++streamed;else ++multi;
        constexpr P normals[]={{1,0},{-1,0},{0,1},{0,-1}};
        Fan fan;
        while(mask){
            const P n=normals[std::countr_zero(mask)];
            const double r=abs(dot(n,ink.radius));
            mask&=mask-1;
            if(!mask)clip(rings[current],n,r,fan);
            else{
                rings[1-current].n=0;
                clip(rings[current],n,r,rings[1-current]);
                current=1-current;
            }
        }
        triangles+=max(0,fan.n-2);
        return .5*abs(fan.sum/cross(dx,dy));
    }
    void print()const{
        std::cout<<"crossEdge streamed="<<streamed<<" multi="<<multi<<" walls="<<walls
                 <<" vertices="<<vertices<<" intersections="<<intersections<<" triangles="<<triangles
                 <<" workspace_B="<<2*sizeof(Ring)+sizeof(Fan)<<'\n';
    }
    static void controls(){
        EdgeStudy fast;
        long cases=0,changed=0;
        for(int i=0;i<257;++i){
            const double t=.01+i*.006;
            const P n={cos(t),sin(t)};
            for(double target:{slab::threshold,1-slab::threshold,.5+0x1p-12,.25+0x1p-13}){
                const auto a=max(n.x,n.y),b=min(n.x,n.y);
                const double tail=min(target,1-target);
                const double d=tail>=.5*b/a?a*(.5-tail):.5*(a+b)-std::sqrt(2*a*b*tail);
                const Pose h{{n,{-n.y,n.x}},n*(-2.),{}};
                const auto centre=h.at({});
                const double r=centre.x+(target>.5?d:-d);
                for(double x:{std::nextafter(r,0.),r,std::nextafter(r,4.)}){
                    const auto reference=fraction(h,{},{x,4});
                    const auto value=ramp(n,x-centre.x);
                    const Ink ink{h.a,h.centre,{x,4},{},1};
                    slab::require(reference==fast.solve(ink,1),"streamed snap disagreement");
                    ++cases;
                    changed+=slab::stored(reference)!=slab::stored(value);
                }
            }
        }
        std::cout<<"crossEdgeControls probes="<<cases<<" unguardedDiff="<<changed<<'\n';
        slab::require(changed>0,"snap control lost sensitivity");
        // Two corners or a thin strip can require all four walls.
        for(Matrix m:{slab::identity,slab::mirror,Matrix{{1,.25},{-.125,1}}})
            for(P r:{P{.125,.25},P{.5,.5},P{.75,.25}})
                for(int i=-8;i<=8;++i){
                    const Ink a{m,{i/8.,-i/16.},r,{},1};
                    slab::require(fast.solve(a,15)==fraction({m,a.centre,{}},{},r),
                                  "multiple-wall fan disagreement");
                }
        fast.print();
    }
};
} // namespace stack::trial
