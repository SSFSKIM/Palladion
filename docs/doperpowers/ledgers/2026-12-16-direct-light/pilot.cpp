// Untimed CPU direct-light experiment. One fixed receiver point per primary.
// At the checkout root on an assigned CPU host, invoke bash <this directory>/run.sh
// with build, red (expect exit 1), check and run separately. See samples.txt for units.
//
// Is light-space visibility worth conditioning on before sampling the BRDF?
// Make the sampled light coordinate x a line query instead of a point query.
// For proposal q_i(x) q_i(y), the visible subset of that line has conditional
// probability m_i(x). Keep x, warp y through the surviving CDF intervals, then
// weight f by m_i / q_mix at the new point. Integrating over this new density
// cancels m_i; averaging proposals gives the ordinary visible-light integral.
// Zero mass contributes zero. Only the uniform proposal estimates unweighted
// visible area. No extra pilot rays, history, camera coverage or time integration.
//
// All primary positions are prescribed on z=0; view sets the BRDF direction,
// not camera visibility. Washer/rim reuse the cinematic washer mesh at k=208,
// translated above the plane and treated as opaque, NOT the authored materials.
// The other blockers are diagnostic. No alpha, indirect light, emission texture,
// or tone curve. Point and line paths share scene, BVH and BRDF, not intersection
// math. The independent dense point integral uses neither estimated visibility
// nor the sampling proposal. Convergence deltas cannot detect shared model errors.
//
// Interpretation of the controls in samples.txt: promote two samples per line
// for further testing on sparse oriented blockers, not as a default. The grid
// rotates cross's two wire families onto the axes: sampling the same x twice
// now raises the 99th percentile RGB error above point16. On the washer,
// pair16 loses to point64 and tests many more triangles. A line query is not
// a point-ray cost: compare actual shaded samples and tail work, not just budgets.
// Next falsifier: condition on a bounded set of occluders and ray-test all
// others. Does that save enough traversal without losing the sparse-blocker win?
#include "../2026-12-16-cinematic-shutter/region/scene.h"
#include <cstdint>
#include <iomanip>
#include <numeric>

namespace {
using Tri = array<V,3>;
using Span = pair<double,double>;
constexpr double H=5.4, R=1.7; // square emitter [-R,R]^2, z=H
double axis(V a,int k) { return k==0?a.x:k==1?a.y:a.z; }
double length2(V v) { return dot(v,v); }
double sq(double v) { return v*v; }

// Opaque, two-sided shadow casters. All vertices strictly between planes.
struct Node {
    V lo{1e6,1e6,1e6},hi{-1e6,-1e6,-1e6};
    int first=0,end=0,right=0;
    void add(V p) {
        lo={min(lo.x,p.x),min(lo.y,p.y),min(lo.z,p.z)};
        hi={max(hi.x,p.x),max(hi.y,p.y),max(hi.z,p.z)};
    }
};
struct Cost {
    int boxes=0, tris=0, spans=0, compare=0, maxSpan=0, brdf=0;
};
struct Mesh {
    vector<Tri> t;
    vector<Node> b;
    int sweep=0;
    void quad(V o,V a,V c) {
        t.push_back({o,o+a,o+a+c});
        t.push_back({o,o+a+c,o+c});
    }
    int build(int l,int r) {
        Node n;
        n.first=l; n.end=r;
        for(int i=l;i<r;i++) for(V p:t[i]) n.add(p);
        int id=int(b.size());
        b.push_back(n);
        if(r-l>3) {
            V d=n.hi-n.lo;
            int k=d.x>d.y?0:1;
            if(d.z>axis(d,k)) k=2;
            int m=(l+r)/2;
            auto key=[&](const Tri& f){return axis(f[0]+f[1]+f[2],k);};
            nth_element(t.begin()+l,t.begin()+m,t.begin()+r,[&](auto& a,auto& c){
                return key(a)<key(c);
            });
            build(l,m);
            int right=build(m,r);
            b[id].right=right;
        }
        return id;
    }
    void finish() {
        V sum;
        for(auto& f:t) {
            Node n;
            for(V p:f){assert(p.z>0&&p.z<H); n.add(p);}
            sum=sum+(n.hi-n.lo);
        }
        sweep=sum.y>sum.x; // slice along the shorter dimension of long casters
        if(!t.empty()) build(0,int(t.size()));
    }
    // Conventional any-hit shadow ray. Shared BVH, not the line intersections.
    bool blocked(V p,V d,Cost& c,int j=0,int first=0) const {
        if(b.empty()) return false;
        const Node& n=b[j];
        if(n.end<=first) return false;
        c.boxes++;
        double a=n.lo.z/H,h=n.hi.z/H;
        for(int k:{0,1}) {
            double s=axis(d,k), x=axis(p,k);
            if(s==0) {
                if(x<axis(n.lo,k)||x>axis(n.hi,k)) return false;
            } else {
                double l=(axis(n.lo,k)-x)/s,u=(axis(n.hi,k)-x)/s;
                a=max(a,min(l,u)); h=min(h,max(l,u));
                if(a>h) return false;
            }
        }
        if(n.right) return blocked(p,d,c,j+1,first)||blocked(p,d,c,n.right,first);
        for(int i=max(first,n.first);i<n.end;i++) {
            c.tris++;
            auto [v,w,z]=t[i];
            V e=w-v,f=z-v,g=cross(d,f),q=p-v,r=cross(q,e);
            double det=dot(e,g);
            if(abs(det)<1e-16) continue;
            double u=dot(q,g)/det,vv=dot(d,r)/det;
            if(u>=0 && vv>=0 && u+vv<=1) return true; // entire triangle inside segment slab
        }
        return false;
    }
    // All intersections with the pencil of rays from p to a light-plane
    // line at coordinate x on axis k. Orthogonal coordinate y remains free.
    // Depth-first leaves are contiguous. On exhaustion the first unexamined
    // triangle starts an ordinary any-hit suffix for each warped sample.
    // Pruned subtrees of the prefix missed the *entire* pencil.
    void slice(V p,int k,double x,vector<Span>& cuts,Cost& c,int& first,
               int endBox,int endTri,int j=0) const {
        if(b.empty()) return;
        const Node& n=b[j];
        if(c.boxes==endBox || c.tris==endTri) { first=n.first; return; }
        c.boxes++;
        double q=axis(p,k),r=axis(p,1-k);
        auto proj=[&](double y,double z){return q+(y-q)*H/z;};
        auto low=[&](double y){return min(proj(y,n.lo.z),proj(y,n.hi.z));};
        auto high=[&](double y){return max(proj(y,n.lo.z),proj(y,n.hi.z));};
        if(x<low(axis(n.lo,k))||x>high(axis(n.hi,k))) return;
        q=r;
        if(R<low(axis(n.lo,1-k))||-R>high(axis(n.hi,1-k))) return;
        if(n.right) {
            slice(p,k,x,cuts,c,first,endBox,endTri,j+1);
            if(first==int(t.size())) slice(p,k,x,cuts,c,first,endBox,endTri,n.right);
            return;
        }
        for(int i=n.first;i<n.end;i++) {
            if(c.tris==endTri) { first=i; return; }
            c.tris++;
            auto f=t[i];
            double l=R,u=-R;
            auto dist=[&](V v){return H*(axis(v,k)-axis(p,k))-(x-axis(p,k))*v.z;};
            V a=f[2]; double da=dist(a);
            for(V v:f) {
                double dv=dist(v);
                if((da>0)!=(dv>0)) {
                    V s=a+(v-a)*(da/(da-dv));
                    double y=r+(axis(s,1-k)-r)*H/s.z;
                    l=min(l,y); u=max(u,y);
                }
                a=v; da=dv;
            }
            l=max(l,-R); u=min(u,R);
            if(l<u) cuts.emplace_back(l,u);
        }
    }
};

struct Warp {
    double m,width,a,b;
    Warp(double center,double w):m(center),width(w) {
        a=angle(-R); b=angle(R)-a;
    }
    double angle(double x) const {return atan((x-m)/width);}
    double cdf(double x) const {return (angle(x)-a)/b;}
    double inv(double u) const {return m+width*tan(a+b*u);}
    double pdf(double x) const {return 1/(b*width*(1+sq((x-m)/width)));}
};

// Convert blocked intervals to disjoint visible spans in proposal CDF space.
// Conditional samples must carry the *remaining probability mass*, not 1.
struct Visible {
    vector<Span> cut,open;
    double mass=0;
    int first=0;
    void form(const Mesh& mesh,V p,int k,double x,const Warp* warp,Cost& c,int limit=0) {
        cut.clear(); open.clear(); mass=0;
        first=int(mesh.t.size());
        mesh.slice(p,k,x,cut,c,first,limit ? c.boxes+2*limit : -1,limit ? c.tris+limit : -1);
        c.spans+=int(cut.size());
        c.maxSpan=max(c.maxSpan,int(cut.size()));
        sort(cut.begin(),cut.end(),[&](Span a,Span b){c.compare++;return a<b;});
        double cursor=-R;
        auto cdf=[&](double y){return warp?warp->cdf(y):(y+R)/(2*R);};
        auto add=[&](double end) {
            if(cursor<end) {
                double a=cdf(cursor),b=cdf(end);
                open.emplace_back(a,b);
                mass+=b-a;
            }
        };
        for(auto [a,b]:cut) {add(a); cursor=max(cursor,b);}
        add(R);
        assert(mass>=0 && mass<=1+1e-12);
    }
    double remap(double v) const {
        double z=v*mass;
        for(auto [a,b]:open) {
            if(z<=b-a) return a+z;
            z-=b-a;
        }
        assert(!open.empty()&&z<1e-12);
        return open.back().second;
    }
};

// Punctual value per unit area: Smith GGX + Schlick, N=(0,0,1),
// includes both cosines, inverse-square and emitter radiance. Same physics
// for dense reference, conventional point samples and conditioned samples.
struct Site {
    V p,view,base;
    double alpha;
    Warp warp[2];
    Site(V point,bool sharp):
        p(point),view(unit(V{.65,-.48,8}-p)),base(sharp?V{.016,.024,.038}:mat[4].base),
        alpha(sharp?.024:.28),
        warp{{p.x-H*view.x/view.z,2*alpha*H},{p.y-H*view.y/view.z,2*alpha*H}} {}
    V density(V d) const {
        double r2=length2(d);
        V l=d/sqrt(r2),h=unit(l+view);
        double a2=alpha*alpha, nv=view.z,nl=l.z;
        double F=.04+.96*pow(1-dot(view,h),5);
        double D=a2/(numbers::pi*sq(1+(a2-1)*h.z*h.z));
        auto g=[&](double x){return sqrt(a2+(1-a2)*x*x);};
        double spec=.5*F*D/(nl*g(nv)+nv*g(nl));
        return (base*((1-F)/numbers::pi)+V{spec,spec,spec})*(12*nl*nl/r2);
    }
};
struct Result {V rgb; double vis=0;};

uint32_t mix(uint32_t x) {
    x^=x>>16; x*=0x7feb352dU; x^=x>>15; x*=0x846ca68bU; return x^(x>>16);
}
double rand01(uint32_t seed){return (double(mix(seed))+.5)/4294967296.;}
unsigned reverseBits(unsigned x,int n) {
    unsigned y=0;
    for(;n>1;n>>=1,x>>=1) y=(y<<1)|(x&1);
    return y;
}
// Nested binary digit permutations: an independently randomized (0,m,2)
// Hammersley net for each proposal. Also stratifies each 1D marginal.
double scramble(unsigned i,int n,uint32_t s) {
    unsigned prefix=1;
    for(int bit=n>>1;bit;bit>>=1)
        prefix=2*prefix+(((i&bit)!=0)^(mix(s+prefix)&1));
    return (prefix-n+rand01(s+prefix))/n;
}
Result estimate(const Mesh& mesh,const Site& site,bool sharp,int budget,int rows,
                uint32_t seed,Cost& c,bool omitMass=false,int limit=0) {
    // rows=0: point baseline. rows=1: one conditional sample per line.
    // rows=2,4: share a line, using matched x strata and distinct y strata.
    Result out;
    int k=mesh.sweep, n=budget/(sharp?2:1);
    Visible visible;
    for(int pass=0;pass<(sharp?2:1);++pass) {
        uint32_t sx=mix(seed+2*pass),sy=mix(seed+2*pass+1);
        for(int i=0;i<n;++i) {
            int repeat=max(1,rows);
            double u=scramble(i/repeat,n/repeat,sx);
            double v=scramble(reverseBits(i,n),n,sy);
            double x=pass?site.warp[k].inv(u):R*(2*u-1);
            double mass=1;
            if(rows) {
                if(i%repeat==0)
                    visible.form(mesh,site.p,k,x,pass?&site.warp[1-k]:nullptr,c,limit);
                mass=visible.mass;
                if(mass==0) continue;
                v=visible.remap(v);
                if(omitMass) mass=1; // deliberate negative control
            }
            double y=pass?site.warp[1-k].inv(v):R*(2*v-1);
            V light=k?V{y,x,H}:V{x,y,H};
            V d=light-site.p;
            if(visible.first<int(mesh.t.size()) && mesh.blocked(site.p,d,c,0,visible.first)) continue;
            if(!pass) out.vis+=mass/n;
            double pdf=1/sq(2*R);
            if(sharp) pdf=.5*(pdf+site.warp[0].pdf(light.x)*site.warp[1].pdf(light.y));
            ++c.brdf;
            out.rgb=out.rgb+site.density(d)*(mass/(budget*pdf));
        }
    }
    return out;
}

// Reference has no line, proposal, net or MIS code in common with the estimates.
// Rank-1 Fibonacci lattices of coprime sizes and unrelated offsets; point rays.
Result dense(const Mesh& mesh,const Site& site,int n,int stride,double a,double b) {
    assert(gcd(stride,n)==1);
    Result out;
    Cost discard;
    for(int i=0,j=0;i<n;i++,j=(j+stride)%n) {
        V d=V{R*(2*(i+a)/n-1),R*(2*(j+b)/n-1),H}-site.p;
        if(!mesh.blocked(site.p,d,discard)) {
            out.vis+=1./n;
            out.rgb=out.rgb+site.density(d)*(sq(2*R)/n);
        }
    }
    return out;
}

struct StripFamily {
    double angle,z,half;
    vector<Span> bars;
    V normal() const { return {cos(angle),sin(angle),0}; }
    V tangent() const { return {-sin(angle),cos(angle),0}; }
};
struct Case {
    string name;
    Mesh mesh;
    bool sharp;
    V center,extent;
    int cols=10,rows=6;
    vector<StripFamily> families{};
    Mesh rest{};
    Site site(int i) const {
        return {{center.x+extent.x*((i%cols+.5)/cols-.5),
                 center.y+extent.y*((i/cols+.5)/rows-.5),0},sharp};
    }
};
Case makeCase(string name,bool sharp=false,bool reduced=false) {
    Case c{name,{},sharp,{0,0,0},{1.7,1.25,0}};
    auto bar=[&](double a,double u,double w,double z,double half=3.) {
        V x={cos(a),sin(a),0},y={-x.y,x.x,0};
        c.mesh.quad(x*u-y*half+V{0,0,z},x*w,y*(2*half));
        if(c.families.empty() || c.families.back().angle!=a || c.families.back().z!=z)
            c.families.push_back({a,z,half,{}});
        auto& f=c.families.back();
        assert(f.half==half && (f.bars.empty() || f.bars.back().second<=u));
        f.bars.emplace_back(u,u+w);
    };
    if(name=="contact") {
        bar(.32,0,3,.115);
        c.extent={.19,.29,0};
    } else if(name=="wires" || name=="cross" || name=="glint" || name=="grid") {
        for(int i=-10;i<=10;i++) bar(name=="grid"?0:.21,.117*i,.009,.53);
        if(name!="wires") for(int i=-12;i<=12;i++) bar(name=="grid"?numbers::pi/2:1.49,.109*i,.014,1.23);
    } else if(name=="uneven") {
        // Vary both pitch and width. Neither a periodic lookup nor a
        // constant order of the two footprint scores is exact here.
        for(int i=-11;i<=11;i++) bar(.31,.129*i+.019*sin(5.1*i),.011+.004*sin(3.7*i),.79);
        for(int i=-13;i<=13;i++) bar(1.83,.118*i+.021*cos(1.7*i),.011+.004*cos(2.8*i),.94);
    } else if(name=="finite" || name=="oblique" || name=="skew") {
        for(int i=-10;i<=10;i++) bar(.49,.117*i,.009,.53,name=="finite"?.41:3.);
        for(int i=-12;i<=12;i++) bar(name=="skew"?.61:1.96,.109*i,.014,1.23);
    } else if(name=="washer" || name=="rim" || name=="mixed") {
        for(auto f:mesh({true,208},true,reduced)) {
            V h{0,0,2.62};
            c.mesh.t.push_back({f.a.p+h,f.b.p+h,f.c.p+h});
        }
        c.center={1.93,-.1,0}; c.extent={2.35,3.8,0};
        c.rest=c.mesh;
        if(name=="mixed") for(int i=-5;i<=22;i++) bar(.24,.155*i,.026,1.05,5.);
    } else if(name=="slot") {
        bar(.17,-3,2.989,.55); bar(.17,.011,3,.55);
        c.extent={.36,.37,0};
    } else assert(name=="clear");
    c.mesh.finish();
    c.rest.finish();
    return c;
}

int controls(bool red) {
    Mesh m;
    // Lower half plus duplicated patch, two different z values.
    m.quad({-2,-2,H/2},{4,0,0},{0,2,0});
    m.quad({-1,-1,H/4},{2,0,0},{0,.8,0});
    m.finish();
    Cost c;
    Visible v;
    Warp w(.21,.19);
    v.form(m,{},0,.03,&w,c);
    double actual=v.mass;
    double expected=1-w.cdf(0);
    cout<<"overlap Cauchy mass: actual "<<actual<<" analytical "<<expected<<"\n";
    if(abs(actual-expected)>1e-10) {cerr<<"FAIL: probability lost at clipping\n";return 1;}
    m.sweep=0;
    auto half=estimate(m,Site({},false),false,16,1,7,c,red);
    cout<<"uniform half-plane estimator: actual "<<half.vis<<" analytical 0.5\n";
    if(abs(half.vis-.5)>1e-12) {cerr<<"FAIL: missing probability mass correction\n";return 1;}
    v.form(m,{},0,.03,nullptr,c);
    assert(abs(v.mass-.5)<1e-12);
    for(double x:{.001,.2,.5,.79,.999}) assert(abs(v.remap(x)-(.5+x*.5))<1e-12);
    // A very thin emitter-space blocker, narrower than one sample stratum.
    m.quad({-1,.21,H/2},{2,0,0},{0,.00009,0});
    m.b.clear();m.finish();
    v.form(m,{},0,.03,nullptr,c);
    assert(abs(v.mass-(.5-.00009/R))<1e-12);
    int rays=0;
    for(auto name:{"contact","cross","washer","slot","clear"}) {
        auto scene=makeCase(name);
        for(int i=0;i<30;i++) for(int k:{0,1}) {
            V p=scene.site(i).p;
            for(int j=0;j<16;j++) {
                double x=R*(2*rand01(j+32*i)-1);
                v.form(scene.mesh,p,k,x,nullptr,c);
                for(int l=0;l<32;l++) {
                    double q=rand01(32*j+l+512*i),y=R*(2*q-1);
                    V light=k?V{y,x,H}:V{x,y,H};
                    bool open=any_of(v.open.begin(),v.open.end(),[&](Span a){return a.first<q&&q<a.second;});
                    assert(open!=scene.mesh.blocked(p,light-p,c));
                    ++rays;
                }
            }
        }
    }
    cout<<"PASS half, overlap, thin, both axes; "<<rays<<" ray/interval agreements\n";
    return 0;
}

int boundedControls() {
    // Every extra layer covers the entire emitter. The first two
    // triangles remove only its bottom half. Dropping residuals leaks light.
    Mesh m;
    m.quad({-2,-2,1},{4,0,0},{0,2,0});
    m.quad({-2,-2,2},{4,0,0},{0,4,0});
    m.finish();
    m.sweep=0;
    for(bool sharp:{false,true}) {
        Cost c;
        Result s=estimate(m,Site({},sharp),sharp,16,2,7,c,false,1);
        if(c.maxSpan>1) {cerr<<"unbounded shadow interval storage: "<<c.maxSpan<<"\n";return 1;}
        if(s.vis!=0 || length2(s.rgb)!=0 || c.brdf) {cerr<<"missed residual blocker\n";return 1;}
    }
    // Over a half visible light, a conditional sample that also survives
    // the residual geometry must still carry the original remaining mass.
    Mesh h;
    for(int i=0;i<20;++i) h.quad({-2,-2,1.0+.01*i},{4,0,0},{0,2,0});
    h.finish();
    h.sweep=0;
    for(int cap:{1,4,12}) {
        double total=0;
        for(int j=0;j<4096;++j) {
            Cost c;
            auto s=estimate(h,Site({},false),false,16,2,4*j,c,false,cap);
            if(c.maxSpan>cap) {cerr<<"interval cap exceeded\n";return 1;}
            total+=s.vis;
        }
        cout<<"cap "<<cap<<" mean half-plane visibility "<<total/4096<<"\n";
        if(abs(total/4096-.5)>.004) return 1;
    }
    int checked=0, residuals=0;
    for(auto name:{"cross","washer","wires"}) {
        auto scene=makeCase(name);
        const auto& mesh=scene.mesh;
        for(int i=0;i<60;i++) for(int k:{0,1}) for(int cap:{1,8,24}) {
            V p=scene.site(i).p;
            for(int j=0;j<8;j++) {
                double x=R*(2*rand01(j+8*i)-1);
                Visible v;
                Cost c;
                v.form(mesh,p,k,x,nullptr,c,cap);
                assert(c.tris<=cap && c.boxes<=2*cap && c.maxSpan<=cap);
                for(int l=0;l<32;l++) {
                    double u=rand01(256*i+32*j+l+32768),y=R*(2*u-1);
                    V d=(k?V{y,x,H}:V{x,y,H})-p;
                    bool open=any_of(v.open.begin(),v.open.end(),[&](Span a){return a.first<u && u<a.second;});
                    bool tail=v.first<int(mesh.t.size()) && mesh.blocked(p,d,c,0,v.first);
                    residuals+=open && tail;
                    if ((open && !tail)==mesh.blocked(p,d,c)) return 1;
                    ++checked;
                }
            }
        }
    }
    cout<<"prefix and suffix agreements "<<checked<<" residual-only hits "<<residuals<<"\n";
    if(!residuals) return 1;
    return 0;
}

double pct(vector<double> v,double f) {
    sort(v.begin(),v.end());
    return v[ceil(f*v.size())-1];
}
struct Stats {
    vector<double> rgb,vis,boxes,tris,spans,compares,brdf;
    int peak=0;
    V bias;
    double dv=0;
    void add(Result r,Result truth,Cost c) {
        V e=r.rgb-truth.rgb;
        double v=r.vis-truth.vis;
        assert(isfinite(length2(e))&&isfinite(v));
        bias=bias+e; dv+=v;
        rgb.push_back(sqrt(length2(e)/3));
        vis.push_back(abs(v));
        boxes.push_back(c.boxes); tris.push_back(c.tris); spans.push_back(c.spans);
        compares.push_back(c.compare); brdf.push_back(c.brdf); peak=max(peak,c.maxSpan);
    }
    void print(string label) const {
        auto avg=[](auto& x){return accumulate(x.begin(),x.end(),0.)/x.size();};
        auto rms=[](auto& x){return sqrt(inner_product(x.begin(),x.end(),x.begin(),0.)/x.size());};
        cout<<label<<" "<<fixed<<setprecision(7)
            <<rms(rgb)<<" "<<pct(rgb,.99)<<" "<<pct(rgb,1)<<" "<<sqrt(length2(bias)/3)/rgb.size()
            <<" "<<rms(vis)<<" "<<pct(vis,.99)<<" "<<dv/vis.size();
        cout<<setprecision(1);
        for(auto& a:{&brdf,&boxes,&tris,&spans,&compares}) cout<<" "<<avg(*a)<<" "<<pct(*a,.99);
        cout<<" "<<peak<<"\n";
    }
};

void test(const Case& scene) {
    struct Plan {string name; int budget,rows,limit=0;};
    vector<Plan> plans={{"point16",16,0},{"quad16",16,4},{"pair16",16,2},{"line16",16,1},{"point64",64,0},{"cap8",16,2,8},{"cap24",16,2,24}};
    vector<Stats> stats(plans.size());
    Stats check;
    int sites=scene.cols*scene.rows,edge=0;
    double energy=0,vis=0;
    for(int i=0;i<sites;i++) {
        Site site=scene.site(i);
        auto a=dense(scene.mesh,site,28657,17711,.21,.47);
        auto b=dense(scene.mesh,site,121393,75025,.77,.18);
        check.add(a,b,{});
        energy+=length2(b.rgb)/3;
        vis+=b.vis;
        edge+=b.vis>.001&&b.vis<.999;
        for(int rep=0;rep<128;rep++) {
            uint32_t seed=4*(128*i+rep);
            for(size_t j=0;j<plans.size();++j) {
                auto plan=plans[j];
                Cost c;
                auto r=estimate(scene.mesh,site,scene.sharp,plan.budget,plan.rows,seed,c,false,plan.limit);
                assert(c.brdf<=plan.budget&&r.vis>=0&&r.vis<=1+1e-12);
                stats[j].add(r,b,c);
            }
        }
    }
    cout<<"\n"<<scene.name<<" triangles="<<scene.mesh.t.size()<<" sweep="<<scene.mesh.sweep
        <<" sharp="<<scene.sharp<<" penumbra="<<edge<<"/"<<sites
        <<setprecision(7)<<" referenceRGB="<<sqrt(energy/sites)<<" meanVis="<<vis/sites<<"\n";
    check.print("refDelta");
    for(size_t j=0;j<plans.size();++j)stats[j].print(plans[j].name);
    cout<<flush;
}
#include "select.h"
#include "guide.h"
#include "track.h"
} // namespace

int main(int argc,char** argv) {
    if(argc!=2) return 2;
    string cmd=argv[1];
    if(cmd=="check"||cmd=="red") return controls(cmd=="red");
    if(cmd=="bounded-check") return boundedControls();
    if(cmd=="select-check") return selectiveCheck();
    if(cmd=="select") return selectiveRun();
    if(cmd=="guide-check") return guideCheck();
    if(cmd=="guide") return guideRun();
    if(cmd=="radial") return guideRun(true);
    if(cmd=="track") return track();
    if(cmd=="compact") {
        auto reduced=makeCase("washer",false,true);
        auto original=makeCase("washer");
        if (reduced.mesh.t.size()>=original.mesh.t.size()) {
            cerr<<"no simplification of the shadow geometry\n"; return 1;
        }
        // Same ray set, across the 60 prescribed receivers, no assumption
        // that retessellation must preserve opaque incidence numerically.
        Cost work;
        int mismatches=0;
        for(int i=0;i<60;i++) {
            auto site=original.site(i);
            for(int j=0;j<8192;++j) {
                auto x=rand01(16384*i+2*j), y=rand01(16384*i+2*j+1);
                V d=V{R*(2*x-1),R*(2*y-1),H}-site.p;
                mismatches+=original.mesh.blocked(site.p,d,work)!=reduced.mesh.blocked(site.p,d,work);
            }
        }
        cout<<"opaque point-ray differences "<<mismatches<<" / "<<60*8192<<"\n";
        if (mismatches) return 1;
        for (bool sharp : {false,true}) {
            auto scene=makeCase(sharp?"rim":"washer",sharp,true);
            scene.name+="-compact";
            test(scene);
        }
        return 0;
    }
    if(cmd!="run") return 2;
    cout<<"method rgbRMS rgb99 rgbMax rgbBias visRMS vis99 visBias brdf brdf99 boxes boxes99 tris tris99 spans spans99 compares compares99 peakList\n";
    for(auto name:{"contact","slot","wires","cross","grid","washer"}) test(makeCase(name));
    for(auto name:{"clear","glint","rim"}) test(makeCase(name,true));
}
