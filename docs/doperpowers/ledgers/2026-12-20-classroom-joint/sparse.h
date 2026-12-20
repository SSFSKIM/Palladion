#pragma once
// Private static CPU comparison. Japanese Classroom by NovaZeeke, via
// Benedikt Bitterli (CC BY 3.0); keep original notice with scene.
// After ink/cut.h. No access to lane IDs, overlay producer or oracle.
namespace room::joint {
namespace sparse_detail {
namespace co=room::moments::cone;
using Queue=moments::batch_detail::Queue;
using Line=motion_detail::Line;
using XY=co::XY;
using Sum=co::Sum;
using ink::cut_detail::append;

struct Stats {
    long setups=0,tests=0,proof=0,sky=0,unknown=0,single=0,dominance=0;
    long constant=0,cuts=0,formula=0,frags=0,cornerTests=0,straddle=0,crossings=0;
    long owners=0,both=0,in=0,out=0,tiny=0,fanVertices=0;
    long rawBytes=0,faceBytes=0,outBytes=0;
    double negative=0,minOwner=1,maxLoss=0;
    moments::Geometry clip;
};

// Preserve sub-threshold fragments. No material/colour cutoff. Make
// roundoff on nearly collinear fan triangles visible in the receipt.
struct Fan {
    Sum sum;
    XY start{},last{};
    int n=0;
    void push(XY p,Stats& g){
        ++g.fanVertices;
        if(!n)start=p;
        if(n>=2){
            XY a=last-start,b=p-start;
            double m=.5*(a.x*b.y-a.y*b.x);
            if(m>0){
                sum.area+=m;
                sum.x+=m*((start.x+last.x+p.x)/3);
                sum.y+=m*((start.y+last.y+p.y)/3);
            }else{
                check(m>=-1e-13,"nonconvex sparse face");
                g.negative-=m;
            }
        }
        ++n;last=p;
    }
};
inline Sum moment(const co::Ring& p,Stats& g){
    Fan fan;
    for(XY v:p)fan.push(v,g);
    return fan.sum;
}
inline void plus(Sum& s,Sum t){s.area+=t.area;s.x+=t.x;s.y+=t.y;}

// For a single owner do NOT cut any 3D geometry. Integrate the
// smaller cap analytically, then reflect, swap axes or complement.
inline Sum complement(Sum s){return {1-s.area,.5-s.x,.5-s.y};}
inline Sum square(Line w){
    double a=std::abs(w.x),b=std::abs(w.y);
    double h=w.b+std::max(0.,w.x)+std::max(0.,w.y);
    if(h<=0)return {};
    if(h>=a+b)return {1,.5,.5};
    bool flip=h>(a+b)*.5;
    if(flip)h=a+b-h;
    bool swap=a>b;
    if(swap)std::swap(a,b);
    // Square coordinates reflected so the small cap is ax+by<=h.
    Sum cap;
    if(h<=a){
        double x=h/a,y=h/b,m=x*y*.5;
        cap={m,m*x/3,m*y/3};
    }else{
        double k=a/b,m=h/b-k*.5;
        cap={m,.5*m-k/12,.5*(m*m+k*k/12)};
    }
    if(swap)std::swap(cap.x,cap.y);
    if((w.x>0)!=flip)cap.x=cap.area-cap.x;
    if((w.y>0)!=flip)cap.y=cap.area-cap.y;
    return flip?complement(cap):cap;
}

// One record per span candidate BEFORE polygon clipping. A full
// aperture must pass on the entire square with strict slack.
struct Raw {
    int id;
    co::Form z;
    std::array<co::Form,5> wall;
    bool full;
};
inline Raw setup(const co::Cone& cone,V eye,const Triangle& t,int id){
    V normal=cross(t.b-t.a,t.c-t.a);
    double d=dot(t.a-eye,normal);
    check(d!=0&&dot2(normal)>0,"invalid admitted span");
    auto z=cone.line(normal/d);
    bool full=true;
    auto gate=[&](V n,double bias=0.){
        auto w=cone.line(n);w.c+=bias;
        full&=w.low()>1e-10*(peak(n)+std::abs(bias));
        return w;
    };
    auto edge=[&](V a,V b){return gate(cross(a-eye,b-a)*(d>0?1.:-1.));};
    std::array<co::Form,5> wall{edge(t.a,t.b),edge(t.b,t.c),edge(t.c,t.a),
                               gate(normal/d,-1/farZ),gate(-normal/d,1/nearZ)};
    return {id,z,wall,full};
}

inline int certify(const std::vector<Raw>& v,Stats& s){
    if(v.empty()){++s.sky;return -1;}
    const Raw* best=nullptr;
    for(const auto& f:v){
        ++s.tests;
        if(f.full&&(!best||f.z.low()>best->z.low()))best=&f;
    }
    if(!best)return -2;
    for(const auto& r:v)if(&r!=best){
        ++s.dominance;
        auto z=best->z-r.z;
        double scale=1+std::abs(r.z.c)+std::abs(r.z.x)+std::abs(r.z.y);
        if(!(z.low()>1e-10*scale))return -2;
    }
    return best->id;
}

// Clip for actual contributions only after classification. Unlike the
// old visibility study, positive pieces below 1e-14 remain eligible.
inline bool aperture(const Raw& r,co::Face& f,Stats& s){
    f.id=r.id;f.depth=r.z;
    for(auto w:r.wall){
        if(w.low()>=0)continue;
        if(w.high()<=0)return false;
        f.wall.at(f.n++)=w;
        co::Ring discarded;
        co::split(f.start,w,discarded,s.clip);
        if(f.start.size()<3)return false;
    }
    return moment(f.start,s).area>0;
}

inline void removeMask(co::Pieces& live,const co::Face& f,const co::Face& rival,Stats& s){
    ++s.clip.pairs;
    auto z=rival.depth-f.depth;
    bool tie=z.c==0&&z.x==0&&z.y==0;
    if(tie?rival.id>f.id:z.high()<=0)return;
    co::Pieces next;
    for(auto& cell:live){
        // A single separating plane suffices. Do not split on earlier
        // edges just to discover a miss on the last edge.
        bool separate=false;
        for(int i=0;i<=rival.n;++i){
            co::Form w=i==rival.n?z:rival.wall[i];
            if(w.low()>=0)continue;
            ++s.clip.tests;
            bool any=false;
            for(XY p:cell){++s.clip.vertices;if(w.at(p)>0){any=true;break;}}
            if(!any){separate=true;break;}
        }
        if(separate){
            next.push_back(std::move(cell));
            check(next.size()<=128,"sparse fragment capacity");
            continue;
        }
        co::Ring cut=cell;
        std::array<co::Ring,6> spare;
        for(int i=0;i<=rival.n&&cut.size()>=3;++i){
            co::Form w=i==rival.n?z:rival.wall[i];
            if(w.low()<0)co::split(cut,w,spare[i],s.clip);
        }
        if(moment(cut,s).area<=0){
            next.push_back(std::move(cell));
        }else{
            for(auto& q:spare)if(q.size()>=3&&moment(q,s).area>0)next.push_back(std::move(q));
        }
        check(next.size()<=128,"sparse fragment capacity");
    }
    live.swap(next);
}

// No overlay fragment lists. A polygon that cannot cross contributes
// one existing moment. On a true crossing stream each vertex once to
// its side, both intersections to both integrals. No mass subtraction.
inline void distribute(const co::Ring& r,Line line,Sum m,Sum& in,Sum& out,Stats& g){
    ++g.frags;
    double lo=1e300,hi=-1e300;
    for(auto p:r){
        ++g.cornerTests;
        double d=line.at(p);
        lo=std::min(lo,d);hi=std::max(hi,d);
    }
    if(lo>=0){plus(in,m);return;}
    if(hi<=0){plus(out,m);return;}
    ++g.straddle;
    Fan l,h;
    XY p=r.back();double a=line.at(p);
    g.cornerTests+=long(r.size())+1;
    for(XY v:r){
        double b=line.at(v);
        if((a<0&&b>0)||(a>0&&b<0)){
            XY q=p+(v-p)*(a/(a-b));
            l.push(q,g);h.push(q,g);++g.crossings;
        }
        if(b>=0)h.push(v,g);
        if(b<=0)l.push(v,g);
        p=v;a=b;
    }
    plus(in,h.sum);plus(out,l.sum);
}

inline ink::Cut collect(const std::vector<Raw>& raw,Line line,Stats& s,bool& uniform){
    bool active=line.x!=0||line.y!=0;
    check(std::isfinite(line.x+line.y+line.b)&&(active||line.b!=0),"invalid sparse edge");
    s.constant+=!active;s.cuts+=active;
    ink::Cut result;
    int owner=certify(raw,s);
    uniform=owner!=-2;
    if(uniform){
        ++s.proof;s.formula+=active;
        Sum area=square(line);
        append(result.whole,owner,{1,.5,.5});
        append(result.in,owner,area);
        append(result.out,owner,complement(area));
    }else{
        ++s.unknown;
        co::Faces faces(1); // sky
        for(const Raw& r:raw){
            co::Face f;
            if(!aperture(r,f,s))continue;
            faces.push_back(std::move(f));
            check(faces.size()<=129,"sparse face capacity");
        }
        long bytes=long(faces.capacity()*sizeof(co::Face));
        for(auto& f:faces)bytes+=long(f.start.capacity()*sizeof(XY));
        s.faceBytes=std::max(s.faceBytes,bytes);
        std::sort(faces.begin(),faces.end(),[&](const auto& a,const auto& b){
            ++s.clip.orders;
            double x=a.depth.high(),y=b.depth.high();
            return x==y?a.id<b.id:x>y;
        });
        Sum covered,split;
        for(auto& f:faces){
            co::Pieces live{f.start};
            for(const auto& rival:faces){
                if(live.empty())break;
                if(rival.id>=0&&rival.id!=f.id)removeMask(live,f,rival,s);
            }
            if(live.empty())continue;
            s.clip.pieces+=long(live.size());
            Sum total,in,out;
            for(const auto& cell:live){
                Sum m=moment(cell,s);
                plus(total,m);
                if(active)distribute(cell,line,m,in,out,s);
            }
            if(!active)(line.b>0?in:out)=total;
            plus(covered,total);plus(split,in);plus(split,out);
            append(result.whole,f.id,total);
            append(result.in,f.id,in);append(result.out,f.id,out);
            s.tiny+=total.area>0&&total.area<=1e-14;
            if(total.area>0)s.minOwner=std::min(s.minOwner,total.area);
        }
        s.single+=result.whole.size()==1;
        for(auto m:{covered,split})
            s.maxLoss=std::max({s.maxLoss,std::abs(m.area-1),std::abs(m.x-.5),std::abs(m.y-.5)});
        check(!result.whole.empty()&&s.maxLoss<1e-9,"lost sparse coverage");
    }
    s.owners+=long(result.whole.size());
    s.in+=long(result.in.size());s.out+=long(result.out.size());
    s.both+=long(result.in.size()+result.out.size())-long(result.whole.size());
    return result;
}
} // namespace sparse_detail

struct Sparse {
    moments::Batch query;
    sparse_detail::Stats work;
    std::vector<bool> uniform; // in input order, for this call only
    std::vector<ink::Cut> solve(const World& w,const Camera& c,const std::vector<Pixel>& sites,
                               const std::vector<motion_detail::Line>& lines){
        namespace co=room::moments::cone;
        check(sites.size()==lines.size(),"sparse edge count");
        uniform.assign(sites.size(),false);
        if(sites.empty())return {};
        sparse_detail::Queue q(sites);
        auto& d=query;
        auto& g=d.geometry;
        ++d.poses;d.slots+=long(q.slots.size());
        co::Cone global(c,{0,0}),bounds(c,{q.l,q.t}),farCorner(c,{q.r-1,q.b-1});
        bounds.side[1]=farCorner.side[1];bounds.side[3]=farCorner.side[3];
        auto visit=[&](auto&& self,int idx)->void{
            const auto& node=w.tree[idx];
            if(!bounds.overlaps(node.box,c.eye,g))return;
            if(node.right){self(self,idx+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++g.leaves;
                d.emit(w,c,global,w.indices[j],q);
            }
        };
        visit(visit,0);
        // Expire spans even at unrequested positions. Charge those
        // holes to discovery, not to local clipping or shade work.
        std::vector<ink::Cut> out(sites.size());
        long bytes=long(out.capacity()*sizeof(ink::Cut)+(uniform.capacity()+7)/8);
        std::vector<sparse_detail::Raw> raw;
        for(int y=q.t;y<q.b;++y){
            q.active.clear();
            for(int x=q.l;x<q.r;++x){
                const auto& slot=q.at(x,y);
                size_t n=0;
                for(int i:q.active){
                    ++d.activeTests;
                    if(q.spans[i].end>x)q.active[n++]=i;
                }
                q.active.resize(n);
                for(int i=slot.head;i>=0;i=q.spans[i].next)q.active.push_back(i);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                if(slot.site<0)continue;
                ++g.pixels;
                co::Cone local(c,{x,y});
                raw.clear();
                for(int i:q.active){
                    int id=q.spans[i].id;
                    ++work.setups;
                    raw.push_back(sparse_detail::setup(local,c.eye,w.triangles[id],id));
                }
                bool proved=false;
                auto& r=out[slot.site];
                r=sparse_detail::collect(raw,lines[slot.site],work,proved);
                uniform[slot.site]=proved;
                bytes+=long((r.whole.capacity()+r.in.capacity()+r.out.capacity())*sizeof(moments::Part));
            }
        }
        d.peakQueue=std::max(d.peakQueue,q.payload());
        work.rawBytes=std::max(work.rawBytes,long(raw.capacity()*sizeof(sparse_detail::Raw)));
        work.outBytes=std::max(work.outBytes,bytes);
        return out;
    }
    void print()const{
        auto& d=query;auto& g=d.geometry;auto& s=work;
        check(s.proof+s.unknown==g.pixels&&s.cuts+s.constant==g.pixels,"sparse bill");
        std::cout<<"sparseDiscovery poses="<<d.poses<<" sites="<<g.pixels<<" slots="<<d.slots
                 <<" boxes="<<g.boxes<<" planeTests="<<g.planes<<" leafTests="<<g.leaves
                 <<" setups="<<d.setups<<" rows="<<d.rows<<" gates="<<d.gates
                 <<" spans="<<d.spans<<" spanLength="<<d.spanLength<<" expiry="<<d.activeTests
                 <<" peakActive="<<d.peakActive<<" peakQueueBytes="<<d.peakQueue<<'\n';
        std::cout<<"sparseProof localSetups="<<s.setups<<" tests="<<s.tests<<" depthTests="<<s.dominance
                 <<" uniform="<<s.proof<<" sky="<<s.sky<<" unresolved="<<s.unknown
                 <<" unresolvedSingle="<<s.single<<" owners="<<s.owners<<" tiny="<<s.tiny
                 <<" minimumMass="<<s.minOwner<<" peakRawBytes="<<s.rawBytes<<'\n';
        std::cout<<"sparseVisibility sort="<<s.clip.orders<<" pairs="<<s.clip.pairs
                 <<" polygonTests="<<s.clip.tests<<" vertexTests="<<s.clip.vertices
                 <<" splits="<<s.clip.cuts<<" pieces="<<s.clip.pieces
                 <<" peakFaceBytes="<<s.faceBytes<<" allFanVertices="<<s.fanVertices
                 <<" negative="<<s.negative<<" loss="<<s.maxLoss<<'\n';
        std::cout<<"sparseCut constant="<<s.constant<<" cut="<<s.cuts<<" squareFormula="<<s.formula
                 <<" polygonTests="<<s.frags<<" vertexTests="<<s.cornerTests<<" straddle="<<s.straddle
                 <<" intersections="<<s.crossings<<" in="<<s.in<<" out="<<s.out<<" both="<<s.both
                 <<" peakOutputBytes="<<s.outBytes<<'\n';
    }
};

inline void sparseControls(){
    namespace sd=room::joint::sparse_detail;
    // One centred rear face. Four equal point owners do NOT suffice:
    // add a 2^-47 pixel^2 triangle strictly between the samples.
    Camera c(0);
    c.eye={};c.focal=1;c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};
    moments::cone::Cone cone(c,{960,540});
    Triangle back{{-2,-2,2},{8,-2,2},{-2,8,2},0};
    constexpr double h=0x1p-24;
    auto at=[](double x,double y,double z){return V{x*z,y*z,z};};
    auto fleck=[&](double z){
        return Triangle{at(.5-h,.5-h,z),at(.5+h,.5-h,z),at(.5,.5+h,z),1};
    };
    auto rear=sd::setup(cone,c.eye,back,0);
    auto front=sd::setup(cone,c.eye,fleck(1),1);
    auto behind=sd::setup(cone,c.eye,fleck(4),2);
    check(rear.full,"sparse rear does not cover");
    for(auto lane:motion_detail::lanes)
        check(std::any_of(front.wall.begin(),front.wall.end(),[&](auto w){return w.at(lane)<0;}),
              "tiny triangle touched a lane");
    sd::Stats s;bool uniform=false;
    auto clear=sd::collect({rear,behind},{0,0,-1},s,uniform);
    check(uniform&&clear.out.size()==1&&clear.in.empty(),"strict dominance not detected");
    auto cross=sd::collect({rear,front},{1,0,-.5},s,uniform);
    auto mass=[](const moments::Parts& parts){
        for(const auto& r:parts)if(r.face==1)return r.mass;
        return 0.;
    };
    check(!uniform&&cross.whole.size()==2&&std::abs(mass(cross.whole)/(h*h)-2)<1e-7&&
          std::abs(mass(cross.in)/(h*h)-1)<1e-7&&std::abs(mass(cross.out)/(h*h)-1)<1e-7,"tiny unresolved owner lost");
    // A lone source face with a decoded sliver must still return
    // correct conditional centroids when that audit is requested.
    auto near=[](double a,double b){check(std::abs(a-b)<1e-12,"sparse cap mismatch");};
    for(auto edge:{sd::Line{-2,-1,1./32},sd::Line{-1,-2,1./32},
                   sd::Line{2,1,-1.5},sd::Line{0,1,-.25},sd::Line{1,0,-.625}}){
        auto a=sd::collect({rear},edge,s,uniform);
        check(uniform&&a.in.size()==1&&a.out.size()==1,"uniform cap lost");
        // Compare closed form with the old polygon clipping path.
        moments::Geometry g;
        ink::cut_detail::Operator op;
        moments::cone::Faces f{moments::cone::Face{}};
        auto b=op.measure(f,edge,g);
        near(a.in[0].mass,b.in[0].mass);
        near(a.out[0].mass,b.out[0].mass);
        near(a.in[0].center.x,b.in[0].center.x);
        near(a.in[0].center.y,b.in[0].center.y);
        near(a.out[0].center.x,b.out[0].center.x);
        near(a.out[0].center.y,b.out[0].center.y);
    }
    std::cout<<"sparseControls strictUniform=1 tinyNoLane="<<mass(cross.whole)
             <<" in="<<mass(cross.in)<<" out="<<mass(cross.out)<<" capChecks=5\n";
}
} // namespace room::joint
