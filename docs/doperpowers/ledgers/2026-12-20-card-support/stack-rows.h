#pragma once
// Private exact optimization of Samples::solve on the fixed Cards
// fixture. This does NOT implement the alternative joint-area policy.
namespace stack::trial {
class ModelRows {
    static constexpr int width=Cards::width;
    struct Span {
        int lo=0,hi=width; // x + .5 satisfies every restriction
        void restrict(double a,double b){
            if(a==0){
                if(b<0)hi=0;
                return;
            }
            const double k=std::clamp(b/a-.5,-1.,double(width));
            if(a>0)hi=min(hi,1+int(std::floor(k)));
            else lo=max(lo,int(std::ceil(k)));
        }
        bool has(int x)const{return x>=lo&&x<hi;}
    };
    struct Cover {Span outer,inner;};
    // A pose has three pairs of intervals, each possibly empty.
    // At most twelve endpoints and both row limits.
    struct Cuts {
        int x[14]{0,width},n=2;
        void add(Span s){
            if(s.lo<s.hi){x[n++]=s.lo;x[n++]=s.hi;}
        }
    };
    static constexpr double slack=1e-8; // fixture scale, not a device tolerance
    struct Billing {
        long rows=0,planes=0,spans=0,constant=0,detailed=0;
        long flatSpans=0,zeroSpans=0,differenceWrites=0,tagged=0;
    } bill[2];
    Samples model[2];

    static Cover mark(const Ink& ink,double y){
        Cover c;
        for(int k=0;k<2;++k){
            const P n=k?ink.map.y:ink.map.x;
            const double r=k?ink.radius.y:ink.radius.x;
            const double d=dot(n,ink.centre)-n.y*y;
            const double halfWidth=(abs(n.x)+abs(n.y))*.5+slack;
            for(double sign:{-1.,1.}){
                c.outer.restrict(sign*n.x,r+halfWidth+sign*d);
                c.inner.restrict(sign*n.x,r-halfWidth+sign*d);
            }
        }
        return c;
    }
    static Cover blocker(const Scene& s,double y){
        Cover c;
        const auto n=s.normal;
        const double d=s.limit-n.y*y;
        const double h=(abs(n.x)+abs(n.y))*.5+slack;
        c.outer.restrict(n.x,d+h);
        c.inner.restrict(n.x,d-h);
        return c;
    }
    // These four constant cases rely on the fixed ordering and full
    // opacity, NOT on coverage alpha being an opening pick test.
    static int fixed(int x,Cover a,Cover b,Cover block){
        if(block.inner.has(x))return 3;
        if(block.outer.has(x))return -1;
        if(b.inner.has(x))return 2;
        if(b.outer.has(x))return -1;
        if(a.inner.has(x))return 1;
        return a.outer.has(x)?-1:0;
    }
public:
    void emit(const Scene& s,int y,bool opening,auto consume){
        auto& cost=bill[opening];
        auto& sample=model[opening];
        ++cost.rows;
        const auto a=mark(s.ink[0],y+.5),b=mark(s.ink[1],y+.5),o=blocker(s,y+.5);
        cost.planes+=18;
        Cuts cuts;
        for(const auto& c:{a,b,o}){cuts.add(c.outer);cuts.add(c.inner);}
        std::sort(cuts.x,cuts.x+cuts.n);
        for(int k=1;k<cuts.n;++k){
            const int lo=cuts.x[k-1],hi=cuts.x[k];
            if(lo==hi)continue;
            ++cost.spans;
            int id=fixed(lo,a,b,o);
            if(id>=0){
                cost.constant+=hi-lo;
                ++cost.flatSpans;
                consume(lo,hi,Colour{double(id==1),double(id==2)},id);
            }else for(int x=lo;x<hi;++x){
                ++cost.detailed;
                auto c=sample.solve(Cards::local(s,{x+.5,y+.5}));
                consume(x,x+1,c,sample.pick());
            }
        }
    }

    void record(bool opening,int n,bool black){
        auto& c=bill[opening];
        if(opening)c.tagged+=n;
        else if(black)++c.zeroSpans;
        else c.differenceWrites+=2;
    }
    void print(bool same)const{
        for(int j=0;j<=1;++j){
            const auto& c=bill[j];
            if(c.rows*width!=c.constant+c.detailed)throw std::runtime_error("row account");
            std::cout<<"modelRow same="<<same<<" opening="<<j<<" rows="<<c.rows
                     <<" planes="<<c.planes<<" intervals="<<c.spans<<" fixedSpans="<<c.flatSpans
                     <<" uniform="<<c.constant<<" detailed="<<c.detailed<<" skippedBlack="<<c.zeroSpans
                     <<" diffWrites="<<c.differenceWrites<<" tags="<<c.tagged
                     <<" cuts_B="<<sizeof(Cuts)<<" bounds_B="<<3*sizeof(Cover)<<'\n';
        }
    }
};

inline void modelStudy(){
    constexpr int w=Cards::width,h=Cards::height;
    for(bool same:{false,true}){
        ModelRows work;
        Samples audit;
        long omitted=0,held=0,checks=0,positions=0,nontrivial=0;
        for(int f=0;f<Cards::frames;++f)for(int y=0;y<h;++y){
            // The sample model emits nonnegative half values <=1.
            // Each is an integer multiple of 2^-24. Every signed
            // endpoint sum and prefix here is far below 2^53 units.
            std::array<Colour,w+1> changes{};
            std::array<int,w> tags;
            std::array<Colour,w> expected{}; // independent audit
            std::array<int,w> first{};
            for(int k=-1;k<8;++k){
                const bool opening=k<0;
                const double time=(f+(opening?0:(k+.5)/8))/Cards::frames;
                const auto world=Cards::pose(same,time);
                int next=0;
                work.emit(world,y,opening,[&](int l,int r,Colour c,int id){
                    if(next!=l||l>=r||r>w)throw std::runtime_error("row partition");
                    next=r;
                    const bool black=c.red==0&&c.green==0;
                    work.record(opening,r-l,black);
                    if(opening)std::fill(tags.begin()+l,tags.begin()+r,id);
                    else if(!black){
                        changes[l].red+=c.red;changes[l].green+=c.green;
                        changes[r].red-=c.red;changes[r].green-=c.green;
                        nontrivial+=r-l;
                    }
                    // Compare the entire span, including the precise
                    // endpoints claimed constant. Never choose work
                    // from a result of this dense pass.
                    for(int x=l;x<r;++x){
                        const auto q=audit.solve(Cards::local(world,{x+.5,y+.5}));
                        if(q.red!=c.red||q.green!=c.green||audit.pick()!=id)
                            throw std::runtime_error("model span differs from scalar");
                        if(opening)first[x]=audit.pick();
                        else{
                            expected[x].red+=q.red/8;expected[x].green+=q.green/8;
                            if(!k)omitted+=audit.pick()!=first[x];
                        }
                        ++checks;
                    }
                });
                if(next!=w)throw std::runtime_error("incomplete scan");
            }
            Colour sum{};
            for(int x=0;x<=w;++x){
                sum.red+=changes[x].red;sum.green+=changes[x].green;
                if(x==w){
                    if(sum.red||sum.green)throw std::runtime_error("unclosed spans");
                    break;
                }
                if(sum.red/8!=expected[x].red||sum.green/8!=expected[x].green||tags[x]!=first[x])
                    throw std::runtime_error("row exposure drift");
                ++positions;held+=tags[x]==3;
            }
        }
        work.print(same);
        std::cout<<"modelExact same="<<same<<" positions="<<positions<<" poseChecks="<<checks
                 <<" nonBlackSteps="<<nontrivial<<" openingBlock="<<held<<" firstMidpointPickDrift="<<omitted
                 <<" prefixAdds="<<(w+1)*h*Cards::frames<<" rowDelta_B="<<(w+1)*sizeof(Colour)
                 <<" tag_B="<<w*sizeof(int)<<" mismatches=0\n";
    }
    std::cout<<"modelPASS orders=2 aperture=unmodified\n";
}
} // namespace stack::trial
