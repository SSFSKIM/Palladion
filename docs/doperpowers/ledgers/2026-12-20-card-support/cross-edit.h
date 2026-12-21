#pragma once
// Private CPU comparison after Crossing and CrossFold. Samples' centre
// coverage + per-lane depth model, not the alternative joint-area policy.
#include <array>
#include <bit>
#include <cstdint>

namespace stack::trial {
struct CrossEdit {
private:
    using Word=std::uint64_t;
    using I=std::int64_t;
    static constexpr int w=Cards::width,h=Cards::height,frames=Cards::frames;
    static constexpr Word full=(Word{1}<<w)-1;
    static constexpr I unit=I{1}<<24;
    static constexpr Word mask=(Word{1}<<28)-1;
    using Row=std::array<Word,w>;
    using Film=std::array<Row,h*frames>;
    using Holds=std::array<Word,h*frames>;
    using Schedule=std::array<Scene,9>; // eight midpoints, then true opening
    enum Kind {Same,Rim,All};
    using Route=std::array<Kind,9>;
    struct Meter {
        long unchanged=0,moved=0,fallback=0,rows=0,axes=0,empty=0,interior=0;
        long walls=0,divisions=0,clipped=0,blocked=0;
        long selected=0,openings=0,visits=0,flat=0,rebuild=0,replace=0;
        long oldReads=0,newReads=0,extra=0,tagReads=0;
        long colour=0,pickOnly=0,both=0,words=0,holdRows=0;
    };

    static Schedule worlds(int variant,int f){
        Schedule out;
        for(int k=0;k<8;++k)out[k]=Crossing::pose(variant,(8*f+k+.5)/(8*frames));
        out[8]=Crossing::pose(variant,double(f)/frames);
        return out;
    }

    // A half in [0,1] is an integer multiple of 2^-24. Eight sums
    // fit 28 bits each, including the all-white endpoint. Neither the
    // ordered sum nor a subtraction can lose even a half subnormal.
    static I units(double x){
        slab::require(x>=0&&x<=1&&x*unit==I(x*unit),"cross non-lattice colour");
        return I(x*unit);
    }
    static Word pack(I r,I g,int id){
        slab::require(r>=0&&r<=8*unit&&g>=0&&g<=8*unit&&id>=0&&id<=3,"cross range");
        return Word(r)|(Word(g)<<28)|(Word(id)<<56);
    }
    static I red(Word a){return I(a&mask);}
    static I green(Word a){return I((a>>28)&mask);}
    static int tag(Word a){return int(a>>56);}
    static bool held(I r,I g,I norm){return 8*norm==r*r+g*g;}

    struct Acc {I r=0,g=0,norm=0;};
    struct FoldCost {long rows=0,spans=0,deltas=0,prefix=0,holds=0;};
    // One extra second moment on the cold span endpoints. Equality
    // in 8 sum |v|^2 >= |sum v|^2 iff all eight colours agree. Each
    // side is <=2^55; no tolerance or per-step colour cache is needed.
    template<bool cold>
    static Word foldRow(CrossFold& fold,const Schedule& s,int y,Row& row,FoldCost& bill,int left=0,int right=w){
        std::array<Acc,w+1> delta{};
        std::array<int,w> ids;
        for(int k=0;k<=8;++k){
            int end=left;
            ++bill.rows;
            fold.row(s[k],y,left,right,[&](int lo,int hi,Colour c,int id){
                slab::require(lo==end&&lo<hi&&hi<=right,"cross span");
                ++bill.spans;end=hi;
                if(k==8){
                    std::fill(ids.begin()+lo,ids.begin()+hi,id);
                    return;
                }
                const I r=units(c.red),g=units(c.green);
                if(!r&&!g)return;
                delta[lo].r+=r;delta[lo].g+=g;
                delta[hi].r-=r;delta[hi].g-=g;
                if constexpr(cold){
                    const auto norm=r*r+g*g;
                    delta[lo].norm+=norm;delta[hi].norm-=norm;
                }
                bill.deltas+=2;
            });
            slab::require(end==right,"cross row incomplete");
        }
        Word uniform=0;
        Acc v;
        for(int x=left;x<=right;++x){
            ++bill.prefix;
            v.r+=delta[x].r;v.g+=delta[x].g;
            if constexpr(cold)v.norm+=delta[x].norm;
            if(x==right)break;
            row[x]=pack(v.r,v.g,ids[x]);
            if constexpr(cold)if(held(v.r,v.g,v.norm))uniform|=Word{1}<<x;
        }
        slab::require(!v.r&&!v.g&&!v.norm,"cross delta closure");
        bill.holds+=std::popcount(uniform);
        return uniform;
    }

    static bool eq(double a,double b){return std::bit_cast<Word>(a)==std::bit_cast<Word>(b);}
    static bool eq(P a,P b){return eq(a.x,b.x)&&eq(a.y,b.y);}
    static bool eq(Plane a,Plane b){return eq(a.z,b.z)&&eq(a.slope,b.slope);}
    static bool equalFields(const Ink& a,const Ink& b){
        return eq(a.map.x,b.map.x)&&eq(a.map.y,b.map.y)&&eq(a.radius,b.radius)&&
               eq(a.opacity,b.opacity)&&eq(a.depth,b.depth);
    }
    static bool bounded(const Ink& a){
        auto fits=[](P p,double r){return abs(p.x)<=r&&abs(p.y)<=r;};
        return fits(a.map.x,4)&&fits(a.map.y,4)&&fits(a.centre,128)&&fits(a.radius,128)&&
               a.radius.x>=0&&a.radius.y>=0&&abs(cross(a.map.x,a.map.y))>=.001;
    }
    static Kind route(const Scene& a,const Scene& b,Meter& m){
        if(eq(a.block,b.block)&&eq(a.normal,b.normal)&&eq(a.limit,b.limit)&&
           equalFields(a.ink[0],b.ink[0])&&eq(a.ink[0].centre,b.ink[0].centre)&&
           equalFields(a.ink[1],b.ink[1])){
            if(eq(a.ink[1].centre,b.ink[1].centre)){++m.unchanged;return Same;}
            if(bounded(a.ink[1])&&bounded(b.ink[1])){++m.moved;return Rim;}
        }
        ++m.fallback;return All;
    }

    struct Cover {Word outer=full,inner=full;};
    // For a row of pixel centres intersect the two affine strips. Use
    // the whole pixel, not the lane-zero point or the moving centre. At
    // this bounded fixture scale 1e-7 is outward guard space, not a
    // visibility tolerance: the uncertain strip goes to Samples. A
    // fully contained parallelogram is uncut; its area normalizes to
    // one within slab::threshold even under the mirrored determinant.
    static Cover cover(const Ink& ink,int y,Meter& m){
        Cover c;
        for(int k=0;k<2;++k){
            ++m.axes;
            const P n=k?ink.map.y:ink.map.x;
            const double r=k?ink.radius.y:ink.radius.x;
            const double reach=.5*(abs(n.x)+abs(n.y))+1.e-7;
            const double b=n.y*(y+.5-ink.centre.y);
            auto strip=[&](double a)->Word{
                if(a<0)return 0;
                if(n.x==0)return abs(b)<=a?full:0;
                const double shift=ink.centre.x-.5;
                double l=(-a-b)/n.x+shift,u=(a-b)/n.x+shift;
                if(n.x<0)std::swap(l,u);
                const int lo=int(std::ceil(std::clamp(l,-1.,double(w))));
                const int hi=int(std::floor(std::clamp(u,-1.,double(w))))+1;
                return ((Word{1}<<min(w,hi))-1)&(full<<max(0,lo));
            };
            c.outer&=strip(r+reach);
            c.inner&=strip(r-reach);
        }
        return c;
    }
    // A moving footprint cannot contribute without at least one
    // eligible lane. The opening tag observes lane zero alone. These
    // depth and block predicates are identical before and after a Rim
    // edit. No red opacity or shape assumption enters this rejection.
    static Word visible(const Scene& s,int y,Word rim,bool opening,Meter& m,int index=1){
        if(!rim)return 0;
        const Plane ink=s.ink[index].depth,block=s.block;
        // Mask of sites with n.p <= c at possibly one (ink) or
        // certainly every (block) requested lane. The four offsets
        // form two antipodal pairs. Widen toward extra work, never
        // toward rejection. This is a bounded, dyadic study, not
        // a bound for arbitrary shader arithmetic.
        auto side=[&](P n,double c,bool certain){
            ++m.walls;
            const double extent=opening?0:max(abs(dot(n,offsets[0])),abs(dot(n,offsets[1])));
            const double shift=opening?dot(n,offsets[0]):0;
            const double b=c-n.y*(y+.5)-n.x*.5-shift+(certain?-1:1)*(extent+1.e-9);
            if(b>=max(0.,n.x*(w-1)))return full;
            if(b<min(0.,n.x*(w-1)))return Word{0};
            ++m.divisions;
            const double cut=std::clamp(b/n.x,0.,double(w-1));
            const int end=n.x>0?int(cut)+1:int(std::ceil(cut));
            const Word low=(Word{1}<<end)-1;
            return n.x>0?low:full^low;
        };
        auto slab=[&](Plane p,bool certain){
            return side(p.slope,1-p.z,certain)&side(p.slope*(-1),p.z,certain);
        };
        const Word inside=rim&slab(ink,false);
        m.clipped+=std::popcount(rim^inside);
        if(!inside)return 0;
        Word hidden=inside&side(s.normal,s.limit,true);
        if(hidden)hidden&=slab(block,true);
        if(hidden&&!eq(ink,block))hidden&=side(ink.slope-block.slope,block.z-ink.z,true);
        m.blocked+=std::popcount(hidden);
        return inside^hidden;
    }
    static Word support(const Scene& a,const Scene& b,Kind kind,int y,Meter& m,bool opening=false){
        if(kind==Same)return 0;
        if(kind==All)return full;
        ++m.rows;
        const auto p=cover(a.ink[1],y,m),q=cover(b.ink[1],y,m);
        const Word possible=p.outer|q.outer,common=p.inner&q.inner;
        m.empty+=w-std::popcount(possible);
        m.interior+=std::popcount(common);
        return visible(a,y,possible&~common,opening,m);
    }

    static void update(const Schedule& a,const Schedule& b,const Route& plan,int y,
                       Row& row,const Word& priorUniform,Samples& before,Samples& after,Meter& m){
        Word any=0;
        std::array<Word,8> sites{};
        for(int k=0;k<8;++k){
            sites[k]=support(a[k],b[k],plan[k],y,m);
            m.selected+=std::popcount(sites[k]);any|=sites[k];
        }
        const Word ids=support(a[8],b[8],plan[8],y,m,true);
        m.openings+=std::popcount(ids);
        const Word uniform=any?priorUniform:0;
        m.holdRows+=any!=0;
        for(Word todo=any|ids;todo;todo&=todo-1){
            const int x=std::countr_zero(todo);
            const Word bit=Word{1}<<x;
            const P p{x+.5,y+.5};
            ++m.visits;
            const Word old=row[x];
            I r=red(old),g=green(old);
            int id=tag(old);
            if(ids&bit){
                ++m.tagReads;
                after.solve(Crossing::local(b[8],p));
                id=after.pick();
            }
            if(any&bit){
                unsigned steps=0;
                for(int k=0;k<8;++k)if(sites[k]&bit)steps|=1u<<k;
                const int n=std::popcount(steps);
                if(uniform&bit){
                    ++m.flat;
                    r-=n*(r/8);g-=n*(g/8);
                }else if(n>4){
                    // Use a complete current exposure only when its eight
                    // solves cost less than recomputing both sides.
                    ++m.rebuild;
                    r=g=0;steps=255;m.extra+=8-n;
                }else ++m.replace;
                const bool subtract=!(uniform&bit)&&n<=4;
                for(;steps;steps&=steps-1){
                    const int k=std::countr_zero(steps);
                    if(subtract){
                        ++m.oldReads;
                        const auto c=before.solve(Crossing::local(a[k],p));
                        r-=units(c.red);g-=units(c.green);
                    }
                    ++m.newReads;
                    const auto c=after.solve(Crossing::local(b[k],p));
                    r+=units(c.red);g+=units(c.green);
                }
            }
            const bool paint=r!=red(old)||g!=green(old),pick=id!=tag(old);
            // Exposure colour cannot certify a lane-zero opening hit.
            if(!paint&&!pick)continue;
            row[x]=pack(r,g,id);
            ++m.words;m.colour+=paint;m.pickOnly+=pick&&!paint;m.both+=pick&&paint;
        }
    }

    static void visibilityControls(){
        Scene a=halves(false);
        a.ink[1].centre={2.5,3.5};
        auto& z=a.ink[1].depth;
        Meter m;
        auto selected=[&](bool opening){
            Scene b=a;b.ink[1].centre.x+=.375;
            return bool(support(a,b,route(a,b,m),3,m,opening)&(Word{1}<<2));
        };
        for(double t:{0.,1.}){
            z={{0,0},t};
            slab::require(selected(true)&&selected(false),"closed slab lost");
        }
        z={{0,0},1.25};
        slab::require(!selected(false),"invisible depth charged");
        z={{.25,0},-.625}; // centre on z=0; only lanes 1 and 3 in slab
        slab::require(!selected(true)&&selected(false),"lane-zero slab selection");
        a.normal={0,1};a.limit=8;
        z={{.125,0},.125};a.block=z;
        slab::require(!selected(false),"later coplanar blocker lost");
        a.block.z=1.25;
        slab::require(selected(true),"out-of-slab blocker counted");
        a.block={{0,0},.75};a.limit=3.25;
        slab::require(!selected(true)&&selected(false),"partial blocker lost");
        a.limit=8;a.block={{0,0},.4375};
        slab::require(!selected(true)&&selected(false),"lane order crossing lost");
        std::cout<<"crossVisibilityControls closed=1 outside=1 lanes=1 tie=1 blockSlab=1"
                 <<" partial=1 order=1\n";
    }

    static void controls(){
        visibilityControls();
        // An opening-only change: the entire shutter aggregate is
        // unchanged but the green half-pixel leaves site (2,3).
        Scene a=halves(false);
        a.ink[0].opacity=0;
        a.ink[1].map=slab::mirror;
        a.ink[1].centre={2.5,3.5};
        Scene b=a;
        b.ink[1].centre.x+=1;
        Schedule old{},now{};
        old.fill(a);now.fill(a);now[8]=b;
        Row row{};
        row[2]=pack(0,4*unit,2);
        Route plan{};
        Meter m;
        plan[8]=route(a,b,m);
        Samples before,after;
        update(old,now,plan,3,row,full,before,after,m);
        slab::require(row[2]==pack(0,4*unit,0)&&row[3]==pack(0,0,2)&&
                      !m.oldReads&&!m.newReads&&!m.colour&&m.pickOnly==2,"cross opening not repaired");
        // A movement smaller than a footprint can expose a previously
        // exterior position; testing just the centre misses this one.
        b=a;b.ink[1].centre.x+=.375;
        auto r=route(a,b,m);
        slab::require((support(a,b,r,3,m)&(Word{1}<<3))!=0,"cross new rim");
        // Now only one midpoint changes: .5 -> .375 at site 2,
        // zero -> .125 at site 3. Neither opening moves.
        now=old;now[2]=b;
        plan={};plan[2]=r;row={};row[2]=pack(0,4*unit,2);
        update(old,now,plan,3,row,full,before,after,m);
        slab::require(row[3]==pack(0,unit/8,0)&&row[2]==pack(0,4*unit-unit/8,2),
                      "cross fractional shutter repair");
        // Vary the donor. Four selected poses use paired replacement;
        // five switch to a full exposure. Both must keep slot seven.
        old[7]=b;
        for(int n:{4,5}){
            now=old;plan={};row={};
            row[2]=pack(0,4*unit-unit/8,2);row[3]=pack(0,unit/8,0);
            for(int k=0;k<n;++k){now[k]=b;plan[k]=r;}
            Meter cost;
            update(old,now,plan,3,row,0,before,after,cost);
            const I lost=(n+1)*unit/8;
            slab::require(row[2]==pack(0,4*unit-lost,2)&&row[3]==pack(0,lost,0)&&
                          cost.oldReads==(n==4?8:0)&&cost.newReads==(n==4?8:16),
                          "cross paired or dense repair");
        }
        b.ink[0].depth.z+=.125;
        slab::require(route(a,b,m)==All,"cross dependency fallback");
        a.ink[1].radius={6,6};b=a;b.ink[1].centre.x+=.375;
        slab::require(!(support(a,b,route(a,b,m),3,m)&(Word{1}<<2)),"cross full interior");
        // Same exact mean, different trajectories: subtraction of the
        // mean instead of the old pose must never pass a hold test.
        slab::require(held(4*unit,0,2*unit*unit)&&!held(4*unit,0,4*unit*unit),
                      "cross false uniform");
        std::cout<<"crossEditControls pickOnly=1 outside=1 mirror=1 interior=1"
                 <<" dependencies=1 varying=1 paired=1 rebuild=1\n";
    }

    // Read-only postseal audit: neither dense result participates in
    // support selection, hold construction, or incremental writes.
    static void verify(const Film& donor,const Film& result,const Holds& holds,const Meter& paid){
        Samples fresh;
        CrossFold fallback;
        FoldCost rebuilt;
        Meter check;
        long pixels=0,poses=0,colour=0,pick=0,only=0,opening12=0;
        for(int f=0;f<frames;++f){
            const auto a=worlds(1,f),b=worlds(2,f);
            Route plan;
            for(int k=0;k<9;++k){
                plan[k]=route(a[k],b[k],check);
                // Check fixture coverage only after sealing; the planner
                // never selects work from these version-specific times.
                const bool edited=(4<=f&&f<12)||(f==12&&k==8);
                slab::require(edited==(plan[k]!=Same),"cross edit schedule");
            }
            for(int y=0;y<h;++y){
                const int i=f*h+y;
                Row dense;
                foldRow<false>(fallback,b,y,dense,rebuilt);
                slab::require(dense==result[i],"cross full fold mismatch");
                std::array<Word,9> selected;
                for(int k=0;k<9;++k)selected[k]=support(a[k],b[k],plan[k],y,check,k==8);
                for(int x=0;x<w;++x){
                    Colour prior{},now{},initial{};
                    bool flat=true;
                    int oldId=0,newId=0;
                    for(int k=0;k<9;++k){
                        const P p{x+.5,y+.5};
                        const auto old=fresh.solve(Crossing::local(a[k],p));
                        const int prev=fresh.pick();
                        const auto cur=fresh.solve(Crossing::local(b[k],p));
                        if(!(selected[k]&(Word{1}<<x)))
                            slab::require((k==8||(old.red==cur.red&&old.green==cur.green))&&prev==fresh.pick(),
                                          "cross unsafe omission");
                        if(k==8){oldId=prev;newId=fresh.pick();}
                        else{
                            if(!k)initial=old;
                            flat&=initial.red==old.red&&initial.green==old.green;
                            prior.red+=old.red/8;prior.green+=old.green/8;
                            now.red+=cur.red/8;now.green+=cur.green/8;
                        }
                        poses+=2;
                    }
                    auto matches=[](Word v,Colour c,int id){
                        return double(red(v))/(8*unit)==c.red&&double(green(v))/(8*unit)==c.green&&
                               tag(v)==id;
                    };
                    slab::require(matches(donor[i][x],prior,oldId)&&matches(result[i][x],now,newId)&&
                                  flat==bool(holds[i]&(Word{1}<<x)),"cross fresh drift");
                    const bool diff=prior.red!=now.red||prior.green!=now.green;
                    ++pixels;colour+=diff;pick+=oldId!=newId;
                    only+=!diff&&oldId!=newId;opening12+=f==12&&oldId!=newId;
                }
            }
        }
        // At frame 12 every midpoint is Same, and the omission
        // check above proved equality at all those sites.
        slab::require(opening12>0,"start-only edit changed no opening ID");
        slab::require(colour==paid.colour&&only==paid.pickOnly&&pick==paid.both+only&&
                      paid.words==colour+only,"cross write census");
        std::cout<<"crossEditFold variant=2 full=1 rows="<<rebuilt.rows<<" spans="<<rebuilt.spans
                 <<" deltaWrites="<<rebuilt.deltas<<" prefix="<<rebuilt.prefix<<'\n';
        fallback.print();
        std::cout<<"crossEditExact versions=2 pixelsEach="<<pixels<<" scalarSolves="<<poses
                 <<" colours="<<colour<<" picks="<<pick<<" pickOnly="<<only
                 <<" opening12="<<opening12<<" auditCopy_B="<<sizeof(Film)
                 <<" mismatches=0\n";
    }

    // When paint, slab or shape changes, the common full interior
    // may also change. Bound each changed ink in BOTH scenes. A
    // different block can change a black pick even off both inks.
    static Word rebuildMask(const Scene& a,const Scene& b,int y,Meter& m){
        if(!eq(a.block,b.block)||!eq(a.normal,b.normal)||!eq(a.limit,b.limit))return full;
        Word mask=0;
        for(int i=0;i<2;++i){
            const auto& v=a.ink[i];const auto& u=b.ink[i];
            if(equalFields(v,u)&&eq(v.centre,u.centre))continue;
            if(!bounded(v)||!bounded(u))return full;
            mask|=visible(a,y,cover(v,y,m).outer,false,m,i);
            mask|=visible(b,y,cover(u,y,m).outer,false,m,i);
        }
        return mask;
    }

    static void intervalControls(){
        Scene a=halves(false),b=a;
        b.ink[0].opacity=.75;
        a.ink[0].centre=b.ink[0].centre={8.5,10.5};
        Meter m;
        slab::require(rebuildMask(a,b,10,m)==(Word{1}<<8),"paint invalidated distant sites");
        b.ink[0].centre={40.5,10.5};
        slab::require(rebuildMask(a,b,10,m)==((Word{1}<<8)|(Word{1}<<40)),"missing moved endpoint");
        b.ink[0].depth.z=1.25;
        slab::require(rebuildMask(a,b,10,m)==(Word{1}<<8),"old depth not retained");
        b.block.z+=.125;
        slab::require(rebuildMask(a,b,10,m)==full,"changed blocker escaped");
        std::cout<<"crossIntervalControls paint=1 disjoint=1 depth=1 blocker=1\n";
    }

    // Second route: no held-colour certificate, so the output of
    // every edit is a complete donor. Keep only one live film. A
    // changed dependency other than green translation rebuilds the
    // affected row intervals with the exact fold. Include and bill
    // holes between disjoint footprints to keep one prefix per row.
    static void chain(){
        Film film;
        CrossFold folded,oracle;
        FoldCost build,checks;
        int current=-1;
        for(int target:{1,2,3,2,2,1,0,2}){
            Meter m;
            Samples before,after;
            long rebuilds=0,skips=0,repairs=0,sites=0,holes=0;
            const auto prefix=build.prefix;
            const auto starts=build.spans;
            for(int f=0;f<frames;++f){
                const auto next=worlds(target,f);
                const auto prior=worlds(current<0?target:current,f);
                Route plan{};
                bool rebuild=current<0,changed=false;
                if(!rebuild)for(int k=0;k<=8;++k){
                    plan[k]=route(prior[k],next[k],m);
                    rebuild|=plan[k]==All;
                    changed|=plan[k]!=Same;
                }
                if(rebuild)++rebuilds;
                else if(changed)++repairs;
                else {++skips;continue;}
                for(int y=0;y<h;++y){
                    auto& row=film[f*h+y];
                    if(!rebuild){
                        update(prior,next,plan,y,row,0,before,after,m);
                        continue;
                    }
                    Word mask=current<0?full:0;
                    for(int k=0;k<=8&&mask!=full;++k)
                        if(plan[k]!=Same)mask|=rebuildMask(prior[k],next[k],y,m);
                    if(!mask)continue;
                    const int left=std::countr_zero(mask),right=std::bit_width(mask);
                    sites+=right-left;holes+=right-left-std::popcount(mask);
                    foldRow<false>(folded,next,y,row,build,left,right);
                }
            }
            // Check only once all writes are complete. No reference
            // state, per-pose samples or certificates survive an edge.
            for(int f=0;f<frames;++f){
                const auto next=worlds(target,f);
                for(int y=0;y<h;++y){
                    Row expected;
                    foldRow<false>(oracle,next,y,expected,checks);
                    slab::require(expected==film[f*h+y],"cross chain stale output");
                }
            }
            const long solves=m.oldReads+m.newReads+m.tagReads;
            slab::require(!m.flat&&rebuilds+repairs+skips==frames,"cross chain accounting");
            if(current==target)slab::require(skips==frames&&!solves&&!m.words,"cross no-op");
            if(target==3)slab::require(repairs&&rebuilds&&skips&&sites>0&&sites<w*h,"missing mixed edit");
            std::cout<<"crossChain from="<<current<<" to="<<target<<" reuseFrames="<<skips
                     <<" repaired="<<repairs<<" rebuilt="<<rebuilds<<" foldSpans="<<build.spans-starts
                     <<" old="<<m.oldReads<<" new="<<m.newReads<<" tags="<<m.tagReads
                     <<" solves="<<solves<<" patchWrites="<<m.words<<" pickOnly="<<m.pickOnly
                     <<" foldWrites="<<sites<<" holes="<<holes<<" prefix="<<build.prefix-prefix
                     <<" shapeAxes="<<m.axes<<" walls="<<m.walls<<" divisions="<<m.divisions
                     <<" image_B="<<sizeof(film)<<" exact="<<frames*w*h<<'\n';
            current=target;
        }
        folded.print();
    }

public:
    void run(){
        intervalControls();
        chain();
        controls();
        Film image;
        Holds holds; // donor only, never a hold certificate for the edited version
        FoldCost paid;
        {
            CrossFold fold;
            for(int f=0;f<frames;++f){
                const auto a=worlds(1,f);
                for(int y=0;y<h;++y){
                    const auto i=f*h+y;
                    holds[i]=foldRow<true>(fold,a,y,image[i],paid);
                }
            }
            std::cout<<"crossEditFold variant=1 full=1 rows="<<paid.rows<<" spans="<<paid.spans
                     <<" deltaWrites="<<paid.deltas<<" prefix="<<paid.prefix<<" uniform="<<paid.holds
                     <<" fold_B="<<sizeof(fold)<<'\n';
            fold.print();
        }
        const Film auditOnly=image;
        Meter m;
        Samples before,after;
        for(int f=0;f<frames;++f){
            const auto a=worlds(1,f),b=worlds(2,f);
            Route plan;
            bool active=false;
            for(int k=0;k<9;++k){
                plan[k]=route(a[k],b[k],m);
                active|=plan[k]!=Same;
            }
            if(!active)continue;
            for(int y=0;y<h;++y){
                const int i=f*h+y;
                update(a,b,plan,y,image[i],holds[i],before,after,m);
            }
        }
        constexpr long total=9*frames*h*w;
        const auto solves=m.oldReads+m.newReads+m.tagReads;
        slab::require(m.unchanged+m.moved+m.fallback==9*frames&&
                      m.unchanged*w*h+m.empty+m.interior+m.clipped+m.blocked+m.selected+m.openings==total&&
                      m.newReads==m.selected+m.extra&&m.tagReads==m.openings,"cross route census");
        std::cout<<"crossEditRoute equalPoses="<<m.unchanged<<" rimPoses="<<m.moved
                 <<" fullPoses="<<m.fallback<<" boundRows="<<m.rows<<" axes="<<m.axes
                 <<" samePoseSkipped="<<m.unchanged*w*h<<" exterior="<<m.empty
                 <<" commonInterior="<<m.interior<<" colourCandidates="<<m.selected
                 <<" tagCandidates="<<m.openings<<" uniformDonors="<<m.flat
                 <<" partialPairs="<<m.replace<<" fullExposures="<<m.rebuild
                 <<" extraUnchanged="<<m.extra<<'\n';
        std::cout<<"crossVisibility walls="<<m.walls<<" divisions="<<m.divisions
                 <<" clipped="<<m.clipped<<" blocked="<<m.blocked<<'\n';
        std::cout<<"crossEditWork oldColour="<<m.oldReads<<" newColour="<<m.newReads
                 <<" newOpening="<<m.tagReads<<" directSolves="<<solves<<" denseScalar="<<total
                 <<" netScalarSaved="<<total-solves<<" visited="<<m.visits<<" writes="<<m.words
                 <<" colourOnly="<<m.colour-m.both<<" both="<<m.both<<" pickOnly="<<m.pickOnly
                 <<" heldReads_B="<<m.holdRows*sizeof(Word)<<" endpointRead_B="<<m.visits*sizeof(Word)
                 <<" endpointWrite_B="<<m.words*sizeof(Word)<<'\n';
        before.print();after.print();
        std::cout<<"crossEditStorage endpoint_B="<<sizeof(Word)<<" image_B="<<sizeof(image)
                 <<" coldHolds_B="<<sizeof(holds)<<" coldRow_B="<<(w+1)*sizeof(Acc)+w*sizeof(int)
                 <<" editMasks_B="<<9*sizeof(Word)<<" schedules_B="<<2*sizeof(Schedule)
                 <<" plan_B="<<sizeof(Route)<<" solvers_B="<<2*sizeof(Samples)
                 <<" meter_B="<<sizeof(m)<<'\n';
        verify(auditOnly,image,holds,m);
        std::cout<<"crossEditPASS variants=1,2\n";
    }
};
} // namespace stack::trial
