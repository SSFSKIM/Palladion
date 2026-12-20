#pragma once
// Independent motion/film census for NovaZeeke's Japanese Classroom,
// Mitsuba adaptation by Benedikt Bitterli, CC BY 3.0. Preserve the
// original and modification notice with the geometry (LICENSE.txt at
// 01fd2283d:perf/c11/library/classroom, https://creativecommons.org/licenses/by/3.0/).
// Include after room.h and light.h. Only the analytic fixture is shared.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace room::motion_detail {
using std::array;
using std::vector;
using std::cout;
using std::max;
using std::min;
using std::abs;

// A constant overlapping triangle and a sloping one exchange depth
// order at x=.3. A clip that only sorts the centres loses the split.
// For the moving wall x=u, a correct area rule still has the left-
// endpoint timing bias of the authored eight-step clock.
template<class Cover> inline void controls(Cover visible){
    auto close=[](double a,double b){check(abs(a-b)<1e-10,"motion partition control");};
    close(visible(true,0),.7);
    double sparse=0,dense=0;
    for(int i=0;i<8;++i)sparse+=visible(false,i/8.)/8;
    for(int i=0;i<192;++i)dense+=visible(false,(i+.5)/192)/192;
    close(sparse,.4375);close(dense,.5);
}

struct P {
    double x,y;
    P operator+(P b)const{return {x+b.x,y+b.y};}
    P operator-(P b)const{return {x-b.x,y-b.y};}
    P operator*(double k)const{return {x*k,y*k};}
};
inline double cross2(P a,P b){return a.x*b.y-a.y*b.x;}
struct Line {
    double x=0,y=0,b=0;
    double at(P p)const{return x*p.x+y*p.y+b;}
    Line operator-(Line other)const{return {x-other.x,y-other.y,b-other.b};}
};
using Ring=vector<P>;
inline double area(const Ring& q){
    double s=0;
    for(size_t i=2;i<q.size();++i)s+=cross2(q[i-1]-q[0],q[i]-q[0]);
    return s*.5;
}
struct Sheet {
    int face=-1;
    Line inv{};
    array<Line,6> wall{};
    int n=0;
};
struct Piece {
    Ring polygon;
    Line inv;
    int face;
};
struct Count {
    long poses=0,scans=0,cropped=0,sheets=0,entries=0,peakEntries=0;
    long tests=0,changes=0,pieces=0,peakPieces=0,fans=0,laneChecks=0,disagree=0;
    double loss=0,skipped=0,depthGap=0;
    void print()const{
        cout<<"motionOracle poses="<<poses<<" scans="<<scans<<" frustumSurvivors="<<cropped
            <<" sheets="<<sheets<<" bins="<<entries<<" peakBins="<<peakEntries
            <<" tests="<<tests<<" replacements="<<changes<<" fragments="<<pieces
            <<" peakFragments="<<peakPieces<<" fans="<<fans<<" areaLoss="<<loss
            <<" skippedArea="<<skipped<<" laneChecks="<<laneChecks
            <<" idDifferences="<<disagree<<" depthGap="<<depthGap<<'\n';
    }
};
inline void divide(const Ring& q,Line wall,Ring& in,Ring& out){
    P a=q.back();
    double u=wall.at(a);
    for(auto b:q){
        double v=wall.at(b);
        if((u<0&&v>0)||(u>0&&v<0)){
            auto p=a+(b-a)*(u/(u-v));in.push_back(p);out.push_back(p);
        }
        if(v>=0)in.push_back(b);
        if(v<=0)out.push_back(b);
        a=b;u=v;
    }
}
// Polygonal z buffer: each piece carries a single nearest plane.
// Its intersection with the newcomer's footprint AND nearer side
// is convex. The other pieces retain their original owner.
inline void insert(vector<Piece>& cells,const Sheet& s,Count& work){
    const size_t n=cells.size();
    constexpr double tiny=1e-14;
    for(size_t i=0;i<n;++i){
        ++work.tests;
        Line depth=s.inv-cells[i].inv;
        if(std::none_of(cells[i].polygon.begin(),cells[i].polygon.end(),
                        [&](P p){return depth.at(p)>0;}))continue;
        Ring q=cells[i].polygon;
        array<Ring,7> side;
        for(int k=0;k<=s.n&&q.size()>=3;++k){
            Ring next;
            divide(q,k==s.n?depth:s.wall[k],next,side[k]);
            q=std::move(next);
        }
        double m=area(q);
        if(m<=tiny){work.skipped+=abs(m);continue;}
        ++work.changes;
        for(auto& r:side){
            double part=area(r);
            if(part>tiny)cells.push_back(Piece{std::move(r),cells[i].inv,cells[i].face});
            else work.skipped+=abs(part);
        }
        cells[i]={std::move(q),s.inv,s.face};
    }
    check(cells.size()<32768,"motion fragment cap");
}
inline vector<Piece> square(){
    return {Piece{Ring{{0,0},{1,0},{1,1},{0,1}}, {},-1}};
}
inline double fixture(bool depth,double u){
    auto q=square();
    Count bill;
    Sheet a,b;
    a.face=0;a.inv={0,0,.5};
    b.face=1;b.inv=depth?Line{1,0,.2}:Line{0,0,1};
    if(!depth){b.wall[0]={-1,0,u};b.n=1;}
    insert(q,a,bill);insert(q,b,bill);
    double m=0,total=0;
    for(const auto& x:q){
        double v=area(x.polygon);total+=v;
        check(x.face>=0,"uncovered control");
        if(x.face==1)m+=v;
    }
    check(abs(total-1)<1e-10,"coverage control");
    return m;
}

// Camera coordinates: right, down, positive axial depth. Clip
// before division. A triangle cut by two parallel depth planes
// gives at most five corners. Only the current pose is retained.
inline vector<V> slab(const vector<V>& q,double z,bool lower){
    vector<V> out;
    if(q.empty())return out;
    V a=q.back();
    double u=a.z-z;
    for(V b:q){
        double v=b.z-z;
        if((u<0&&v>0)||(u>0&&v<0)){
            V p=a+(b-a)*(u/(u-v));p.z=z;out.push_back(p);
        }
        if(lower?v>=0:v<=0)out.push_back(b);
        a=b;u=v;
    }
    return out;
}
struct Window {
    int left=Camera::width,right=0,top=Camera::height,bottom=0,stride=0;
    vector<int> lookup;
    vector<Pixel> sites;
    explicit Window(const Set& keys):sites(keys.begin(),keys.end()){
        check(!keys.empty(),"empty motion slice");
        for(auto [x,y]:keys){
            check(x>=0&&x<Camera::width&&y>=0&&y<Camera::height,"offscreen motion key");
            left=min(left,x);right=max(right,x+1);top=min(top,y);bottom=max(bottom,y+1);
        }
        stride=right-left;
        lookup.assign(stride*(bottom-top),-1);
        for(int i=0;i<int(sites.size());++i){
            auto [x,y]=sites[i];lookup[(y-top)*stride+x-left]=i;
        }
    }
    // Deliberately not the ray/BVH path. Independent homogeneous
    // rejection uses the bounding rectangle of just this slice.
    vector<vector<Sheet>> project(const World& w,const Camera& c,Count& cost)const{
        vector<vector<Sheet>> bins(sites.size());
        long before=cost.entries;
        ++cost.poses;
        // Keep the projected coordinates relative to a fixed principal
        // point, so changing slice bounds changes only the broad phase.
        const double ox=left-.5*c.width,oy=top-.5*c.height;
        auto camera=[&](V a){
            V v=a-c.eye;double z=dot(v,c.forward);
            return V{c.focal*dot(v,c.right),-c.focal*dot(v,c.up),z};
        };
        auto outside=[&](V p){
            return int(p.z<nearZ)|((p.z>farZ)<<1)|((p.x<ox*p.z-1e-8)<<2)|
                ((p.y<oy*p.z-1e-8)<<3)|((p.x>(ox+stride)*p.z+1e-8)<<4)|
                ((p.y>(oy+bottom-top)*p.z+1e-8)<<5);
        };
        for(int id=0;id<int(w.triangles.size());++id){
            ++cost.scans;
            const auto& t=w.triangles[id];
            V a=camera(t.a),b=camera(t.b),d=camera(t.c);
            if(outside(a)&outside(b)&outside(d))continue;
            ++cost.cropped;
            if(dot2(cross(t.b-t.a,t.c-t.a))==0)continue;
            vector<V> q=slab(slab({a,b,d},nearZ,true),farZ,false);
            if(q.size()<3)continue;
            check(q.size()<=6,"depth polygon size");
            int n=int(q.size());
            array<P,6> uv{};
            double x0=1e30,x1=-x0,y0=x0,y1=-x0;
            for(int i=0;i<n;++i){
                P p{q[i].x/q[i].z,q[i].y/q[i].z};uv[i]=p;
                x0=min(x0,p.x);x1=max(x1,p.x);y0=min(y0,p.y);y1=max(y1,p.y);
            }
            auto bound=[](double x,int hi){return int(std::clamp(x,0.,double(hi)));};
            int l=bound(std::floor(x0-ox-1e-9),stride),r=bound(std::ceil(x1-ox+1e-9),stride);
            int u=bound(std::floor(y0-oy-1e-9),bottom-top),v=bound(std::ceil(y1-oy+1e-9),bottom-top);
            if(l>=r||u>=v)continue;
            double best=0;
            int k=0;
            for(int i=2;i<n;++i){
                double signedArea=cross2(uv[i-1]-uv[0],uv[i]-uv[0]);
                if(abs(signedArea)>abs(best)){best=signedArea;k=i;}
            }
            if(abs(best)<1e-15){cost.skipped+=n*abs(best);continue;}
            ++cost.sheets;
            P e=uv[k-1]-uv[0],g=uv[k]-uv[0];
            double z=1/q[0].z,ze=1/q[k-1].z-z,zg=1/q[k].z-z;
            double dx=(ze*g.y-zg*e.y)/best,dy=(zg*e.x-ze*g.x)/best;
            // A screen-space fit through three rounded depths need not
            // preserve an exact world-axis plane. For that case solve
            // coordinate = eye + depth * (forward + image offsets)
            // directly, retaining source insertion order on a tie.
            int flat=-1;
            for(int axis=0;axis<3;++axis)
                if(t.a[axis]==t.b[axis]&&t.a[axis]==t.c[axis]&&t.a[axis]!=c.eye[axis])
                    flat=axis;
            if(flat>=0){
                double gap=t.a[flat]-c.eye[flat];
                dx=(c.right[flat]/c.focal)/gap;
                dy=(-c.up[flat]/c.focal)/gap;
                z=c.forward[flat]/gap;
            }
            for(int y=u;y<v;++y)for(int x=l;x<r;++x){
                int j=lookup[y*stride+x];
                if(j<0)continue;
                P shift{x+ox,y+oy},o=uv[0]-shift;
                Sheet s;
                s.face=id;s.inv={dx,dy,flat<0?z-dx*o.x-dy*o.y:z+dx*shift.x+dy*shift.y};
                bool reject=false;
                for(int h=0;h<n;++h){
                    P p=uv[h]-shift,bp=uv[(h+1)%n]-shift;
                    P edge=best>0?bp-p:p-bp;
                    if(edge.x==0&&edge.y==0)continue;
                    Line w0{-edge.y,edge.x,cross2(p,edge)};
                    if(w0.b+max(0.,w0.x)+max(0.,w0.y)< -1e-9){reject=true;break;}
                    s.wall[s.n++]=w0;
                }
                if(!reject&&s.n>=3){bins[j].push_back(s);++cost.entries;}
            }
        }
        cost.peakEntries=max(cost.peakEntries,cost.entries-before);
        return bins;
    }
};

// Projection windings at the lane locations provide an independent
// ownership check on the BVH, and a dense fixed-position diagnostic.
inline constexpr P lanes[]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
inline Hit projected(const vector<Sheet>& sheets,P p){
    Hit hit;
    double inverse=0;
    for(const auto& s:sheets){
        double d=s.inv.at(p);
        if(d<=inverse)continue;
        int k=0;
        while(k<s.n&&s.wall[k].at(p)>=0)++k;
        if(k==s.n){inverse=d;hit.face=s.face;hit.depth=1/d;}
    }
    return hit;
}

enum Rule { Open, Eight, Area8, DenseLanes, Dense, Low, Even, Odd, Rules };
inline constexpr const char* names[]{"open","u8","area8","dense4","m192","low","even","odd"};
inline constexpr double eps=1e-9;
inline V rounded(V v){
    return {std::floor(v.x+.5),std::floor(v.y+.5),std::floor(v.z+.5)};
}
struct Value {
    Light l{};
    V base{},edit{};
    V effect()const{return edit-base;}
    V bytes()const{return rounded(edit)-rounded(base);}
    void finish(const World& w,LightBill& bill){
        verify(w,l,bill);
        base=display(l.base,l.alpha);edit=display(l.edit,l.alpha);
        check(std::isfinite(dot2(base)+dot2(edit)),"nonfinite display");
    }
};
struct Row {
    array<Value,Rules> val{};
    double first=-1,last=-1;
    const Value& operator[](int i)const{return val[i];}
    bool visible()const{return val[Dense].l.target>eps;}
    bool observed()const{return visible()||val[Eight].l.target>eps||val[Area8].l.target>eps;}
};
struct Work {
    Count geometry;
    RayBill opening,later;
    array<LightBill,Rules> light{};
    long directDisagree=0;
    void print()const{
        geometry.print();
        cout<<"laneTargetDifferences="<<directDisagree<<'\n';
        opening.print("motionOpen");later.print("motionExtra7");
        for(int i=0;i<Rules;++i)light[i].print(names[i]);
    }
};
inline V rayAt(const Camera& c,Pixel p,P a){return c.ray(p.first+a.x,p.second+a.y);}
inline bool target(const World& w,int face){
    return face>=0&&w.triangles.at(face).mesh==w.target;
}
inline void support(const Frame& f,Pixel p){
    check(f.footprint.count(p)&&f.possible.count(p),"positive motion support outside candidate");
}

// Subdivide each visible polygon into a fan. Degree-two symmetric
// quadrature on each triangle; at reference times compare the same
// rule on four midpoint children. No layering hidden behind an opaque hit.
inline Light integrate(const World& w,const Camera& c,Pixel pixel,const vector<Sheet>& sheets,
                       bool dense,Light& lower,Work& bill){
    auto pieces=square();
    for(const auto& s:sheets)insert(pieces,s,bill.geometry);
    bill.geometry.pieces+=long(pieces.size());
    bill.geometry.peakPieces=max(bill.geometry.peakPieces,long(pieces.size()));
    Light high;
    double mass=0;
    for(const auto& piece:pieces){
        auto rule=[&](Light& l,int kind,P a,P b,P d,double weight){
            P center=(a+b+d)*(1./3);
            for(P q:{a,b,d}){
                V ray=rayAt(c,pixel,(q+center)*.5);
                l.add(radiance(w,c,piece.face,ray,bill.light[kind]),weight/3);
            }
        };
        const Ring& p=piece.polygon;
        for(size_t k=2;k<p.size();++k){
            P a=p[0],b=p[k-1],d=p[k];
            double m=.5*cross2(b-a,d-a);
            if(m<=0){check(m> -1e-10,"nonconvex motion cell");continue;}
            mass+=m;++bill.geometry.fans;
            if(dense)rule(lower,Low,a,b,d,m);
            int which=dense?Dense:Area8;
            P h=(a+b)*.5,i=(a+d)*.5,j=(b+d)*.5;
            rule(high,which,a,h,i,m/4);rule(high,which,h,b,j,m/4);
            rule(high,which,i,j,d,m/4);rule(high,which,h,j,i,m/4);
        }
    }
    bill.geometry.loss=max(bill.geometry.loss,abs(mass-1));
    check(abs(mass-1)<1e-8,"motion area not conserved");
    return high;
}

inline vector<Row> frame(const World& w,const Window& window,const Frame& f,Work& bill){
    vector<Row> rows(window.sites.size());
    auto pose=[&](bool dense,int j){
        double u=dense?(j+.5)/192:j/8.;
        Camera c(f.f+u);
        auto bins=window.project(w,c,bill.geometry);
        for(size_t i=0;i<rows.size();++i){
            Row& r=rows[i];
            Pixel p=window.sites[i];
            Light four{};
            for(P pos:lanes){
                V ray=rayAt(c,p,pos);
                Hit hit=projected(bins[i],pos);
                if(hit.face>=0&&target(w,hit.face))support(f,p);
                if(!dense){
                    Hit direct=nearest(w,c,ray,j?bill.later:bill.opening);
                    ++bill.geometry.laneChecks;
                    bill.geometry.disagree+=hit.face!=direct.face;
                    bill.directDisagree+=target(w,hit.face)!=target(w,direct.face);
                    bill.geometry.depthGap=max(bill.geometry.depthGap,abs(hit.depth-direct.depth));
                    hit=direct;
                    if(target(w,hit.face))support(f,p);
                }
                four.add(radiance(w,c,hit.face,ray,bill.light[dense?DenseLanes:j?Eight:Open]),.25);
            }
            if(dense)r.val[DenseLanes].l.add(four,1./192);
            else{
                if(!j)r.val[Open].l=four;
                r.val[Eight].l.add(four,1./8);
            }
            Light lower;
            Light spatial=integrate(w,c,p,bins[i],dense,lower,bill);
            if(spatial.target>eps)support(f,p);
            if(dense){
                if(spatial.target>eps){if(r.first<0)r.first=u;r.last=u;}
                r.val[Dense].l.add(spatial,1./192);
                r.val[Low].l.add(lower,1./192);
                r.val[j%2?Odd:Even].l.add(spatial,1./96);
            }else r.val[Area8].l.add(spatial,1./8);
        }
    };
    for(int j=0;j<8;++j)pose(false,j);
    for(int j=0;j<192;++j)pose(true,j);
    for(auto& r:rows)for(int i=0;i<Rules;++i)r.val[i].finish(w,bill.light[i]);
    return rows;
}

struct Residual {
    double sse=0,hi=0;
    Pixel at{};
    long over=0;
    void add(Pixel p,V e,V byteError){
        sse+=dot2(e);
        over+=peak(byteError)>1;
        if(peak(e)>hi){hi=peak(e);at=p;}
    }
    void print(const char* name)const{
        cout<<" "<<name<<"="<<sse<<"/"<<hi<<"@"<<at.first<<","<<at.second<<"/"<<over;
    }
};

struct Errors {
    Residual base,edit,effect;
    double coverage=0,peakMass=0;
    void add(Pixel p,const Row& b,const Row* a,int k,int ref){
        auto delta=[&](auto read){
            auto err=[&](const Row& r){return read(r[k])-read(r[ref]);};
            return a?err(b)-err(*a):err(b);
        };
        base.add(p,delta([](const Value& v){return v.base;}),
                   delta([](const Value& v){return rounded(v.base);}));
        edit.add(p,delta([](const Value& v){return v.edit;}),
                   delta([](const Value& v){return rounded(v.edit);}));
        effect.add(p,delta([](const Value& v){return v.effect();}),
                     delta([](const Value& v){return v.bytes();}));
        double m=delta([](const Value& v){return v.l.target;});
        coverage+=m*m;peakMass=max(peakMass,abs(m));
    }
    void print()const{
        base.print("base");edit.print("coral");effect.print("effect");
        cout<<" coverage="<<coverage<<"/"<<peakMass<<'\n';
    }
};

struct Score {
    long n=0;
    array<Errors,5> rule;
    // Keep each component separate. Same-clock spatial and timing
    // residuals add as signed vectors, never as independent energies.
    void add(Pixel p,const Row& b,const Row* a=nullptr){
        ++n;
        rule[0].add(p,b,a,Open,Dense);
        rule[1].add(p,b,a,Eight,Dense);
        rule[2].add(p,b,a,Eight,Area8);
        rule[3].add(p,b,a,Area8,Dense);
        rule[4].add(p,b,a,DenseLanes,Dense);
    }
    void print(const std::string& label)const{
        const char* tags[]{"open","u8","space8","time8","dense4"};
        for(int i=0;i<5;++i){
            cout<<"motion "<<label<<" "<<tags[i]<<" n="<<n;
            rule[i].print();
        }
    }
};

struct Exposure {
    long support[5]{},changes[5]{},miss=0,extra=0,lostCode=0,falseCode=0;
    double mass[5]{},missMass=0,afterLastMass=0,missedCode=0,falsePeak=0;
    long late=0;
    Pixel worstMiss{};
    void add(Pixel p,const Row& r){
        for(int k=Open;k<=Dense;++k){
            mass[k]+=r[k].l.target;
            support[k]+=r[k].l.target>eps;
            changes[k]+=peak(r[k].bytes())>0;
        }
        if(r.visible()&&r[Eight].l.target<=eps){++miss;missMass+=r[Dense].l.target;}
        if(!r.visible()&&r[Eight].l.target>eps)++extra;
        if(r.first>7./8){++late;afterLastMass+=r[Dense].l.target;}
        if(peak(r[Dense].bytes())>0&&peak(r[Eight].bytes())==0){
            ++lostCode;
            if(peak(r[Dense].effect())>missedCode){
                missedCode=peak(r[Dense].effect());worstMiss=p;
            }
        }
        if(peak(r[Dense].bytes())==0&&peak(r[Eight].bytes())>0){
            ++falseCode;falsePeak=max(falsePeak,peak(r[Eight].effect()));
        }
    }
    void print(int f)const{
        cout<<"motionSupport f="<<f;
        for(int k=Open;k<=Dense;++k)
            cout<<" "<<names[k]<<"="<<support[k]<<"/"<<mass[k]<<"/"<<changes[k];
        cout<<" missedBy8="<<miss<<" missedMass="<<missMass<<" extra8="<<extra
            <<" firstDenseAfter7of8="<<late<<" lateMass="<<afterLastMass
            <<" lostEdit8="<<lostCode<<" lostPeak="<<missedCode<<"@"<<worstMiss.first<<","<<worstMiss.second
            <<" falseEdit8="<<falseCode<<" falsePeak="<<falsePeak<<'\n';
    }
};

inline void witness(int f,Pixel p,const Row& r){
    cout<<"motionWitness f="<<f<<" p="<<p.first<<","<<p.second
        <<" denseFirstLast="<<r.first<<","<<r.last<<'\n';
    for(int k=Open;k<=Dense;++k){
        auto rgb=[](const char* label,V x){cout<<" "<<label<<"="<<x.x<<","<<x.y<<","<<x.z;};
        cout<<"motionRGB "<<names[k]<<" mass="<<r[k].l.target;
        rgb("base",r[k].base);rgb("coral",r[k].edit);rgb("editBytes",r[k].bytes());
        cout<<'\n';
    }
}

inline void run(const World& w,const Frame& a,const Frame& b,const Set& slice){
    check(b.f==a.f+1,"expected adjacent classroom exposures");
    controls(fixture);
    Window window(slice);
    Work work;
    auto left=frame(w,window,a,work),right=frame(w,window,b,work);
    std::map<std::string,Score> scores;
    Exposure prior,now;
    Errors sensitivity,phases;
    double contrast=0;
    Pixel reveal{};
    for(size_t i=0;i<window.sites.size();++i){
        Pixel p=window.sites[i];
        const Row& l=left[i];const Row& r=right[i];
        prior.add(p,l);now.add(p,r);
        for(const Row* row:{&l,&r}){
            sensitivity.add(p,*row,nullptr,Low,Dense);
            phases.add(p,*row,nullptr,Even,Odd);
            if(row->visible())scores["visible"].add(p,*row);
        }
        scores["left"].add(p,l);
        scores["right"].add(p,r);
        scores["jump"].add(p,r,&l);
        if(l.observed()||r.observed())scores["targetJump"].add(p,r,&l);
        if(!l.visible()&&r.visible())scores["emergence"].add(p,r,&l);
        double d=peak(r[Dense].effect()-l[Dense].effect());
        if(d>contrast){contrast=d;reveal=p;}
    }
    cout<<"motionPair left="<<a.f<<" right="<<b.f<<" n="<<slice.size()
        <<" denseEditJump="<<contrast<<"@"<<reveal.first<<","<<reveal.second<<'\n';
    prior.print(a.f);now.print(b.f);
    for(const auto& [key,s]:scores)s.print(key);
    cout<<"motionSensitivity spatial n="<<2*slice.size();sensitivity.print();
    cout<<"motionSensitivity interleaved96 n="<<2*slice.size();phases.print();
    Set examples;
    for(const char* k:{"jump","targetJump","emergence","visible"}){
        auto it=scores.find(k);
        if(it==scores.end())continue;
        const auto& u8=it->second.rule[1];
        if(u8.effect.hi>0)examples.insert(u8.effect.at);
        if(u8.edit.hi>0)examples.insert(u8.edit.at);
    }
    if(prior.lostCode)examples.insert(prior.worstMiss);
    if(now.lostCode)examples.insert(now.worstMiss);
    if(contrast>0)examples.insert(reveal);
    for(auto p:examples){
        auto index=std::lower_bound(window.sites.begin(),window.sites.end(),p)-window.sites.begin();
        witness(a.f,p,left.at(index));witness(b.f,p,right.at(index));
    }
    work.print();
    check(work.geometry.laneChecks==64*long(slice.size())&&work.geometry.poses==400
          &&work.geometry.scans==400*long(w.triangles.size()),"motion population accounting");
    check(work.directDisagree==0,"ray and projection disagree on sampled eraser");
}
} // namespace room::motion_detail

namespace room {
inline void motion(const World& world,const Frame& left,const Frame& right,const Set& slice){
    motion_detail::run(world,left,right,slice);
}
} // namespace room
