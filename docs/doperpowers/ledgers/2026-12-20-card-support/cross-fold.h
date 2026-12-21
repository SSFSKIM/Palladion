#pragma once
// After Crossing and CrossCuts. Same independent footprint, four depth
// lanes and half storage as Samples. Not a continuous visibility integral.
namespace stack::trial {
struct CrossFold {
    CrossCuts cuts;
    EdgeStudy edge;
private:
    struct Result {Colour c;int id;};
    enum Region {Out,In,Edge};
    // Extra proofs only on the small affine fixture. Near a transition
    // decline the shortcut; never perturb a depth or coverage comparison.
    static constexpr double guard=1e-8;
    long rows=0,requested=0,spans=0,uniform=0,rescued=0,detailed=0,emitted=0;
    long fullCalls=0,proofs=0,axes=0,bounds=0,blockTests=0,blockZ=0,inkZ=0;
    long noInk=0,hidden=0,stores=0,fractions=0,orders=0,under=0,flatLanes=0,means=0;

    static float halfStore(float x){return float(_Float16(x));}
    static bool inside(double z){return z>=0&&z<=1;}
    static double reach(P n,int width){return .5*(width*abs(n.x)+abs(n.y));}
    Region shape(const Ink& a,int width,unsigned* walls=nullptr){
        if(a.opacity==0)return Out;
        bool full=true;
        for(int k=0;k<2;++k){
            ++axes;
            P n=k?a.map.y:a.map.x;
            double r=k?a.radius.y:a.radius.x;
            const double centre=dot(n,a.centre),d=abs(centre);
            double h=width?reach(n,width)+guard:0;
            if(d>r+h)return Out;
            if(d+h>r){
                full=false;
                if(walls){
                    if(-centre+h>=r)*walls|=1u<<(2*k);
                    if( centre+h>=r)*walls|=2u<<(2*k);
                }
            }
        }
        return full?In:Edge;
    }

    // A certified strip needs just the centre predicates. On a wide
    // uncertain strip retry only the predicates that affect this result:
    // e.g. a depth-order crossing off both cards needs no subdivision.
    // width=0 means CrossCuts already certified every predicate.
    bool fixed(const Scene& s,int width,Result& out){
        ++fullCalls;
        auto slabState=[&](Plane d){
            ++bounds;
            if(!width||(!d.slope.x&&!d.slope.y))return inside(d.z)?In:Out;
            double h=reach(d.slope,width)+guard;
            return d.z+h<0||d.z-h>1?Out:d.z-h>=0&&d.z+h<=1?In:Edge;
        };
        auto wins=[&](Plane later,Plane earlier){
            ++bounds;
            auto n=later.slope-earlier.slope;
            if(!width||(!later.slope.x&&!later.slope.y&&!earlier.slope.x&&!earlier.slope.y))
                return later.z>=earlier.z?In:Out;
            double h=reach(n,width)+guard,d=later.z-earlier.z;
            return d>=h?In:d< -h?Out:Edge;
        };
        ++bounds;
        double h=width?reach(s.normal,width)+guard:0;
        Region solid=Out;
        if(s.limit>=-h){
            Region b=slabState(s.block);
            if(b!=Out)solid=s.limit<h?Edge:b;
        }
        float a[2]{};
        for(int i=0;i<2;++i){
            const auto& ink=s.ink[i];
            auto cover=shape(ink,width);
            if(cover==Out)continue;
            auto depth=slabState(ink.depth);
            if(depth==Out)continue;
            if(solid!=Out){
                auto block=wins(s.block,ink.depth);
                if(block==In&&solid==In)continue;
                if(block!=Out)return false;
            }
            if(cover==Edge||depth==Edge)return false;
            a[i]=halfStore(float(ink.opacity));++stores;
        }
        // If the block is uncertain but definitely behind all surviving
        // ink, its black paint is irrelevant. Its pick may still matter.
        if(!a[0]&&!a[1]&&solid==Edge)return false;
        int id=a[0]?1:a[1]?2:solid==In?3:0;
        if(a[0]&&a[1]){
            auto front=wins(s.ink[1].depth,s.ink[0].depth);
            if(front==Edge)return false;
            int back=front==In?0:1;
            a[back]=halfStore(a[back]*(1-a[1-back]));++under;
            id=2-back;
        }
        out={{a[0],a[1]},id};
        return true;
    }

    float layer(const Ink& a,Region cover,unsigned mask=0){
        ++stores;
        if(cover==In)return halfStore(float(a.opacity));
        ++fractions;
        double r=edge.solve(a,mask);
        if(a.opacity==1)return float(slab::stored(r));
        r=r<slab::threshold?0:r>1-slab::threshold?1:r;
        return halfStore(float(r)*float(a.opacity));
    }

    long tagOnly=0;
    Result pixel(const Scene& s,bool tag=false){
        ++detailed;
        auto block=[&](P p,double& z){
            ++blockTests;
            if(dot(s.normal,p)>s.limit)return false;
            ++blockZ;
            z=s.block.at(p);return inside(z);
        };
        unsigned walls[2]{};
        Region cover[]{shape(s.ink[0],1,&walls[0]),shape(s.ink[1],1,&walls[1])};
        if(cover[0]==Out&&cover[1]==Out){
            // The blocker is black on black. Only its lane-zero ID matters.
            ++noInk;
            double z;
            return {{},block(offsets[0],z)?3:0};
        }
        unsigned m[2]{},green=0;
        bool first=false;
        for(int k=0;k<(tag?1:4);++k){
            P p=offsets[k];
            double b=0,z[2]{};
            bool solid=block(p,b);
            if(!k)first=solid;
            unsigned bit=1u<<k;
            for(int i=0;i<2;++i)if(cover[i]!=Out){
                ++inkZ;
                z[i]=s.ink[i].depth.at(p);
                if(inside(z[i])&&(!solid||z[i]>b))m[i]|=bit;
            }
            if(m[0]&m[1]&bit){
                ++orders;
                if(z[1]>=z[0])green|=bit;
            }
        }
        // Do not clip an edge behind a *stored* opaque front. Otherwise
        // integrate the whole pixel once per eligible ink, not per lane.
        float a[2]{};
        for(int i=0;i<2;++i)if(m[i]&&cover[i]==In)a[i]=layer(s.ink[i],In);
        for(int i=0;i<2;++i)if(m[i]&&cover[i]==Edge){
            unsigned behind=i?(m[0]&m[1]&~green):green;
            if(a[1-i]==1&&behind==m[i]){++hidden;m[i]=0;continue;}
            a[i]=layer(s.ink[i],Edge,walls[i]);
        }
        for(int i=0;i<2;++i)if(!a[i])m[i]=0;
        unsigned both=m[0]&m[1];
        green&=both;
        int id=(green&1)?2:(m[0]&1)?1:(m[1]&1)?2:first?3:0;
        if(tag){++tagOnly;return {{},id};}
        // Pre-round a rear contribution once per distinct order. Keep
        // the scalar lane accumulation order even with repeated colours.
        float r=0,g=0;
        if(green){r=halfStore(a[0]*(1-a[1]));++under;}
        if(both&~green){g=halfStore(a[1]*(1-a[0]));++under;}
        auto constant=[](unsigned m){return m==0||m==15;};
        if(constant(m[0])&&constant(m[1])&&constant(green)){
            ++flatLanes;
            return {{green?r:m[0]?a[0]:0,both&&!green?g:m[1]?a[1]:0},id};
        }
        float red=0,lime=0;
        for(unsigned bit=1;bit<=8;bit<<=1){
            red+=(green&bit)?r:(m[0]&bit)?a[0]:0;
            lime+=(both&~green&bit)?g:(m[1]&bit)?a[1]:0;
        }
        ++means;
        return {{halfStore(red*.25f),halfStore(lime*.25f)},id};
    }

public:
    Colour one(const Scene& local){
        ++requested;
        return pixel(local).c;
    }
    int opening(const Scene& local){
        ++requested;
        const auto prev=inkZ;
        const auto id=pixel(local,true).id;
        slab::require(inkZ-prev<=2,"pick computed off-lane depths");
        return id;
    }
    template<class F> void row(const Scene& world,int y,F visit){
        row(world,y,0,Cards::width,visit);
    }
    template<class F> void row(const Scene& world,int y,int left,int right,F visit){
        ++rows;requested+=right-left;
        int start=left,end=left;
        Result last{};
        auto flush=[&]{
            if(end>start){++emitted;visit(start,end,last.c,last.id);}
        };
        auto emit=[&](int lo,int hi,Result v){
            if(v.id!=last.id||v.c.red!=last.c.red||v.c.green!=last.c.green){
                flush();start=lo;last=v;
            }
            end=hi;
        };
        cuts.row(world,y,left,right,[&](int lo,int hi,bool flat){
            ++spans;
            if(flat||hi-lo>1){
                proofs+=!flat;
                Result v{};
                const auto s=Crossing::local(world,{.5*(lo+hi),y+.5});
                if(fixed(s,flat?0:hi-lo,v)){
                    (flat?uniform:rescued)+=hi-lo;
                    emit(lo,hi,v);return;
                }
            }
            for(int x=lo;x<hi;++x)
                emit(x,x+1,pixel(Crossing::local(world,{x+.5,y+.5})));
        });
        flush();
    }
    void patchReport(long solves)const{
        slab::require(requested==solves&&detailed==solves&&!rows&&edge.streamed+edge.multi==fractions&&
                      means+flatLanes+noInk+tagOnly==solves,"cross patch census");
        std::cout<<"crossPatch solves="<<solves<<" axes="<<axes<<" blockTests="<<blockTests
                 <<" inkDepths="<<inkZ<<" stores="<<stores<<" fractions="<<fractions
                 <<" tagsWithInkCandidate="<<tagOnly<<" noInk="<<noInk
                 <<" streamed="<<edge.streamed<<" multi="<<edge.multi<<" walls="<<edge.walls<<'\n';
    }
    void print()const{
        slab::require(requested==uniform+rescued+detailed&&means+flatLanes+noInk+tagOnly==detailed,
                      "cross fold census");
        cuts.print();
        slab::require(edge.streamed+edge.multi==fractions,"cross edge census");
        edge.print();
        std::cout<<"crossFold rows="<<rows<<" requested="<<requested<<" spans="<<spans<<" uniformPixels="<<uniform
            <<" retrySpans="<<proofs<<" rescuedPixels="<<rescued<<" detailedPixels="<<detailed
            <<" fixedCalls="<<fullCalls<<" emitted="<<emitted<<" shapeAxes="<<axes
            <<" predicateBounds="<<bounds<<" blockTests="<<blockTests<<" blockDepths="<<blockZ
            <<" inkDepths="<<inkZ<<" orders="<<orders<<" noInk="<<noInk
            <<" hiddenEdges="<<hidden<<" layerStores="<<stores<<" fractions="<<fractions
            <<" rearHalf="<<under<<" flatLanes="<<flatLanes<<" means="<<means<<'\n';
    }
};
} // namespace stack::trial
